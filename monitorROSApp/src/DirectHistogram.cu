#include "DirectHistogram.h"
#include "heatmapProcessor.h"  // HistogramDimensions, MAX_CHIPS
#include "GpuDataUtils.hpp"
#include <iostream>
#include <cstdio>

// =========================================================================
// DirectHistogram 专用 __constant__ 内存
// 与 GlobalGpuHashTable 的 HISTOGRAM_* 独立（不同 .so 不共享符号），
// 用前缀 DH_ 避免重复定义。
// =========================================================================
__constant__ int DH_BINS_1D   = 4096;
__constant__ int DH_COLS_2D   = 448;
__constant__ int DH_ROWS_2D   = 512;
__constant__ int DH_COLS_3D   = 128;
__constant__ int DH_ROWS_3D   = 128;
__constant__ int DH_DEPTH_3D  = 64;
__constant__ int DH_CHIP_OFFSET_ROW[MAX_CHIPS] = {0};
__constant__ int DH_CHIP_OFFSET_COL[MAX_CHIPS] = {0};
__constant__ int DH_NUM_CHIPS = 1;

void syncDirectHistogramDims(const HistogramDimensions& dims) {
    cudaMemcpyToSymbol(DH_BINS_1D,   &dims.bins_1d,  sizeof(int));
    cudaMemcpyToSymbol(DH_COLS_2D,   &dims.cols_2d,  sizeof(int));
    cudaMemcpyToSymbol(DH_ROWS_2D,   &dims.rows_2d,  sizeof(int));
    cudaMemcpyToSymbol(DH_COLS_3D,   &dims.cols_3d,  sizeof(int));
    cudaMemcpyToSymbol(DH_ROWS_3D,   &dims.rows_3d,  sizeof(int));
    cudaMemcpyToSymbol(DH_DEPTH_3D,  &dims.depth_3d, sizeof(int));
    cudaMemcpyToSymbol(DH_CHIP_OFFSET_ROW, dims.chip_offset_row, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(DH_CHIP_OFFSET_COL, dims.chip_offset_col, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(DH_NUM_CHIPS, &dims.num_chips, sizeof(int));
    cudaDeviceSynchronize();
    std::cout << "[syncDirectHistogramDims] 同步完成: "
              << "1D=" << dims.bins_1d
              << ", 2D=" << dims.rows_2d << "x" << dims.cols_2d
              << ", 3D=" << dims.rows_3d << "x" << dims.cols_3d << "x" << dims.depth_3d
              << " (chips=" << dims.num_chips << ")" << std::endl;
}

// =========================================================================
// 核函数：warp-merge + 直接 atomicAdd
// =========================================================================
__global__ void directAggregateKernel(
    const ParsedData* pData, int N, const bool* valid_flags,
    FieldID x_field, FieldID y_field, FieldID z_field,
    VisualizationMode mode,
    int* hist1d, int* hist2d, int* hist3d)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    int lane = threadIdx.x & 31;

    bool valid = (i < N) && valid_flags[i];
    int bin = -1;  // -1 作为无效标记

    if (valid) {
        const ParsedData& pd = pData[i];
        int x = static_cast<int>(GpuDataUtils::getFieldValue(pd, x_field));

        if (mode == VisualizationMode::D1) {
            if (x >= 0 && x < DH_BINS_1D) bin = x;
        } else {
            int y = static_cast<int>(GpuDataUtils::getFieldValue(pd, y_field));

            // 多芯片拼图
            if (DH_NUM_CHIPS > 1) {
                int chip_id = pd.TPX4_ID;
                if (chip_id >= 0 && chip_id < DH_NUM_CHIPS) {
                    if (x_field == FIELD_Col) x += DH_CHIP_OFFSET_COL[chip_id];
                    if (x_field == FIELD_Row) x += DH_CHIP_OFFSET_ROW[chip_id];
                    if (y_field == FIELD_Col) y += DH_CHIP_OFFSET_COL[chip_id];
                    if (y_field == FIELD_Row) y += DH_CHIP_OFFSET_ROW[chip_id];
                }
            }

	            if (mode == VisualizationMode::D2) {
	                if (x >= 0 && x < DH_COLS_2D && y >= 0 && y < DH_ROWS_2D) {
	                    bin = y * DH_COLS_2D + x;
	                }
	            } else { // D3
                int z = static_cast<int>(GpuDataUtils::getFieldValue(pd, z_field));
                if (x >= 0 && x < DH_COLS_3D && y >= 0 && y < DH_ROWS_3D &&
                    z >= 0 && z < DH_DEPTH_3D) {
	                    bin = z * (DH_ROWS_3D * DH_COLS_3D) + y * DH_COLS_3D + x;
	                }
	            }

	            if (i < 16 || (bin >= 0 && i < 2048)) {
	                printf("[directHeatmap] i=%d valid=%u mode=%d PID=%llu SID=%u TPX4=%u localCol=%d localRow=%d x=%d y=%d bin=%d dims=%dx%d\\n",
	                       i,
	                       (unsigned int)valid,
	                       (int)mode,
	                       (unsigned long long)pd.PID,
	                       (unsigned int)pd.SID,
	                       (unsigned int)pd.TPX4_ID,
	                       pd.Col,
	                       pd.Row,
	                       x,
	                       y,
	                       bin,
	                       DH_COLS_2D,
	                       DH_ROWS_2D);
	            }
	        }
	    }

    // 全 warp 必须一起执行 match_any（无效 lane 用 -1，自成一组不影响有效组）
    unsigned int mask = __match_any_sync(0xFFFFFFFFu, bin);

    if (!valid || bin < 0) return;

    int count  = __popc(mask);
    int leader = __ffs(mask) - 1;
    if (lane != leader) return;

    int* hist = (mode == VisualizationMode::D1) ? hist1d :
                (mode == VisualizationMode::D2) ? hist2d : hist3d;
    atomicAdd(&hist[bin], count);
}

// =========================================================================
// 成员函数
// =========================================================================
void DirectHistogram::aggregate(const ParsedData* pData, int num_elements,
                                 const bool* valid_flags,
                                 FieldID x_field, FieldID y_field, FieldID z_field,
                                 VisualizationMode mode, cudaStream_t stream,
                                 int* hist1d, int* hist2d, int* hist3d,
                                 size_t hist_size_bytes)
{
    // 不在这里清零 histogram：清零由 heatmapProcessor 基于 publish 触发，
    // 两次 publish 之间的所有 aggregate 累加到同一 hist（时间窗口累积）
    (void)hist_size_bytes;

    if (num_elements <= 0) return;
    int blocks = (num_elements + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    directAggregateKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(
        pData, num_elements, valid_flags,
        x_field, y_field, z_field, mode,
        hist1d, hist2d, hist3d
    );
}
