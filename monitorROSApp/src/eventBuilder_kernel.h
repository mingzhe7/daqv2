// eventBuild_kernel.h

#pragma once

// 只需要前向声明，因为此接口只处理指针，
// 无需知道结构体的具体内容。
struct CudaContext;
struct ParsedData;
struct BatchInfo;

// 使用 extern "C" 来防止 C++ 的名字修饰 (name mangling)，
// 确保 C++ 编译器和 NVCC 能够正确链接这些函数。
#ifdef __cplusplus
extern "C" {
#endif

/** * @brief 创建并初始化CUDA资源上下文。
 * @return 成功时返回指向上下文的不透明指针，失败时返回 nullptr。
 */
CudaContext* create_cuda_context();
cudaStream_t get_cuda_stream(const CudaContext* context);

/** * @brief 销毁CUDA资源上下文并释放所有相关资源。
 * @param context 由 create_cuda_context() 创建的上下文指针。
 */
void destroy_cuda_context(CudaContext* context);


// 简化的GPU核函数接口（只负责核函数处理，不包含预处理）
bool launch_gpu_kernel_only(
    cudaStream_t stream,
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData,
    BatchInfo** out_d_batchInfo = nullptr
);

// 保持原有的完整接口（向后兼容）
bool launch_process_bar_data_kernel(
    CudaContext* context,
    char* barData,
    int batchCount,
    int headSize,
    int endSize,
    unsigned int* batchSizes,
    ParsedData* pParsedData,
    unsigned int &totalDataBlocks
);

#ifdef __cplusplus
}
#endif