// eventBuilder_kernel.h
// TPX4 event parser CUDA launcher declarations.

#pragma once

struct CudaContext;
struct ParsedData;
struct BatchInfo;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建并初始化CUDA资源上下文。
 * @return 成功时返回指向上下文的不透明指针，失败时返回 nullptr。
 */
CudaContext* create_cuda_context();
cudaStream_t get_cuda_stream(const CudaContext* context);

/**
 * @brief 销毁CUDA资源上下文并释放所有相关资源。
 * @param context 由 create_cuda_context() 创建的上下文指针。
 */
void destroy_cuda_context(CudaContext* context);

/**
 * @brief 简化的GPU核函数启动接口。
 *
 * 仅负责启动kernel，不包含BatchInfo预处理。
 */
bool launch_tpx4_event_kernel_only(
    cudaStream_t stream,
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData,
    BatchInfo** out_d_batchInfo = nullptr,
    int headSize = 0
);

/**
 * @brief 完整的Kernel启动接口，包含BatchInfo预处理和GPU内存管理。
 */
bool launch_process_bar_data_tpx4_event_kernel(
    CudaContext* context,
    char* barData,
    int batchCount,
    int headSize,
    int endSize,
    unsigned int* batchSizes,
    ParsedData* pParsedData,
    unsigned int& totalDataBlocks
);

#ifdef __cplusplus
}
#endif
