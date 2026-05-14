// eventBuilder_kernel_warp_opt.cu
// Warp级共享内存优化版本
//
// 核心优化策略：
// 1. 保持Grid-Stride Loop调度，确保100% GPU利用率
// 2. 在Warp级别动态检测批次一致性
// 3. 当Warp内≥50%线程处理同一批次时，使用共享内存缓存包头
// 4. 否则保持原有的全局内存访问方式

#include "eventBuilder_kernel_warp_opt.h"
#include "heatmapProcessor.h"  // HistogramDimensions, MAX_CHIPS
#include <cuda_runtime.h>
#include <iostream>
#include <algorithm>
#include "cudaRingPD.h"
#include <cstdio>

// 芯片布局常量（eventBuilder 编译单元独立的 __constant__，
// 通过 syncChipLayoutToEventBuilder() 从 CPU 端写入）
__constant__ int EB_CHIP_OFFSET_ROW[MAX_CHIPS] = {0};
__constant__ int EB_CHIP_OFFSET_COL[MAX_CHIPS] = {0};
__constant__ int EB_NUM_CHIPS = 1;
__constant__ int EB_GLOBAL_COLS = 450;  // 全局图像列数，用于 POS 计算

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

// bar 中的包头布局（32字节，不含 magic word，magic 在 dataPacker 中被跳过）
struct __attribute__((packed)) RawPacketHeader {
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

// Warp级包头缓存结构（多batch优化版本）
// 每个Warp支持缓存多个batch的包头信息
struct WarpHeaderCache {
    uint64_t t0;           // 时间戳T0
    uint64_t t0_sync;      // 同步时间戳
    uint64_t pid;          // 包ID
    uint16_t sid;          // 序列ID
    uint8_t  feb_id;       // 前端板ID
    uint8_t  tpx4_id;      // TPX4芯片编号 (0~3)
};

// 每个Warp最多缓存的batch数量
#define MAX_CACHED_BATCHES 8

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

/**
 * @brief Warp内协作收集所有unique batch（去重）
 *
 * 策略：使用共享内存作为临时存储，每个线程检查自己的batch是否已被记录
 *
 * @param my_batch_idx 当前线程的batch索引
 * @param lane_id Warp内线程ID（0-31）
 * @param unique_batches 输出：unique batch列表（共享内存数组）
 * @param unique_count 输出：unique batch数量（共享内存变量）
 */
__device__ void collect_unique_batches_in_warp(
    int my_batch_idx,
    int lane_id,
    int* unique_batches,      // 共享内存数组，大小至少32
    int* unique_count)        // 共享内存变量
{
    // 步骤1：Warp内第一个线程初始化计数器
    if (lane_id == 0) {
        *unique_count = 0;
    }
    __syncwarp();

    // 步骤2：每个线程依次检查自己的batch是否已在列表中
    // 使用线性扫描（最多32个batch，足够高效）
    for (int check_lane = 0; check_lane < 32; check_lane++) {
        if (lane_id == check_lane) {
            // 当前线程检查自己的batch是否已被前面的线程记录
            bool already_exists = false;
            int current_count = *unique_count;

            for (int i = 0; i < current_count; i++) {
                if (unique_batches[i] == my_batch_idx) {
                    already_exists = true;
                    break;
                }
            }

            // 如果是新batch，添加到列表
            if (!already_exists) {
                unique_batches[current_count] = my_batch_idx;
                *unique_count = current_count + 1;
            }
        }
        __syncwarp();  // 确保每个线程完成检查后再继续
    }
}

// ============================================================================
// Warp级共享内存优化Kernel（核心改进）
// ============================================================================

/**
 * @brief 多Batch共享内存优化的数据处理内核
 *
 * 核心优化策略（改进版）：
 * 1. 保持Grid-Stride Loop调度（确保高资源利用率）
 * 2. Warp内协作收集所有unique batch
 * 3. 将所有unique batch的包头加载到共享内存（最多8个）
 * 4. 每个线程查表访问对应的batch包头
 *
 * 共享内存使用：
 * - 每个Block最多8个Warp（256线程/32=8）
 * - 每个Warp缓存最多8个batch（每个40字节）
 * - 每个Warp约320字节，8个Warp共2.5KB << 48KB限制
 *
 * 同步策略：
 * - 仅使用__syncwarp()（Warp级同步，约5周期）
 * - 避免__syncthreads()（Block级同步，约50周期）
 */
__global__ void processBarDataWarpOptKernel(
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData)
{
    const int WARP_SIZE = 32;

    // 线程索引计算
    unsigned int tid = blockIdx.x * blockDim.x + threadIdx.x;  // 全局线程ID
    unsigned int stride = gridDim.x * blockDim.x;              // Grid-Stride步长
    int lane_id = threadIdx.x % WARP_SIZE;                     // Warp内线程ID（0-31）
    int warp_id = threadIdx.x / WARP_SIZE;                     // Block内Warp ID

    // ========================================================================
    // 共享内存声明：多batch优化
    // ========================================================================
    __shared__ WarpHeaderCache warp_cache[8][MAX_CACHED_BATCHES];  // 8个Warp，每个缓存最多8个batch
    __shared__ int cached_batch_ids[8][MAX_CACHED_BATCHES];        // 记录每个槽位存的batch索引
    __shared__ int num_cached_batches[8];                          // 每个Warp实际缓存的batch数量
    __shared__ int unique_batch_list[8][32];                       // Warp内unique batch收集临时空间
    __shared__ int unique_batch_count[8];                          // Warp内unique batch计数器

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
        // 步骤2：Warp内协作收集所有unique batch
        // ====================================================================
        collect_unique_batches_in_warp(
            my_batch_idx,
            lane_id,
            unique_batch_list[warp_id],
            &unique_batch_count[warp_id]
        );

        // ====================================================================
        // 步骤3：协作加载batch包头到共享内存
        // ====================================================================
        int num_batches_to_cache = min(unique_batch_count[warp_id], MAX_CACHED_BATCHES);

        // 每个线程负责加载一个batch（如果lane_id < num_batches_to_cache）
        if (lane_id < num_batches_to_cache) {
            int batch_to_load = unique_batch_list[warp_id][lane_id];
            const BatchInfo batch = batchInfo[batch_to_load];
            const RawPacketHeader* pHeader =
                (const RawPacketHeader*)(barData + batch.batchStartOffset);

            // 加载包头到共享内存
            warp_cache[warp_id][lane_id].t0 = pHeader->t0;
            warp_cache[warp_id][lane_id].t0_sync = pHeader->t0_sync;
            uint64_t pid_sid_word = pHeader->pid_sid_feb_word;
            warp_cache[warp_id][lane_id].pid = pid_sid_word >> 16;
            warp_cache[warp_id][lane_id].sid = (pid_sid_word & 0xFFFF) >> 7;
            warp_cache[warp_id][lane_id].feb_id = (pid_sid_word & 0x7F) >> 2;
            warp_cache[warp_id][lane_id].tpx4_id = pid_sid_word & 0x3;

            // 记录batch索引
            cached_batch_ids[warp_id][lane_id] = batch_to_load;
        }

        // 记录实际缓存数量
        if (lane_id == 0) {
            num_cached_batches[warp_id] = num_batches_to_cache;
        }

        __syncwarp();  // 确保所有batch包头都已加载

        // ====================================================================
        // 步骤4：查找当前线程的batch并读取包头
        // ====================================================================
        uint64_t t0, t0_sync, pid;
        uint16_t sid;
        uint8_t feb_id;
        uint8_t tpx4_id;

        // 在缓存中查找当前线程的batch
        bool found_in_cache = false;
        for (int cache_idx = 0; cache_idx < num_cached_batches[warp_id]; cache_idx++) {
            if (cached_batch_ids[warp_id][cache_idx] == my_batch_idx) {
                // 从共享内存读取
                t0 = warp_cache[warp_id][cache_idx].t0;
                t0_sync = warp_cache[warp_id][cache_idx].t0_sync;
                pid = warp_cache[warp_id][cache_idx].pid;
                sid = warp_cache[warp_id][cache_idx].sid;
                feb_id = warp_cache[warp_id][cache_idx].feb_id;
                tpx4_id = warp_cache[warp_id][cache_idx].tpx4_id;
                found_in_cache = true;
                break;
            }
        }

        // Fallback：如果没在缓存中找到（理论上不应该发生，除非batch数>8）
        if (!found_in_cache) {
            const BatchInfo batch = batchInfo[my_batch_idx];
            const RawPacketHeader* pHeader =
                (const RawPacketHeader*)(barData + batch.batchStartOffset);

            t0 = pHeader->t0;
            t0_sync = pHeader->t0_sync;
            uint64_t pid_sid_word = pHeader->pid_sid_feb_word;
            pid = pid_sid_word >> 16;
            sid = (pid_sid_word & 0xFFFF) >> 7;
            feb_id = (pid_sid_word & 0x7F) >> 2;
            tpx4_id = pid_sid_word & 0x3;
        }

        // ====================================================================
        // 步骤5：计算数据块偏移量并解析TPX4数据
        // ====================================================================
        const BatchInfo targetBatch = batchInfo[my_batch_idx];
        unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
        unsigned int dataOffset = targetBatch.batchStartOffset + headSize + indexInBatch * 8;

        // 读取并解析64位TPX4数据
        uint64_t* value_ptr = (uint64_t*)(barData + dataOffset);
        ParsedData single_parse_result = parse64bit(*value_ptr);

        // ====================================================================
        // 步骤6：组合所有信息到输出结构体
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
        if (EB_NUM_CHIPS > 1 && tpx4_id >= 0 && tpx4_id < EB_NUM_CHIPS) {
            global_row += EB_CHIP_OFFSET_ROW[tpx4_id];
            global_col += EB_CHIP_OFFSET_COL[tpx4_id];
        }
        pParsedData[i].POS = global_row * EB_GLOBAL_COLS + global_col;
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
extern "C" bool launch_gpu_kernel_warp_opt_only(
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
        fprintf(stderr, "Error: Invalid parameters for launch_gpu_kernel_warp_opt_only\n");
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

    // 步骤3: 启动Warp优化版本的Kernel
    processBarDataWarpOptKernel<<<gridDim, blockDim, 0, stream>>>(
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
bool launch_process_bar_data_kernel_warp_opt(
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

    processBarDataWarpOptKernel<<<gridDim, blockDim, 0, context->stream>>>(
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
    std::cout << "/////////////// Warp-Optimized Kernel: CUDA stream synchronize success ///////////// " << std::endl;
    return true;
}
