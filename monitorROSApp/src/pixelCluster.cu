/**
 * @file pixelCluster.cu
 * @brief GPU 像素聚类模块实现（L1 解析过滤、L2 分桶、L3/L4 并查集合并、L5 输出）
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
__constant__ int PC_D = 1;              // 空间连通半径（Chebyshev）
__constant__ int PC_S_TICKS = 16;       // 时间符合窗口（ToA tick）
__constant__ int PC_W_TICKS = 0;        // slice 宽度（ToA tick），L4 跨桶换算用

// 主机侧影子值：launch 前校验 L4 前置条件用（__constant__ 不能主机读）
static int g_slice_width_ticks = 0;
static int g_s_ticks = 16;

void syncClusterParams(const HistogramDimensions& dims, const PixelClusterConfig& config) {
    const int drop_pileup = config.drop_pileup ? 1 : 0;
    cudaMemcpyToSymbol(PC_CHIP_OFFSET_ROW, dims.chip_offset_row, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(PC_CHIP_OFFSET_COL, dims.chip_offset_col, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(PC_NUM_CHIPS, &dims.num_chips, sizeof(int));
    cudaMemcpyToSymbol(PC_GLOBAL_COLS, &dims.cols_2d, sizeof(int));
    cudaMemcpyToSymbol(PC_DROP_PILEUP, &drop_pileup, sizeof(int));
    cudaMemcpyToSymbol(PC_D, &config.d, sizeof(int));
    cudaMemcpyToSymbol(PC_S_TICKS, &config.s_ticks, sizeof(int));
    cudaMemcpyToSymbol(PC_W_TICKS, &config.slice_width_ticks, sizeof(int));
    g_slice_width_ticks = config.slice_width_ticks;
    g_s_ticks = config.s_ticks;
    cudaDeviceSynchronize();
    std::printf("[syncClusterParams] 同步完成: num_chips=%d d=%d s=%d W=%d minPts=%d drop_pileup=%d\n",
                dims.num_chips, config.d, config.s_ticks, config.slice_width_ticks,
                config.minPts, drop_pileup);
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

bool attachClusterOutputWorkToStream(cudaStream_t stream, const ClusterOutputWork& work,
                                     size_t capacity, unsigned int mode) {
    return attachOne(stream, work.root_counts, (capacity + 1) * sizeof(int32_t), mode) &&
           attachOne(stream, work.root_offsets, (capacity + 1) * sizeof(int32_t), mode) &&
           attachOne(stream, work.root_flags, capacity * sizeof(int32_t), mode) &&
           attachOne(stream, work.root_ranks, capacity * sizeof(int32_t), mode);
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

// ============================================================================
// L3 kernels：桶内并查集聚类（init → 桶内 union；flatten 在所有 union 后单独跑）
// ============================================================================

namespace {
/// 单 block 处理的桶容量上限：超过则退回全局内存路径（大桶 fallback）
constexpr int L3_SHARED_CAP = 1024;
} // namespace

/// 只读游走找根（union 阶段不写 label，无路径压缩，与 atomicMin 下钩无竞争）
__device__ inline int32_t findRootReadonly(const int32_t* labels, int32_t x) {
    while (labels[x] != x) x = labels[x];
    return x;
}

/**
 * @brief 合并两命中所在的簇：把大根经 atomicMin 挂到小根（单调下钩）
 *
 * atomicMin 返回旧值：旧值 == 大根说明挂接成功；否则别的线程已抢先合并，
 * 从返回的旧值重新找根重试。重试只发生在同一对根的竞争瞬间，非数据收敛回环。
 */
__device__ inline void unionHits(int32_t* labels, int32_t a, int32_t b) {
    int32_t ra = findRootReadonly(labels, a);
    int32_t rb = findRootReadonly(labels, b);
    while (ra != rb) {
        const int32_t hi = ra > rb ? ra : rb;
        const int32_t lo = ra > rb ? rb : ra;
        const int32_t old = atomicMin(&labels[hi], lo);
        if (old == hi) break; // 挂接成功
        ra = findRootReadonly(labels, old);
        rb = findRootReadonly(labels, lo);
    }
}

/// 标签初始化：labels[k] = k（k 为 sorted 数组下标，全局唯一）
__global__ void initLabelsKernel(const unsigned int* nValid, int32_t* labels) {
    const unsigned int n = *nValid;
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int i = blockIdx.x * blockDim.x + threadIdx.x; i < n; i += stride) {
        labels[i] = (int32_t)i;
    }
}

/**
 * @brief 桶内聚类：一 block 一桶，全对比较 + atomicMin union
 *
 * 桶 ≤ L3_SHARED_CAP 时 gx/gy/toa 进 shared memory；更大的桶直接读全局内存
 * （大桶 fallback，正确性相同，带宽换容量）。labels 始终在全局内存——
 * L4 的跨桶 union 要与之衔接。
 */
__global__ void clusterBucketKernel(ClusterInputSoA sorted, const int32_t* offsets,
                                    int32_t* labels) {
    __shared__ int s_gx[L3_SHARED_CAP];
    __shared__ int s_gy[L3_SHARED_CAP];
    __shared__ unsigned short s_toa[L3_SHARED_CAP];

    const int bucket = blockIdx.x;
    const int32_t off = offsets[bucket];
    const int32_t cnt = offsets[bucket + 1] - off;
    if (cnt < 2) return;

    const bool useShared = cnt <= L3_SHARED_CAP;
    if (useShared) {
        for (int k = threadIdx.x; k < cnt; k += blockDim.x) {
            s_gx[k] = sorted.gx[off + k];
            s_gy[k] = sorted.gy[off + k];
            s_toa[k] = sorted.toa[off + k];
        }
        __syncthreads();
    }

    const int d = PC_D;
    const int s = PC_S_TICKS;
    for (int i = threadIdx.x; i < cnt; i += blockDim.x) {
        const int gxi = useShared ? s_gx[i] : sorted.gx[off + i];
        const int gyi = useShared ? s_gy[i] : sorted.gy[off + i];
        const int toai = useShared ? (int)s_toa[i] : (int)sorted.toa[off + i];
        for (int j = i + 1; j < cnt; ++j) {
            const int gxj = useShared ? s_gx[j] : sorted.gx[off + j];
            const int gyj = useShared ? s_gy[j] : sorted.gy[off + j];
            const int toaj = useShared ? (int)s_toa[j] : (int)sorted.toa[off + j];
            if (abs(gxi - gxj) <= d && abs(gyi - gyj) <= d && abs(toai - toaj) <= s) {
                unionHits(labels, off + i, off + j);
            }
        }
    }
}

/**
 * @brief 跨桶边界合并：一 block 一条接缝 (b, b+1)
 *
 * 只有桶 b 尾部（toa ≥ W-s）与桶 b+1 头部（toa ≤ s）的命中可能满足
 * Δt = W - toa_i + toa_j ≤ s，先按 toa 粗筛再做精确判据，参与的命中极少。
 */
__global__ void mergeBucketBoundariesKernel(ClusterInputSoA sorted, const int32_t* offsets,
                                            int32_t* labels) {
    const int b = blockIdx.x; // 接缝编号：桶 b 与桶 b+1
    const int32_t off1 = offsets[b];
    const int32_t cnt1 = offsets[b + 1] - off1;
    const int32_t off2 = offsets[b + 1];
    const int32_t cnt2 = offsets[b + 2] - off2;
    if (cnt1 == 0 || cnt2 == 0) return;

    const int d = PC_D;
    const int s = PC_S_TICKS;
    const int w = PC_W_TICKS;

    for (int i = threadIdx.x; i < cnt1; i += blockDim.x) {
        const int toai = (int)sorted.toa[off1 + i];
        if (toai < w - s) continue; // 不在尾部 halo 窗口
        const int gxi = sorted.gx[off1 + i];
        const int gyi = sorted.gy[off1 + i];
        for (int j = 0; j < cnt2; ++j) {
            const int toaj = (int)sorted.toa[off2 + j];
            if (toaj > s) continue; // 不在头部 halo 窗口
            if (w - toai + toaj > s) continue;
            if (abs(gxi - sorted.gx[off2 + j]) <= d &&
                abs(gyi - sorted.gy[off2 + j]) <= d) {
                unionHits(labels, off1 + i, off2 + j);
            }
        }
    }
}

bool launch_merge_bucket_boundaries(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    int numSlices,
    ClusterBuckets buckets,
    int32_t* labels)
{
    if (!sorted.gx || !sorted.gy || !sorted.toa || numSlices <= 0 || !buckets.offsets ||
        !labels) {
        std::fprintf(stderr, "[pixelCluster] launch_merge_bucket_boundaries 参数无效\n");
        return false;
    }
    if (g_slice_width_ticks <= g_s_ticks) {
        std::fprintf(stderr,
                     "[pixelCluster] L4 需要 slice_width_ticks(%d) > s_ticks(%d)，"
                     "请先 syncClusterParams 配置 slice 宽度\n",
                     g_slice_width_ticks, g_s_ticks);
        return false;
    }
    if (numSlices < 2) {
        return true; // 不足两个桶，无接缝可合并
    }

    mergeBucketBoundariesKernel<<<numSlices - 1, 256, 0, stream>>>(sorted, buckets.offsets,
                                                                   labels);
    const cudaError_t err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L4 kernel 启动失败: %s\n", cudaGetErrorString(err));
        return false;
    }
    return true;
}

/// 扁平化：labels[k] = 根标号（须在所有 union 完成后调用，与 union 不并发）
__global__ void flattenLabelsKernel(const unsigned int* nValid, int32_t* labels) {
    const unsigned int n = *nValid;
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int i = blockIdx.x * blockDim.x + threadIdx.x; i < n; i += stride) {
        int32_t r = labels[i];
        while (labels[r] != r) r = labels[r];
        labels[i] = r;
    }
}

bool launch_cluster_within_buckets(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    int numSlices,
    ClusterBuckets buckets,
    int32_t* labels)
{
    if (!sorted.gx || !sorted.gy || !sorted.toa || !sorted.slice || !sorted.src_idx ||
        !nValid || numSlices <= 0 || !buckets.offsets || !labels) {
        std::fprintf(stderr, "[pixelCluster] launch_cluster_within_buckets 参数无效\n");
        return false;
    }

    const int threads = 256;
    const int blocks = (int)((std::max(capacity, 1u) + threads - 1) / threads);
    initLabelsKernel<<<blocks, threads, 0, stream>>>(nValid, labels);
    clusterBucketKernel<<<numSlices, threads, 0, stream>>>(sorted, buckets.offsets, labels);

    const cudaError_t err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L3 kernel 启动失败: %s\n", cudaGetErrorString(err));
        return false;
    }
    return true;
}

bool launch_flatten_labels(
    cudaStream_t stream,
    const unsigned int* nValid,
    unsigned int capacity,
    int32_t* labels)
{
    if (!nValid || !labels) {
        std::fprintf(stderr, "[pixelCluster] launch_flatten_labels 参数无效\n");
        return false;
    }
    const int threads = 256;
    const int blocks = (int)((std::max(capacity, 1u) + threads - 1) / threads);
    flattenLabelsKernel<<<blocks, threads, 0, stream>>>(nValid, labels);
    const cudaError_t err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] flatten kernel 启动失败: %s\n",
                     cudaGetErrorString(err));
        return false;
    }
    return true;
}

// ============================================================================
// L5 kernels：按 cluster root 重排输出 + 生成紧凑 offsets
// ============================================================================

__global__ void countClusterRootsKernel(const unsigned int* nValid, const int32_t* labels,
                                        unsigned int capacity, int32_t* rootCounts) {
    const unsigned int n = *nValid;
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int i = blockIdx.x * blockDim.x + threadIdx.x; i < n; i += stride) {
        const int32_t root = labels[i];
        if (root >= 0 && (unsigned int)root < capacity) {
            atomicAdd(&rootCounts[root], 1);
        }
    }
}

/**
 * @brief 单 block 分块 exclusive scan。
 *
 * 该实现与 L2 的桶 scan 同思路，适合 Step 5 正确性验证。真实大 N 若 L5 成为瓶颈，
 * 可在不改变 host 接口的前提下替换为多级 scan/CUB。
 */
__global__ void exclusiveScanInt32Kernel(const int32_t* input, int32_t* output,
                                         unsigned int n) {
    __shared__ int32_t tile[1024];
    __shared__ int32_t carry;
    if (threadIdx.x == 0) carry = 0;
    __syncthreads();

    for (unsigned int base = 0; base < n; base += blockDim.x) {
        const unsigned int i = base + threadIdx.x;
        const int32_t v = (i < n) ? input[i] : 0;
        tile[threadIdx.x] = v;
        __syncthreads();
        for (int off = 1; off < (int)blockDim.x; off <<= 1) {
            const int32_t add = (threadIdx.x >= (unsigned)off) ? tile[threadIdx.x - off] : 0;
            __syncthreads();
            tile[threadIdx.x] += add;
            __syncthreads();
        }
        if (i < n) output[i] = carry + tile[threadIdx.x] - v;
        __syncthreads();
        if (threadIdx.x == blockDim.x - 1) carry += tile[threadIdx.x];
        __syncthreads();
    }
}

__global__ void markRootFlagsKernel(const unsigned int* nValid, unsigned int capacity,
                                    const int32_t* rootCounts, int32_t* rootFlags) {
    const unsigned int n = *nValid;
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int i = blockIdx.x * blockDim.x + threadIdx.x; i < capacity; i += stride) {
        rootFlags[i] = (i < n && rootCounts[i] > 0) ? 1 : 0;
    }
}

__global__ void finalizeClusterCountKernel(const unsigned int* nValid, unsigned int capacity,
                                           const int32_t* rootFlags,
                                           const int32_t* rootRanks, int32_t* clusterOffsets,
                                           int32_t* nClusters) {
    if (threadIdx.x != 0 || blockIdx.x != 0) return;
    int32_t nc = 0;
    if (capacity > 0) {
        nc = rootRanks[capacity - 1] + rootFlags[capacity - 1];
    }
    *nClusters = nc;
    clusterOffsets[nc] = (int32_t)(*nValid);
}

__global__ void emitClusterOffsetsAndInitCursorKernel(
    unsigned int capacity,
    const int32_t* rootCounts,
    const int32_t* rootOffsets,
    const int32_t* rootFlags,
    const int32_t* rootRanks,
    int32_t* cursor,
    int32_t* clusterOffsets)
{
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int root = blockIdx.x * blockDim.x + threadIdx.x;
         root < capacity; root += stride) {
        if (!rootFlags[root]) continue;
        const int32_t rank = rootRanks[root];
        clusterOffsets[rank] = rootOffsets[root];
        cursor[root] = rootOffsets[root];
    }
}

__global__ void scatterClusterOutputKernel(const unsigned int* nValid, ClusterInputSoA sorted,
                                           const int32_t* labels, const ParsedData* pAllParsed,
                                           int32_t* cursor, ParsedData* clusteredOutput) {
    const unsigned int n = *nValid;
    const unsigned int stride = gridDim.x * blockDim.x;
    for (unsigned int i = blockIdx.x * blockDim.x + threadIdx.x; i < n; i += stride) {
        const int32_t root = labels[i];
        const int32_t out = atomicAdd(&cursor[root], 1);
        clusteredOutput[out] = pAllParsed[sorted.src_idx[i]];
    }
}

bool launch_emit_cluster_output(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    const int32_t* labels,
    const ParsedData* pAllParsed,
    ParsedData* clusteredOutput,
    int32_t* clusterOffsets,
    int32_t* nClusters,
    ClusterOutputWork work)
{
    if (!sorted.src_idx || !nValid || capacity == 0 || !labels || !pAllParsed ||
        !clusteredOutput || !clusterOffsets || !nClusters || !work.root_counts ||
        !work.root_offsets || !work.root_flags || !work.root_ranks) {
        std::fprintf(stderr, "[pixelCluster] launch_emit_cluster_output 参数无效\n");
        return false;
    }

    cudaError_t err = cudaMemsetAsync(work.root_counts, 0,
                                      (capacity + 1) * sizeof(int32_t), stream);
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L5 root_counts 清零失败: %s\n",
                     cudaGetErrorString(err));
        return false;
    }

    const int threads = 256;
    const int blocks = (int)((std::max(capacity, 1u) + threads - 1) / threads);
    countClusterRootsKernel<<<blocks, threads, 0, stream>>>(nValid, labels, capacity,
                                                            work.root_counts);
    exclusiveScanInt32Kernel<<<1, 1024, 0, stream>>>(work.root_counts, work.root_offsets,
                                                     capacity + 1);
    markRootFlagsKernel<<<blocks, threads, 0, stream>>>(nValid, capacity, work.root_counts,
                                                        work.root_flags);
    exclusiveScanInt32Kernel<<<1, 1024, 0, stream>>>(work.root_flags, work.root_ranks,
                                                     capacity);
    finalizeClusterCountKernel<<<1, 1, 0, stream>>>(nValid, capacity, work.root_flags,
                                                    work.root_ranks, clusterOffsets,
                                                    nClusters);
    emitClusterOffsetsAndInitCursorKernel<<<blocks, threads, 0, stream>>>(
        capacity, work.root_counts, work.root_offsets, work.root_flags, work.root_ranks,
        work.root_counts, clusterOffsets);
    scatterClusterOutputKernel<<<blocks, threads, 0, stream>>>(nValid, sorted, labels,
                                                               pAllParsed, work.root_counts,
                                                               clusteredOutput);

    err = cudaGetLastError();
    if (err != cudaSuccess) {
        std::fprintf(stderr, "[pixelCluster] L5 kernel 启动失败: %s\n", cudaGetErrorString(err));
        return false;
    }
    return true;
}

bool launch_emit_cluster_ring_output(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    const int32_t* labels,
    const ParsedData* pAllParsed,
    ParsedData* ringData,
    int32_t* ringAux,
    unsigned int ringAuxCapacityInts,
    ClusterOutputWork work)
{
    if (!ringData || !ringAux) {
        std::fprintf(stderr, "[pixelCluster] launch_emit_cluster_ring_output 参数无效\n");
        return false;
    }
    if (ringAuxCapacityInts < capacity + 2u) {
        std::fprintf(stderr,
                     "[pixelCluster] L5 ring aux 容量不足: aux=%u ints, 需要至少 %u ints\n",
                     ringAuxCapacityInts, capacity + 2u);
        return false;
    }

    return launch_emit_cluster_output(stream, sorted, nValid, capacity, labels, pAllParsed,
                                      ringData, ringAux + 1, ringAux, work);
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
