/**
 * @file pixelCluster.cu
 * @brief GPU 像素聚类模块实现（当前：L1 解析 + 过滤 + SoA 提取）
 *
 * 解析逻辑与 eventBuilder 共用 tpx4Parse.cuh 的 parse64bit，保证两处行为一致；
 * 有效命中压实采用 warp 聚合原子（一个 warp 一次 atomicAdd），
 * 与 DirectHistogram 的 warp-merge 压原子套路同源。
 */
#include "pixelCluster.h"

#include <algorithm>
#include <cstdio>

#include "heatmapProcessor.h"  // HistogramDimensions, MAX_CHIPS
#include "pixelClusterCommon.cuh"
#include "tpx4Parse.cuh"

// ============================================================================
// 模块级 __constant__（每编译单元独立，经 syncClusterParams 从 CPU 写入）
// ============================================================================
__constant__ int PC_CHIP_OFFSET_ROW[MAX_CHIPS] = {0};
__constant__ int PC_CHIP_OFFSET_COL[MAX_CHIPS] = {0};
__constant__ int PC_NUM_CHIPS = 1;
__constant__ int PC_GLOBAL_COLS = 448;  // 全局图像列数，POS 计算与 eventBuilder 一致
__constant__ int PC_DROP_PILEUP = 1;

void syncClusterParams(const HistogramDimensions& dims, const PixelClusterConfig& config) {
    const int drop_pileup = config.drop_pileup ? 1 : 0;
    cudaMemcpyToSymbol(PC_CHIP_OFFSET_ROW, dims.chip_offset_row, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(PC_CHIP_OFFSET_COL, dims.chip_offset_col, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(PC_NUM_CHIPS, &dims.num_chips, sizeof(int));
    cudaMemcpyToSymbol(PC_GLOBAL_COLS, &dims.cols_2d, sizeof(int));
    cudaMemcpyToSymbol(PC_DROP_PILEUP, &drop_pileup, sizeof(int));
    cudaDeviceSynchronize();
    std::printf("[syncClusterParams] 同步完成: num_chips=%d d=%d s=%d minPts=%d drop_pileup=%d\n",
                dims.num_chips, config.d, config.s_ticks, config.minPts, drop_pileup);
}

// ============================================================================
// L1 kernel：解析 + 过滤 + SoA 提取
// ============================================================================

__global__ void extractClusterInputKernel(
    const char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pAllParsed,
    ClusterInputSoA soa,
    unsigned int* validCount)
{
    const unsigned int tid = blockIdx.x * blockDim.x + threadIdx.x;
    const unsigned int stride = gridDim.x * blockDim.x;
    const int lane = threadIdx.x & 31;

    for (unsigned int i = tid; i < totalDataBlocks; i += stride) {
        // 1. 定位批次并读包头（与 parseTpx4EventDataKernel 相同套路）
        const int my_batch_idx = find_batch_idx_binary_search(batchInfo, batchCount, i);
        const BatchInfo targetBatch = batchInfo[my_batch_idx];
        const RawPacketHeader* pHeader =
            (const RawPacketHeader*)(barData + targetBatch.batchStartOffset);
        const PacketHeaderFields hf = decodePidSidFeb(pHeader->pid_sid_feb_word);

        // 2. 解析 64 位事例字
        const unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
        const unsigned int dataOffset =
            targetBatch.batchStartOffset + headSize + indexInBatch * 8;
        const uint64_t raw_word = *(const uint64_t*)(barData + dataOffset);
        ParsedData pd = parse64bit(raw_word);

        // 3. 填充包头与派生字段（与 eventBuilder 输出一致，供下游免改造使用）
        pd.T0 = pHeader->t0;
        pd.T0_sync = pHeader->t0_sync;
        pd.PID = hf.pid;
        pd.SID = hf.sid;
        pd.FEB_ID = hf.feb_id;
        pd.TPX4_ID = hf.tpx4_id;
        pd.TOF = (uint16_t)pd.ToA - (uint16_t)(pHeader->t0_sync & 0xFFFF);

        int gx = pd.Col;
        int gy = pd.Row;
        if (PC_NUM_CHIPS > 1 && hf.tpx4_id < PC_NUM_CHIPS) {
            gx += PC_CHIP_OFFSET_COL[hf.tpx4_id];
            gy += PC_CHIP_OFFSET_ROW[hf.tpx4_id];
        }
        pd.POS = gy * PC_GLOBAL_COLS + gx; // 与 eventBuilder 的 POS 公式一致（下游 Kafka 依赖）

        pAllParsed[i] = pd;

        // 4. 有效命中压实写入 SoA（warp 聚合原子：每 warp 一次 atomicAdd）
        const bool valid = isValidHit(raw_word, pd, PC_DROP_PILEUP);
        const unsigned int active = __activemask();
        const unsigned int voters = __ballot_sync(active, valid);
        if (voters != 0) {
            const int leader = __ffs(voters) - 1;
            unsigned int base = 0;
            if (lane == leader) {
                base = atomicAdd(validCount, __popc(voters));
            }
            base = __shfl_sync(active, base, leader);
            if (valid) {
                const unsigned int pos = base + __popc(voters & ((1u << lane) - 1));
                soa.gx[pos]      = gx;
                soa.gy[pos]      = gy;
                soa.toa[pos]     = pd.ToA;
                soa.slice[pos]   = computeSlice(hf, pd.ToA);
                soa.src_idx[pos] = static_cast<int32_t>(i);
            }
        }
    }
}

// ============================================================================
// AGX Orin 统一内存流绑定辅助（协议见 pixelCluster.h）
// ============================================================================

namespace {
bool attachOne(cudaStream_t stream, void* ptr, size_t bytes, unsigned int mode) {
    if (!ptr) return true;
    const cudaError_t err = cudaStreamAttachMemAsync(stream, ptr, bytes, mode);
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] cudaStreamAttachMemAsync 失败: %s\n",
                     cudaGetErrorString(err));
        return false;
    }
    return true;
}
} // namespace

bool attachClusterSoAToStream(cudaStream_t stream, const ClusterInputSoA& soa,
                              size_t capacity, unsigned int mode) {
    return attachOne(stream, soa.gx, capacity * sizeof(int), mode) &&
           attachOne(stream, soa.gy, capacity * sizeof(int), mode) &&
           attachOne(stream, soa.toa, capacity * sizeof(uint16_t), mode) &&
           attachOne(stream, soa.slice, capacity * sizeof(int32_t), mode) &&
           attachOne(stream, soa.src_idx, capacity * sizeof(int32_t), mode);
}

bool attachClusterBucketsToStream(cudaStream_t stream, const ClusterBuckets& buckets,
                                  int numSlices, unsigned int mode) {
    return attachOne(stream, buckets.offsets, (numSlices + 1) * sizeof(int32_t), mode) &&
           attachOne(stream, buckets.count, numSlices * sizeof(int32_t), mode) &&
           attachOne(stream, buckets.cursor, numSlices * sizeof(int32_t), mode);
}

// ============================================================================
// L2 kernels：按 slice 计数排序（计数 → 前缀和 → 散射）
// ============================================================================

/// 越界 slice 钳制到边界桶（防御性，正常数据不应触发）
__device__ inline int clampSlice(int32_t s, int numSlices) {
    if (s < 0) return 0;
    if (s >= numSlices) return numSlices - 1;
    return s;
}

/**
 * @brief 计数 kernel：count[slice] += 1，warp 内同桶合并压原子
 *
 * __match_any_sync 要求全 warp 一起执行：循环上界按 32 对齐补位，
 * 越界 lane 用 slice=-1 自成一组、不写计数（与 DirectHistogram 套路一致）。
 */
__global__ void countSliceKernel(ClusterInputSoA in, const unsigned int* nValid,
                                 int numSlices, int32_t* count) {
    const unsigned int tid = blockIdx.x * blockDim.x + threadIdx.x;
    const unsigned int stride = gridDim.x * blockDim.x; // 256 的倍数，warp 对齐
    const int lane = threadIdx.x & 31;
    const unsigned int n = *nValid;
    const unsigned int nPadded = (n + 31u) & ~31u;

    for (unsigned int i = tid; i < nPadded; i += stride) {
        const int s = (i < n) ? clampSlice(in.slice[i], numSlices) : -1;
        const unsigned int mask = __match_any_sync(0xFFFFFFFFu, s);
        if (i < n) {
            const int leader = __ffs(mask) - 1;
            if (lane == leader) {
                atomicAdd(&count[s], __popc(mask));
            }
        }
    }
}

/**
 * @brief 单 block 分块 Hillis-Steele 前缀和：offsets = exclusive_scan(count)
 *
 * numSlices ~8000，单 block 1024 线程分 8 个 tile 带进位扫完即可，
 * 不值得为此引入多 block 扫描；offsets[numSlices] = 总命中数。
 */
__global__ void exclusiveScanKernel(const int32_t* count, int32_t* offsets, int n) {
    __shared__ int32_t tile[1024];
    __shared__ int32_t carry;
    if (threadIdx.x == 0) carry = 0;
    __syncthreads();

    for (int base = 0; base < n; base += (int)blockDim.x) {
        const int i = base + (int)threadIdx.x;
        const int32_t v = (i < n) ? count[i] : 0;
        tile[threadIdx.x] = v;
        __syncthreads();
        for (int off = 1; off < (int)blockDim.x; off <<= 1) {
            const int32_t add = (threadIdx.x >= (unsigned)off) ? tile[threadIdx.x - off] : 0;
            __syncthreads();
            tile[threadIdx.x] += add;
            __syncthreads();
        }
        if (i < n) offsets[i] = carry + tile[threadIdx.x] - v; // inclusive 转 exclusive
        __syncthreads();
        if (threadIdx.x == blockDim.x - 1) carry += tile[threadIdx.x];
        __syncthreads();
    }
    if (threadIdx.x == 0) offsets[n] = carry;
}

/**
 * @brief 散射 kernel：写入 sorted[offsets[slice] + 桶内游标]，warp 内同桶合并压原子
 */
__global__ void scatterSliceKernel(ClusterInputSoA in, const unsigned int* nValid,
                                   int numSlices, const int32_t* offsets, int32_t* cursor,
                                   ClusterInputSoA sorted) {
    const unsigned int tid = blockIdx.x * blockDim.x + threadIdx.x;
    const unsigned int stride = gridDim.x * blockDim.x;
    const int lane = threadIdx.x & 31;
    const unsigned int n = *nValid;
    const unsigned int nPadded = (n + 31u) & ~31u;

    for (unsigned int i = tid; i < nPadded; i += stride) {
        const int s = (i < n) ? clampSlice(in.slice[i], numSlices) : -1;
        const unsigned int mask = __match_any_sync(0xFFFFFFFFu, s);
        if (i < n) {
            const int leader = __ffs(mask) - 1;
            const int rank = __popc(mask & ((1u << lane) - 1)); // 组内序号
            int32_t base = 0;
            if (lane == leader) {
                base = atomicAdd(&cursor[s], __popc(mask));
            }
            base = __shfl_sync(mask, base, leader); // 仅组内 lane 参与
            const int32_t pos = offsets[s] + base + rank;
            sorted.gx[pos]      = in.gx[i];
            sorted.gy[pos]      = in.gy[i];
            sorted.toa[pos]     = in.toa[i];
            sorted.slice[pos]   = s; // 写钳制后的桶号，保证输出非降序
            sorted.src_idx[pos] = in.src_idx[i];
        }
    }
}

bool launch_bucket_sort_by_slice(
    cudaStream_t stream,
    ClusterInputSoA in,
    const unsigned int* nValid,
    unsigned int capacity,
    int numSlices,
    ClusterInputSoA sorted,
    ClusterBuckets buckets)
{
    if (!in.gx || !in.gy || !in.toa || !in.slice || !in.src_idx || !nValid ||
        numSlices <= 0 || !sorted.gx || !sorted.gy || !sorted.toa || !sorted.slice ||
        !sorted.src_idx || !buckets.offsets || !buckets.count || !buckets.cursor) {
        std::fprintf(stderr, "[pixelCluster] launch_bucket_sort_by_slice 参数无效\n");
        return false;
    }

    cudaError_t err = cudaMemsetAsync(buckets.count, 0, numSlices * sizeof(int32_t), stream);
    if (err == cudaSuccess) {
        err = cudaMemsetAsync(buckets.cursor, 0, numSlices * sizeof(int32_t), stream);
    }
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L2 工作区清零失败: %s\n", cudaGetErrorString(err));
        return false;
    }

    const int threads = 256;
    const int blocks = (int)((std::max(capacity, 1u) + threads - 1) / threads);
    countSliceKernel<<<blocks, threads, 0, stream>>>(in, nValid, numSlices, buckets.count);
    exclusiveScanKernel<<<1, 1024, 0, stream>>>(buckets.count, buckets.offsets, numSlices);
    scatterSliceKernel<<<blocks, threads, 0, stream>>>(in, nValid, numSlices,
                                                       buckets.offsets, buckets.cursor,
                                                       sorted);
    err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L2 kernel 启动失败: %s\n", cudaGetErrorString(err));
        return false;
    }
    return true;
}

bool launch_extract_cluster_input(
    cudaStream_t stream,
    const char* barData,
    const BatchInfo* d_batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pAllParsed,
    ClusterInputSoA soa,
    unsigned int* validCount)
{
    if (!barData || !d_batchInfo || batchCount <= 0 || !pAllParsed ||
        !soa.gx || !soa.gy || !soa.toa || !soa.slice || !soa.src_idx || !validCount) {
        std::fprintf(stderr, "[pixelCluster] launch_extract_cluster_input 参数无效\n");
        return false;
    }

    cudaError_t err = cudaMemsetAsync(validCount, 0, sizeof(unsigned int), stream);
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] validCount 清零失败: %s\n",
                     cudaGetErrorString(err));
        return false;
    }
    if (totalDataBlocks == 0) {
        return true; // 空 bar：计数为 0 即为正确结果
    }

    const int threads = 256; // 与 eventBuilder/DirectHistogram 一致
    const int blocks = (int)((totalDataBlocks + threads - 1) / threads);
    extractClusterInputKernel<<<blocks, threads, 0, stream>>>(
        barData, d_batchInfo, batchCount, headSize, totalDataBlocks,
        pAllParsed, soa, validCount);

    err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] extractClusterInputKernel 启动失败: %s\n",
                     cudaGetErrorString(err));
        return false;
    }
    return true;
}
