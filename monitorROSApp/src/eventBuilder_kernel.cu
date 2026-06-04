// eventBuilder_kernel.cu
// Grid-stride TPX4 event parser.
//
// Event data is read as consecutive 64-bit words. Adjacent threads naturally
// produce coalesced global loads, so no shared-memory staging is used here.

#include "eventBuilder_kernel.h"
#include "heatmapProcessor.h"  // HistogramDimensions, MAX_CHIPS
#include <cuda_runtime.h>
#include <iostream>
#include "cudaRingPD.h"
#include <cstdio>

// 芯片布局常量（eventBuilder 编译单元独立的 __constant__，
// 通过 syncChipLayoutToEventBuilder() 从 CPU 端写入）
__constant__ int EB_CHIP_OFFSET_ROW[MAX_CHIPS] = {0};
__constant__ int EB_CHIP_OFFSET_COL[MAX_CHIPS] = {0};
__constant__ int EB_NUM_CHIPS = 1;
__constant__ int EB_GLOBAL_COLS = 448;  // 全局图像列数，用于 POS 计算
__device__ unsigned int EB_VALID_DEBUG_COUNT = 0;

void syncChipLayoutToEventBuilder(const HistogramDimensions& dims) {
    cudaMemcpyToSymbol(EB_CHIP_OFFSET_ROW, dims.chip_offset_row, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(EB_CHIP_OFFSET_COL, dims.chip_offset_col, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(EB_NUM_CHIPS, &dims.num_chips, sizeof(int));
    cudaMemcpyToSymbol(EB_GLOBAL_COLS, &dims.cols_2d, sizeof(int));
    cudaDeviceSynchronize();
}

// ============================================================================
// CUDA上下文管理
// ============================================================================

struct CudaContext {
    cudaStream_t stream;
    cudaEvent_t event;
};

cudaStream_t get_cuda_stream(const CudaContext* context) {
    if (!context) {
        throw std::runtime_error("Invalid CUDA context");
    }
    return context->stream;
}

CudaContext* create_cuda_context() {
    CudaContext* context = new(std::nothrow) CudaContext();
    if (!context) {
        std::cerr << "Failed to allocate memory for CudaContext" << std::endl;
        return nullptr;
    }
    if (cudaStreamCreate(&context->stream) != cudaSuccess) {
        std::cerr << "Failed to create CUDA stream" << std::endl;
        delete context;
        return nullptr;
    }
    if (cudaEventCreate(&context->event) != cudaSuccess) {
        std::cerr << "Failed to create CUDA event" << std::endl;
        cudaStreamDestroy(context->stream);
        delete context;
        return nullptr;
    }
    return context;
}

void destroy_cuda_context(CudaContext* context) {
    if (context != nullptr) {
        cudaStreamSynchronize(context->stream);
        cudaStreamDestroy(context->stream);
        cudaEventDestroy(context->event);
        delete context;
    }
}

// ============================================================================
// 数据结构定义
// ============================================================================

// bar 中的包头布局（40字节，包含 UDP/DAQ 帧头 magic word）
struct __attribute__((packed)) RawPacketHeader {
    uint64_t magic_word;        // 数据段标记: a0...b0 或 c0...d0
    uint64_t t0;                // 时间戳T0
    uint64_t t0_sync;           // 同步时间戳
    uint64_t pid_sid_feb_word;  // PID/SID/FEB_ID复合字段
    uint64_t size_field;        // 数据大小字段（不参与解析，仅占位）
};

// 批次元数据
struct BatchInfo {
    unsigned int cumulativeDataBlocks;  // 累积数据块数
    unsigned int batchStartOffset;      // 批次起始偏移
};

// ============================================================================
// 设备端辅助函数
// ============================================================================

/**
 * @brief TPX4 64位数据解析函数
 *
 * 解析TPX4像素数据的各个位字段，并计算二维坐标
 */
__host__ __device__ ParsedData parse64bit(uint64_t data) {
    ParsedData pd;

    // 位字段提取
    pd.Top          = (data >> 63) & 0x1;
    pd.EoC          = (data >> 55) & 0xFF;
    pd.SPGroup      = (data >> 51) & 0xF;
    pd.SPixel       = (data >> 49) & 0x3;
    pd.Pixel        = (data >> 46) & 0x1F;
    pd.ToA          = (data >> 30) & 0xFFFF;
    pd.ufToA_start  = (data >> 26) & 0xF;
    pd.ufToA_stop   = (data >> 22) & 0xF;
    pd.fToA_rise    = (data >> 17) & 0x1F;
    pd.fToA_fall    = (data >> 12) & 0x1F;
    pd.ToT          = (data >> 1)  & 0x7FF;
    pd.Pileup       = data & 0x1;

    // 坐标转换（考虑Top位影响）
    int Eoc = pd.EoC;
    int Sp = pd.SPGroup;
    int Pix = pd.Pixel;

    if (pd.Top) {
        Eoc = 223 - pd.EoC;
        Sp  = 15  - pd.SPGroup;
        Pix = 31  - pd.Pixel;
    }

    pd.Col = 2 * Eoc + (int)((Pix % 8) / 4);
    pd.Row = Pix % 4 + (int)(Pix / 8) * 4 + Sp * 16 + pd.Top * 256;

    return pd;
}

/**
 * @brief 二分查找数据块所属批次
 *
 * 时间复杂度：O(log N)
 * 查找最后一个满足 cumulativeDataBlocks <= globalDataBlockIndex 的批次
 */
__device__ int find_batch_idx_binary_search(
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int globalDataBlockIndex)
{
    int low = 0;
    int high = batchCount - 1;
    int result = 0;

    while (low <= high) {
        int mid = low + (high - low) / 2;
        if (batchInfo[mid].cumulativeDataBlocks <= globalDataBlockIndex) {
            result = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return result;
}

// ============================================================================
// Grid-stride event parser kernel
// ============================================================================

/**
 * @brief Parse TPX4 events from packet batches.
 *
 * Each thread handles one or more 64-bit event words. Header fields are read
 * directly from global memory; they are small and cache-friendly, while event
 * data loads remain naturally coalesced across adjacent threads.
 */
__global__ void parseTpx4EventDataKernel(
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData)
{
    unsigned int tid = blockIdx.x * blockDim.x + threadIdx.x;  // 全局线程ID
    unsigned int stride = gridDim.x * blockDim.x;              // Grid-Stride步长

    // ========================================================================
    // Grid-Stride Loop：保持原有的高资源利用率调度
    // ========================================================================
    for (unsigned int i = tid; i < totalDataBlocks; i += stride) {
        // i 是当前线程要处理的数据块的全局索引

        // ====================================================================
        // 步骤1：二分查找当前数据块所属的批次
        // ====================================================================
        int my_batch_idx = find_batch_idx_binary_search(batchInfo, batchCount, i);

        // ====================================================================
        // 步骤2：直接读取包头，计算数据块偏移量并解析TPX4数据
        // ====================================================================
        const BatchInfo targetBatch = batchInfo[my_batch_idx];
        const RawPacketHeader* pHeader =
            (const RawPacketHeader*)(barData + targetBatch.batchStartOffset);

        uint64_t t0 = pHeader->t0;
        uint64_t t0_sync = pHeader->t0_sync;
        uint64_t pid_sid_word = pHeader->pid_sid_feb_word;
        uint64_t pid = pid_sid_word >> 16;
        uint16_t sid = (pid_sid_word & 0xFFFF) >> 7;
        uint8_t feb_id = (pid_sid_word & 0x7F) >> 2;
        uint8_t tpx4_id = pid_sid_word & 0x3;

        unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
        unsigned int dataOffset = targetBatch.batchStartOffset + headSize + indexInBatch * 8;

	        // 读取并解析64位TPX4数据
	        uint64_t* value_ptr = (uint64_t*)(barData + dataOffset);
	        uint64_t raw_word = *value_ptr;
	        ParsedData single_parse_result = parse64bit(raw_word);

        // ====================================================================
        // 步骤3：组合所有信息到输出结构体
        // ====================================================================
        pParsedData[i] = single_parse_result;  // 拷贝TPX4解析结果

        // 填充包头信息
        pParsedData[i].T0 = t0;
        pParsedData[i].T0_sync = t0_sync;
        pParsedData[i].PID = pid;
        pParsedData[i].SID = sid;
        pParsedData[i].FEB_ID = feb_id;
        pParsedData[i].TPX4_ID = tpx4_id;

        // 计算派生字段
        uint16_t t0_sync_low16 = t0_sync & 0xFFFF;
        pParsedData[i].TOF = (uint16_t)single_parse_result.ToA - t0_sync_low16;  // 飞行时间

        // 计算全局绝对位置（考虑多芯片偏移）
        int global_row = single_parse_result.Row;
        int global_col = single_parse_result.Col;
	        if (EB_NUM_CHIPS > 1 && tpx4_id < EB_NUM_CHIPS) {
	            global_row += EB_CHIP_OFFSET_ROW[tpx4_id];
	            global_col += EB_CHIP_OFFSET_COL[tpx4_id];
	        }
	        pParsedData[i].POS = global_row * EB_GLOBAL_COLS + global_col;

		        bool is_valid_event = single_parse_result.EoC <= 223 &&
		            single_parse_result.Col >= 0 && single_parse_result.Col <= 447 &&
		            single_parse_result.Row >= 0 && single_parse_result.Row <= 511;
		        if (is_valid_event) {
		            unsigned int debug_index = atomicAdd(&EB_VALID_DEBUG_COUNT, 1u);
		            if (debug_index < 64) {
		                printf("[eventBuilder][valid] #%u i=%u batch=%d idx=%u raw=0x%016llx PID=%llu SID=%u TPX4=%u Top=%u EoC=%u Pixel=%u ToA=%u ToT=%u Col=%d Row=%d globalCol=%d globalRow=%d\n",
		                       debug_index + 1,
		                       i,
		                       my_batch_idx,
		                       indexInBatch,
		                       (unsigned long long)raw_word,
		                       (unsigned long long)pid,
		                       (unsigned int)sid,
		                       (unsigned int)tpx4_id,
		                       (unsigned int)single_parse_result.Top,
		                       (unsigned int)single_parse_result.EoC,
		                       (unsigned int)single_parse_result.Pixel,
		                       (unsigned int)single_parse_result.ToA,
		                       (unsigned int)single_parse_result.ToT,
		                       single_parse_result.Col,
		                       single_parse_result.Row,
		                       global_col,
		                       global_row);
		            }
		        }
	    }
	}

// ============================================================================
// 主机端接口函数（保持与原版本兼容）
// ============================================================================

/**
 * @brief 简化的GPU核函数启动接口（仅启动kernel）
 *
 * @param stream CUDA流
 * @param barData BAR数据指针
 * @param batchInfo 批次信息数组（主机端）
 * @param batchCount 批次数量
 * @param totalDataBlocks 总数据块数
 * @param pParsedData 输出缓冲区
 * @param out_d_batchInfo 输出GPU端BatchInfo指针（用于释放）
 * @return bool 成功返回true
 */
extern "C" bool launch_tpx4_event_kernel_only(
    cudaStream_t stream,
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData,
    BatchInfo** out_d_batchInfo,
    int headSize
) {
    if (stream == nullptr || barData == nullptr || batchInfo == nullptr ||
        batchCount <= 0 || totalDataBlocks == 0 || pParsedData == nullptr) {
        fprintf(stderr, "Error: Invalid parameters for launch_tpx4_event_kernel_only\n");
        return false;
    }

    // 步骤1: 分配并拷贝BatchInfo到GPU
    BatchInfo* d_batchInfo;
    cudaError_t err = cudaMalloc(&d_batchInfo, batchCount * sizeof(BatchInfo));
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to allocate memory for BatchInfo on device: %s\n", cudaGetErrorString(err));
        return false;
    }

    err = cudaMemcpyAsync(d_batchInfo, batchInfo, batchCount * sizeof(BatchInfo),
                          cudaMemcpyHostToDevice, stream);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to copy BatchInfo to device: %s\n", cudaGetErrorString(err));
        cudaFree(d_batchInfo);
        return false;
    }

    // 步骤2: 配置Kernel启动参数
    const unsigned int threadsPerBlock = 256;  // 每块256线程（8个Warp）
    const unsigned int blocksPerGrid = 256;    // 256个块（保持与原版本一致）

    dim3 gridDim(blocksPerGrid);
    dim3 blockDim(threadsPerBlock);

    unsigned int zero_debug_count = 0;
    cudaMemcpyToSymbolAsync(EB_VALID_DEBUG_COUNT, &zero_debug_count,
                            sizeof(zero_debug_count), 0,
                            cudaMemcpyHostToDevice, stream);

    // 步骤3: 启动TPX4事件解析Kernel
    parseTpx4EventDataKernel<<<gridDim, blockDim, 0, stream>>>(
        barData,
        d_batchInfo,
        batchCount,
        headSize,
        totalDataBlocks,
        pParsedData
    );

    // 步骤4: 检查启动错误
    cudaError_t launchError = cudaGetLastError();
    if (launchError != cudaSuccess) {
        fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
        cudaFree(d_batchInfo);
        return false;
    }

    // 返回GPU内存指针供调用者释放
    if (out_d_batchInfo) {
        *out_d_batchInfo = d_batchInfo;
    }

    return true;
}

/**
 * @brief 完整的Kernel启动接口（向后兼容原版本）
 *
 * @param context CUDA上下文
 * @param barData BAR数据指针
 * @param batchCount 批次数量
 * @param headSize 包头大小
 * @param endSize 包尾大小
 * @param batchSizes 每个批次的数据大小数组
 * @param pParsedData 输出缓冲区
 * @param totalDataBlocks 输出：总数据块数
 * @return bool 成功返回true
 */
bool launch_process_bar_data_tpx4_event_kernel(
    CudaContext* context,
    char* barData,
    int batchCount,
    int headSize,
    int endSize,
    unsigned int* batchSizes,
    ParsedData* pParsedData,
    unsigned int& totalDataBlocks)
{
    if (context == nullptr || batchCount == 0) {
        return true;
    }

    // 步骤1: 在CPU上准备批处理元数据
    const int BYTES_PER_DATA_ITEM = 8;
    BatchInfo* h_batchInfo = new BatchInfo[batchCount];
    unsigned int cumulativeOffset = 0;
    totalDataBlocks = 0;

    for (int i = 0; i < batchCount; i++) {
        h_batchInfo[i].cumulativeDataBlocks = totalDataBlocks;
        h_batchInfo[i].batchStartOffset = cumulativeOffset;

        totalDataBlocks += (batchSizes[i] + BYTES_PER_DATA_ITEM - 1) / BYTES_PER_DATA_ITEM;

        unsigned int batchTotalSize = headSize + batchSizes[i] + endSize;
        unsigned int alignedBatchTotalSize = (batchTotalSize + 7) & ~7;  // 8字节对齐
        cumulativeOffset += alignedBatchTotalSize;
    }

    if (totalDataBlocks == 0) {
        delete[] h_batchInfo;
        return true;
    }

    // 步骤2: 分配GPU内存并拷贝BatchInfo
    BatchInfo* d_batchInfo;
    cudaError_t err = cudaMalloc(&d_batchInfo, batchCount * sizeof(BatchInfo));
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to allocate memory for BatchInfo on device: %s\n", cudaGetErrorString(err));
        delete[] h_batchInfo;
        return false;
    }

    err = cudaMemcpyAsync(d_batchInfo, h_batchInfo, batchCount * sizeof(BatchInfo),
                          cudaMemcpyHostToDevice, context->stream);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to copy BatchInfo to device: %s\n", cudaGetErrorString(err));
        cudaFree(d_batchInfo);
        delete[] h_batchInfo;
        return false;
    }

    // 步骤3: 配置并启动Kernel
    const unsigned int threadsPerBlock = 256;
    const unsigned int blocksPerGrid = 256;

    dim3 gridDim(blocksPerGrid);
    dim3 blockDim(threadsPerBlock);

    unsigned int zero_debug_count = 0;
    cudaMemcpyToSymbolAsync(EB_VALID_DEBUG_COUNT, &zero_debug_count,
                            sizeof(zero_debug_count), 0,
                            cudaMemcpyHostToDevice, context->stream);

    parseTpx4EventDataKernel<<<gridDim, blockDim, 0, context->stream>>>(
        barData,
        d_batchInfo,
        batchCount,
        headSize,
        totalDataBlocks,
        pParsedData
    );

    // 步骤4: 检查、同步和清理
    cudaError_t launchError = cudaGetLastError();
    if (launchError != cudaSuccess) {
        fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
        cudaFree(d_batchInfo);
        delete[] h_batchInfo;
        return false;
    }

    cudaError_t syncError = cudaStreamSynchronize(context->stream);
    if (syncError != cudaSuccess) {
        fprintf(stderr, "CUDA stream sync error after kernel launches: %s\n", cudaGetErrorString(syncError));
        cudaFree(d_batchInfo);
        delete[] h_batchInfo;
        return false;
    }

    cudaFree(d_batchInfo);
    delete[] h_batchInfo;
    std::cout << "/////////////// TPX4 event parser kernel: CUDA stream synchronize success ///////////// " << std::endl;
    return true;
}
