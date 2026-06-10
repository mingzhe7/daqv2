/**
 * @file pixelCluster.cu
 * @brief GPU 像素聚类模块实现（当前：L1 解析 + 过滤 + SoA 提取）
 *
 * 解析逻辑与 eventBuilder 共用 tpx4Parse.cuh 的 parse64bit，保证两处行为一致；
 * 有效命中压实采用 warp 聚合原子（一个 warp 一次 atomicAdd），
 * 与 DirectHistogram 的 warp-merge 压原子套路同源。
 */
#include "pixelCluster.h"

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
