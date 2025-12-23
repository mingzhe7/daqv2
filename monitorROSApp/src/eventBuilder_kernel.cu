// eventBuild_kernel.cu

#include "eventBuilder_kernel.h"
#include <cuda_runtime.h>
#include <iostream>
#include <algorithm> // for std::min
#include "cudaRingPD.h"
#include <cstdio>

// --- CUDA上下文定义与实现 (无变动) ---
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
//定义一个结构体来映射原始数据包中包头的内存布局
struct __attribute__((packed)) RawPacketHeader {
    uint64_t magic_word;        // 字节偏移 0-7:  例如 0xa0a0a0a0b0b0b0b0
    uint64_t t0;                // 字节偏移 8-15: T0
    uint64_t t0_sync;           // 字节偏移 16-23: T0_sync
    uint64_t pid_sid_feb_word;  // 字节偏移 24-31: 包含 PID, SID, FEB ID 的64位字
    // 
};


// 解析函数 
__host__ __device__  ParsedData parse64bit(uint64_t data) {
    ParsedData pd;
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
    //pd.POS = pd.Row * 512 + pd.Col; // 计算位置
    
    return pd;
}

// --- 设备代码 (包含二分搜索优化) ---

// 辅助结构体 
struct BatchInfo {
    unsigned int cumulativeDataBlocks;
    unsigned int batchStartOffset;
};

/**
 * @brief 在设备端使用二分搜索高效地查找数据块所属的批处理索引。
 *
 * @param batchInfo 指向批处理信息数组的指针。
 * @param batchCount 批处理的总数。
 * @param globalDataBlockIndex 要查找的数据块的全局索引。
 * @return int 目标批处理在batchInfo数组中的索引。
 */
__device__ int find_batch_idx_binary_search(
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int globalDataBlockIndex)
{
    // 经典的二分搜索算法。
    // 我们要查找的是最后一个满足 batchInfo[idx].cumulativeDataBlocks <= globalDataBlockIndex 的索引。
    int low = 0;
    int high = batchCount - 1;
    int result = 0; // 默认返回第一个batch，以防万一

    while (low <= high) {
        int mid = low + (high - low) / 2; // 防止整数溢出
        if (batchInfo[mid].cumulativeDataBlocks <= globalDataBlockIndex) {
            // 这个批次是一个可能的候选项。
            // 真正的目标可能是当前批次或它之后的批次。
            result = mid;
            low = mid + 1; // 继续在右半部分搜索
        } else {
            // 这个批次的起始点太晚了，在左半部分搜索。
            high = mid - 1;
        }
    }
    return result;
}
// --- 设备代码 (Device Code) ---
__global__ void processBarDataGridStrideKernel(
    char* barData, 
    const BatchInfo* batchInfo,
    int batchCount, 
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData) 
{
    // 定义探测器的几何尺寸常量。
    
    const int NUM_COLUMNS = 512;

    // 1. 使用网格跨步循环（Grid-Stride Loop）来让固定数量的线程处理任意数量的数据
    unsigned int i = blockIdx.x * blockDim.x + threadIdx.x;
    unsigned int stride = gridDim.x * blockDim.x;

    for (; i < totalDataBlocks; i += stride) {
        // 'i' 是当前线程要处理的64位TPX4数据块的全局索引

        // 2. 使用二分查找高效地定位 'i' 所属的数据包（batch）
        int targetBatchIdx = find_batch_idx_binary_search(batchInfo, batchCount, i);
        const BatchInfo targetBatch = batchInfo[targetBatchIdx];

        // 3. 根据定位到的数据包信息，直接在GPU上解析其包头
        const RawPacketHeader* pHeader = (const RawPacketHeader*)(barData + targetBatch.batchStartOffset);
        
        uint64_t t0 = pHeader->t0;
        uint64_t t0_sync = pHeader->t0_sync;
        uint64_t pid_sid_word = pHeader->pid_sid_feb_word;
        
        uint64_t pid = pid_sid_word >> 16;
        uint16_t sid = (pid_sid_word & 0xFFFF) >> 7;
        uint8_t  feb_id = (pid_sid_word & 0x7F) >> 2;

        // 4. 计算当前64位TPX4数据块在内存中的精确偏移量
        unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
        unsigned int dataOffset = targetBatch.batchStartOffset + headSize + indexInBatch * 8;

        // 5. 读取并调用设备函数解析TPX4数据本身
        uint64_t* value_ptr = (uint64_t*)(barData + dataOffset);
        ParsedData single_parse_result = parse64bit(*value_ptr);

        // 6. 组合所有解析出的信息到最终的输出结构体中
        pParsedData[i] = single_parse_result; // 首先拷贝所有通过parse64bit解析出的字段
        pParsedData[i].T0 = t0;
        pParsedData[i].T0_sync = t0_sync;
        pParsedData[i].PID = pid;
        pParsedData[i].SID = sid;
        pParsedData[i].FEB_ID = feb_id;
        
        // 7. 计算 TOF 和 POS
        // TOF 计算：利用16位无符号整数的环绕特性实现高效计算
        uint16_t t0_sync_low16 = t0_sync & 0xFFFF;
        pParsedData[i].TOF = (uint16_t)single_parse_result.ToA - t0_sync_low16;
        
        // POS 计算：将二维的行列坐标转换为一维的绝对位置
        pParsedData[i].POS = single_parse_result.Row * NUM_COLUMNS + single_parse_result.Col;
    }
}


// 最终优化的内核：采用网格跨步循环和二分搜索
// __global__ void processBarDataGridStrideKernel(
//     char* barData, 
//     const BatchInfo* batchInfo,
//     int batchCount, 
//     int headSize,
//     unsigned int totalDataBlocks,
//     ParsedData* pParsedData) 
// {
//     // 1. 计算当前线程的全局ID和总步长 (Grid-Stride)
//     unsigned int thread_id = blockIdx.x * blockDim.x + threadIdx.x;
//     unsigned int stride = gridDim.x * blockDim.x;

//     // 2. 网格跨步循环，让固定数量的线程处理所有数据
//     for (unsigned int i = thread_id; i < totalDataBlocks; i += stride) {
//         // 'i' 是当前要处理的数据块的全局索引

//         // 3. 【优化点】使用二分搜索高效地找到 'i' 属于哪一个batch
//         int targetBatchIdx = find_batch_idx_binary_search(batchInfo, batchCount, i);

//         // 4. 在GPU上即时计算偏移量
//         const BatchInfo targetBatch = batchInfo[targetBatchIdx];
//         unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
//         unsigned int dataOffset = targetBatch.batchStartOffset + headSize + indexInBatch * 8;

//         // 5. 读取、解析并写入数据
//         uint64_t* value = (uint64_t*)(barData + dataOffset);
//         pParsedData[i] = parse64bit(*value);
//     }
// }


// --- 简化的GPU核函数接口（只负责核函数处理，不包含预处理） ---
extern "C" bool launch_gpu_kernel_only(
    cudaStream_t stream,
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData,
    BatchInfo** out_d_batchInfo
) {
    if (stream == nullptr || barData == nullptr || batchInfo == nullptr || batchCount <= 0 || totalDataBlocks == 0 || pParsedData == nullptr) {
        fprintf(stderr, "Error: Invalid parameters for launch_gpu_kernel_only\n");
        return false;
    }

    // 步骤 1: 拷贝BatchInfo到GPU（因为传入的是const BatchInfo*）
    BatchInfo* d_batchInfo;
    cudaError_t err = cudaMalloc(&d_batchInfo, batchCount * sizeof(BatchInfo));
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to allocate memory for BatchInfo on device: %s\n", cudaGetErrorString(err));
        return false;
    }

    err = cudaMemcpyAsync(d_batchInfo, batchInfo, batchCount * sizeof(BatchInfo), cudaMemcpyHostToDevice, stream);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to copy BatchInfo to device: %s\n", cudaGetErrorString(err));
        cudaFree(d_batchInfo);
        return false;
    }

    // 步骤 2: 启动GPU核函数
    const unsigned int threadsPerBlock = 256;
    const unsigned int blocksPerGrid = 256;

    dim3 gridDim(blocksPerGrid);
    dim3 blockDim(threadsPerBlock);

    processBarDataGridStrideKernel<<<gridDim, blockDim, 0, stream>>>(
        barData,
        d_batchInfo,
        batchCount,
        0,  // headSize现在在BatchInfo中，这里传0
        totalDataBlocks,
        pParsedData
    );

    // 步骤 3: 检查启动错误
    cudaError_t launchError = cudaGetLastError();
    if (launchError != cudaSuccess) {
        fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
        cudaFree(d_batchInfo);
        return false;
    }

    // 如果调用者提供了输出参数，返回GPU内存指针供后续释放
    if (out_d_batchInfo) {
        *out_d_batchInfo = d_batchInfo;
    }

    // 注意：这里不进行同步，让调用者控制同步时机
    // 注意：如果调用者没有提供out_d_batchInfo，则这里会产生内存泄漏！
    // 调用者需要在GPU完成后负责释放这个内存

    return true;
}

// --- 保持原有的完整接口（向后兼容） ---
bool launch_process_bar_data_kernel(CudaContext* context, char* barData, int batchCount, int headSize,
                                    int endSize, unsigned int* batchSizes, ParsedData* pParsedData, unsigned int &totalDataBlocks) {
    if (context == nullptr || batchCount == 0) {
        return true;
    }

    // 步骤 1: 在CPU上准备批处理元数据 (BatchInfo) 
    const int BYTES_PER_DATA_ITEM = 8;
    BatchInfo* h_batchInfo = new BatchInfo[batchCount];
    unsigned int cumulativeOffset = 0;
    totalDataBlocks = 0; 

    for (int i = 0; i < batchCount; i++) {
        h_batchInfo[i].cumulativeDataBlocks = totalDataBlocks;
        h_batchInfo[i].batchStartOffset = cumulativeOffset;
        
        totalDataBlocks += (batchSizes[i] + BYTES_PER_DATA_ITEM - 1) / BYTES_PER_DATA_ITEM;

        unsigned int batchTotalSize = headSize + batchSizes[i] + endSize;
        unsigned int alignedBatchTotalSize = (batchTotalSize + 7) & ~7;
        cumulativeOffset += alignedBatchTotalSize;
    }

    if (totalDataBlocks == 0) {
        delete[] h_batchInfo;
        return true;
    }

    // 步骤 2: 分配GPU内存并拷贝BatchInfo 
    BatchInfo* d_batchInfo;
    cudaError_t err = cudaMalloc(&d_batchInfo, batchCount * sizeof(BatchInfo));
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to allocate memory for BatchInfo on device: %s\n", cudaGetErrorString(err));
        delete[] h_batchInfo;
        return false;
    }

    err = cudaMemcpyAsync(d_batchInfo, h_batchInfo, batchCount * sizeof(BatchInfo), cudaMemcpyHostToDevice, context->stream);
    if (err != cudaSuccess) {
        fprintf(stderr, "Failed to copy BatchInfo to device: %s\n", cudaGetErrorString(err));
        cudaFree(d_batchInfo);
        delete[] h_batchInfo;
        return false;
    }

    // 步骤 3: 定义固定的Grid和Block尺寸，启动内核 
    const unsigned int threadsPerBlock = 256;
    const unsigned int blocksPerGrid = 256; 

    dim3 gridDim(blocksPerGrid);
    dim3 blockDim(threadsPerBlock);

    processBarDataGridStrideKernel<<<gridDim, blockDim, 0, context->stream>>>(
        barData,
        d_batchInfo,
        batchCount,
        headSize,
        totalDataBlocks,
        pParsedData
    );

    // 步骤 4 & 5: 检查、同步和清理 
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
    std::cout << "/////////////// Binary Search Kernel: cuda stream synchronize success ///////////// " << std::endl;
    return true;
}


// // eventBuild_kernel.cu

// #include "eventBuilder_kernel.h"
// #include <cudaruntime.h>
// #include <iostream>
// #include <algorithm> // for std::min
// #include "cudaRingPD.h"
// #include <cstdio>
// // --- CUDA上下文定义与实现 ---

// // CudaContext 结构体的完整定义只存在于此 .cu 文件中，
// // 对外部世界完全隐藏。
// struct CudaContext {
//     cudaStream_t stream;
//     cudaEvent_t event;
// };
// cudaStream_t get_cuda_stream(const CudaContext* context) {
//     if (!context) {
//         throw std::runtime_error("Invalid CUDA context");
//     }
//     return context->stream;
// }
// CudaContext* create_cuda_context() {
//     CudaContext* context = new(std::nothrow) CudaContext();
//     if (!context) {
//         std::cerr << "Failed to allocate memory for CudaContext" << std::endl;
//         return nullptr;
//     }

//     if (cudaStreamCreate(&context->stream) != cudaSuccess) {
//         std::cerr << "Failed to create CUDA stream" << std::endl;
//         delete context;
//         return nullptr;
//     }
//     if (cudaEventCreate(&context->event) != cudaSuccess) {
//         std::cerr << "Failed to create CUDA event" << std::endl;
//         cudaStreamDestroy(context->stream);
//         delete context;
//         return nullptr;
//     }
//     return context;
// }

// void destroy_cuda_context(CudaContext* context) {
//     if (context != nullptr) {
//         // 确保在销毁前所有操作都已完成
//         cudaStreamSynchronize(context->stream);
//         cudaStreamDestroy(context->stream);
//         cudaEventDestroy(context->event);
//         delete context;
//     }
// }


// // --- 设备代码 (Device Code) ---

// __host__ __device__  ParsedData parse64bit(uint64_t data) {
//     ParsedData pd;
//     pd.Top          = (data >> 63) & 0x1;
//     pd.EoC          = (data >> 55) & 0xFF;
//     pd.SPGroup      = (data >> 51) & 0xF;
//     pd.SPixel       = (data >> 49) & 0x3;
//     pd.Pixel        = (data >> 46) & 0x1F;
//     pd.ToA          = (data >> 30) & 0xFFFF;
//     pd.ufToA_start  = (data >> 26) & 0xF;
//     pd.ufToA_stop   = (data >> 22) & 0xF;
//     pd.fToA_rise    = (data >> 17) & 0x1F;
//     pd.fToA_fall    = (data >> 12) & 0x1F;
//     pd.ToT          = (data >> 1)  & 0x7FF;
//     pd.Pileup       = data & 0x1;

//     int Eoc = pd.EoC;
//     int Sp = pd.SPGroup;
//     int Pix = pd.Pixel;

//     if (pd.Top) {
//         Eoc = 223 - pd.EoC;
//         Sp  = 15  - pd.SPGroup;
//         Pix = 31  - pd.Pixel;
//     }

//     pd.Col = 2 * Eoc + (int)((Pix % 8) / 4);
//     pd.Row = Pix % 4 + (int)(Pix / 8) * 4 + Sp * 16 + pd.Top * 256;

//     return pd;
// }

// __global__ void processBarDataDirectKernel(char* barData, unsigned int* dataBlockOffsets, 
//                                            unsigned int numBlocks, unsigned int startBlock,
//                                            ParsedData* pParsedData) {
//     unsigned int localIdx = blockIdx.x * blockDim.x + threadIdx.x;
    
//     if (localIdx >= numBlocks) {
//         return;
//     }
    
//     unsigned int globalBlockIdx = startBlock + localIdx;
//     unsigned int dataOffset = dataBlockOffsets[globalBlockIdx];
//     //printf("DEBUG: Processing block %u at offset %u\n", globalBlockIdx, dataOffset);

//     uint64_t* value =(uint64_t*)(barData + dataOffset);
//     // if(*value >0){
//     //     printf("DEBUG: Value at offset %u is %x\n", dataOffset, *value);
//     // }
//     //printf("DEBUG: Value at offset %u is %llu\n", dataOffset, *value);
    
//     pParsedData[globalBlockIdx]=parse64bit(*value);;

// }


// // --- 主机端封装函数 (Host-side Wrapper Function) ---

// // bool launch_process_bar_data_kernel(CudaContext* context, char* barData, int batchCount, int headSize, 
// //                                     int endSize, unsigned int* batchSizes, ParsedData* pParsedData) {
// //     if (context == nullptr) {
// //         fprintf(stderr, "Invalid CUDA context provided to kernel launcher.\n");
// //         return false;
// //     }

// //     const int BYTES_PER_THREAD = 8;
// //     const unsigned int MAX_THREADS_PER_BLOCK = 1024;
// //     const unsigned int MAX_BLOCKS_PER_GRID = 65535;

// //     unsigned int totalDataBlocks = 0;
// //     for (int i = 0; i < batchCount; i++) {
// //         totalDataBlocks += (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
// //     }

// //     if (totalDataBlocks == 0) {
// //         return true;
// //     }

// //     unsigned int* d_dataBlockOffsets;
// //     if (cudaMallocManaged(&d_dataBlockOffsets, totalDataBlocks * sizeof(unsigned int), cudaMemAttachGlobal) != cudaSuccess) {
// //         fprintf(stderr, "Failed to allocate managed memory for offsets.\n");
// //         return false;
// //     }

// //     unsigned int currentBatchOffset = 0;
// //     unsigned int dataBlockIndex = 0;
// //     for (int i = 0; i < batchCount; i++) {
// //         unsigned int dataStartOffset = currentBatchOffset + headSize;
// //         unsigned int batchDataBlocks = (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
// //         for (unsigned int j = 0; j < batchDataBlocks; j++) {
// //             d_dataBlockOffsets[dataBlockIndex++] = dataStartOffset + j * BYTES_PER_THREAD;
// //         }
// //         currentBatchOffset += headSize + batchSizes[i] + endSize;
// //     }

// //     unsigned int maxElementsPerLaunch = MAX_THREADS_PER_BLOCK * MAX_BLOCKS_PER_GRID;
// //     unsigned int numLaunches = (totalDataBlocks + maxElementsPerLaunch - 1) / maxElementsPerLaunch;
// //     bool overallSuccess = true;

// //     for (unsigned int launchIdx = 0; launchIdx < numLaunches; launchIdx++) {
// //         unsigned int startBlock = launchIdx * maxElementsPerLaunch;
// //         unsigned int blocksToProcess = std::min(maxElementsPerLaunch, totalDataBlocks - startBlock);
        
// //         dim3 blockDim(256);
// //         dim3 gridDim(std::min((unsigned int)((blocksToProcess + blockDim.x - 1) / blockDim.x), MAX_BLOCKS_PER_GRID));
        
// //         processBarDataDirectKernel<<<gridDim, blockDim, 0, context->stream>>>(
// //             barData,
// //             d_dataBlockOffsets,
// //             blocksToProcess,
// //             startBlock,
// //             pParsedData
// //         );

// //         cudaError_t launchError = cudaGetLastError();
// //         if (launchError != cudaSuccess) {
// //             fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
// //             overallSuccess = false;
// //             break; 
// //         }
// //     }
    
// //     cudaError_t syncError = cudaStreamSynchronize(context->stream);
// //     if (syncError != cudaSuccess) {
// //         fprintf(stderr, "CUDA stream sync error after kernel launches: %s\n", cudaGetErrorString(syncError));
// //         overallSuccess = false;
// //     }
    
// //     cudaFree(d_dataBlockOffsets);
// //     return overallSuccess;
// // }
// bool launch_process_bar_data_kernel(CudaContext* context, char* barData, int batchCount, int headSize,
//                                     int endSize, unsigned int* batchSizes, ParsedData* pParsedData, unsigned int &totalDataBlocks) {
//     if (context == nullptr) {
//         fprintf(stderr, "Invalid CUDA context provided to kernel launcher.\n");
//         return false;
//     }
//      //printf("DEBUG: Launching kernel for a chunk with batchCount = %d\n", batchCount);

//     // --- 步骤 1: 计算总数据量 ---
//     const int BYTES_PER_THREAD = 8;
//     // totalDataBlocks 通过引用传入，这里只做累加
//     for (int i = 0; i < batchCount; i++) {
//         totalDataBlocks += (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
//     }

//     if (totalDataBlocks == 0) {
//         return true;
//     }

//     // --- 步骤 2: 计算正确的偏移量，并对齐 ---
//     unsigned int* d_dataBlockOffsets;
//     if (cudaMallocManaged(&d_dataBlockOffsets, totalDataBlocks * sizeof(unsigned int), cudaMemAttachGlobal) != cudaSuccess) {
//         fprintf(stderr, "Failed to allocate managed memory for offsets.\n");
//         return false;
//     }

//     unsigned int currentBatchOffset = 0;
//     unsigned int dataBlockIndex = 0;
    
//     for (int i = 0; i < batchCount; i++) {

//         unsigned int dataStartOffset = currentBatchOffset + headSize;
//     // if (dataStartOffset % 8 != 0) {
//     //     printf("\n\n!!! MISALIGNMENT DETECTED !!!\n");
//     //     printf("    - At batch index i = %d\n", i);
//     //     printf("    - Previous total offset (currentBatchOffset) = %u\n", currentBatchOffset);
//     //     printf("    - headSize = %d\n", headSize);
//     //     printf("    - dataStartOffset = %u (THIS IS NOT A MULTIPLE OF 8)\n", dataStartOffset);
        
//     //     // 
//     //     if (i > 0) {
//     //         unsigned int prev_batch_data_size = batchSizes[i-1];
//     //         unsigned int prev_total_size = headSize + prev_batch_data_size + endSize;
//     //         printf("    - Caused by previous batch (i-1=%d) total size = %u\n", i-1, prev_total_size);
//     //         printf("        (head:%d, data:%u, end:%d)\n", headSize, prev_batch_data_size, endSize);
//     //     }
        
//     //     // 找到错误可以直接返回，避免继续执行和打印
//     //     cudaFree(d_dataBlockOffsets);
//     //     return false; 
//     // }
//         unsigned int batchDataBlocks = (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
//         for (unsigned int j = 0; j < batchDataBlocks; j++) {
//             d_dataBlockOffsets[dataBlockIndex++] = dataStartOffset + j * BYTES_PER_THREAD;
//         }
        
//         //  使用对齐后的大小 
//         unsigned int batchTotalSize = headSize + batchSizes[i] + endSize;
//         unsigned int alignedBatchTotalSize = (batchTotalSize + 7) & ~7;
//         currentBatchOffset += alignedBatchTotalSize;
//     }

//     // --- 步骤 3: 一次性计算Grid和Block ---
//     const unsigned int threadsPerBlock = 256; // 
    
//     // 根据总数据量计算需要的总块数
//     // (totalDataBlocks + threadsPerBlock - 1) / threadsPerBlock 是标准的向上取整公式
//     unsigned int numBlocks = (totalDataBlocks + threadsPerBlock - 1) / threadsPerBlock;

//     dim3 gridDim(numBlocks);
//     dim3 blockDim(threadsPerBlock);

//     // --- 步骤 4: 只进行一次内核启动 ---
//     processBarDataDirectKernel<<<gridDim, blockDim, 0, context->stream>>>(
//         barData,
//         d_dataBlockOffsets,
//         totalDataBlocks, // 内核需要知道总数，以防越界
//         0,               // startBlock 永远是 0
//         pParsedData
//     );

//     // --- 步骤 5: 检查和同步 ---
//     cudaError_t launchError = cudaGetLastError();
//     if (launchError != cudaSuccess) {
//         fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
//         cudaFree(d_dataBlockOffsets);
//         return false;
//     }

//     cudaError_t syncError = cudaStreamSynchronize(context->stream);
//     if (syncError != cudaSuccess) {
//         fprintf(stderr, "CUDA stream sync error after kernel launches: %s\n", cudaGetErrorString(syncError));
//         cudaFree(d_dataBlockOffsets);
//         return false;
//     }
    
//     cudaFree(d_dataBlockOffsets);
//     std::cout<<"///////////////cuda stream synchronize success///////////// "<<std::endl;
//     return true;
// }
// // bool launch_process_bar_data_kernel(CudaContext* context, char* barData, int batchCount, int headSize,
// //                                     int endSize, unsigned int* batchSizes, ParsedData* pParsedData,unsigned int &totalDataBlocks) {
// //     if (context == nullptr) {
// //         fprintf(stderr, "Invalid CUDA context provided to kernel launcher.\n");
// //         return false;
// //     }

// //     const int BYTES_PER_THREAD = 8;
// //     const unsigned int MAX_THREADS_PER_BLOCK = 256;
// //     const unsigned int MAX_BLOCKS_PER_GRID = 32;

// //     // unsigned int totalDataBlocks = 0;
// //     for (int i = 0; i < batchCount; i++) {
// //         totalDataBlocks += (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
// //     }

// //     if (totalDataBlocks == 0) {
// //         return true;
// //     }

// //     unsigned int* d_dataBlockOffsets;
// //     if (cudaMallocManaged(&d_dataBlockOffsets, totalDataBlocks * sizeof(unsigned int), cudaMemAttachGlobal) != cudaSuccess) {
// //         fprintf(stderr, "Failed to allocate managed memory for offsets.\n");
// //         return false;
// //     }

// //     unsigned int currentBatchOffset = 0;
// //     unsigned int dataBlockIndex = 0;
// //     for (int i = 0; i < batchCount; i++) {
// //         unsigned int dataStartOffset = currentBatchOffset + headSize;
// //         unsigned int batchDataBlocks = (batchSizes[i] + BYTES_PER_THREAD - 1) / BYTES_PER_THREAD;
// //         for (unsigned int j = 0; j < batchDataBlocks; j++) {
// //             d_dataBlockOffsets[dataBlockIndex++] = dataStartOffset + j * BYTES_PER_THREAD;
// //         }
// //         currentBatchOffset += headSize + batchSizes[i] + endSize;
// //     }

// //     unsigned int maxElementsPerLaunch = MAX_THREADS_PER_BLOCK * MAX_BLOCKS_PER_GRID;
// //     unsigned int numLaunches = (totalDataBlocks + maxElementsPerLaunch - 1) / maxElementsPerLaunch;
// //     bool overallSuccess = true;

// //     for (unsigned int launchIdx = 0; launchIdx < numLaunches; launchIdx++) {
// //         unsigned int startBlock = launchIdx * maxElementsPerLaunch;
        

// //         // unsigned int blocksToProcess = std::min(maxElementsPerLaunch, totalDataBlocks - startBlock);
// //         unsigned int remainingBlocks = totalDataBlocks - startBlock;
// //         unsigned int blocksToProcess = (maxElementsPerLaunch < remainingBlocks) ? maxElementsPerLaunch : remainingBlocks;
        
// //         dim3 blockDim(256);
        


// //         // dim3 gridDim(std::min((unsigned int)((blocksToProcess + blockDim.x - 1) / blockDim.x), MAX_BLOCKS_PER_GRID));
// //         unsigned int calculatedGridDimX = (blocksToProcess + blockDim.x - 1) / blockDim.x;
// //         unsigned int gridDimX = (calculatedGridDimX < MAX_BLOCKS_PER_GRID) ? calculatedGridDimX : MAX_BLOCKS_PER_GRID;
// //         dim3 gridDim(gridDimX);
        
// //         processBarDataDirectKernel<<<gridDim, blockDim, 0, context->stream>>>(
// //             barData,
// //             d_dataBlockOffsets,
// //             blocksToProcess,
// //             startBlock,
// //             pParsedData
// //         );

// //         cudaError_t launchError = cudaGetLastError();
// //         if (launchError != cudaSuccess) {
// //             fprintf(stderr, "CUDA kernel launch error: %s\n", cudaGetErrorString(launchError));
// //             overallSuccess = false;
// //             break; 
// //         }
// //     }
    
// //     cudaError_t syncError = cudaStreamSynchronize(context->stream);
// //     if (syncError != cudaSuccess) {
// //         fprintf(stderr, "CUDA stream sync error after kernel launches: %s\n", cudaGetErrorString(syncError));
// //         overallSuccess = false;
// //     }
    
// //     cudaFree(d_dataBlockOffsets);
// //     return overallSuccess;
// // }