// eventBuilder_kernel_warp_opt.h
// TPX4 event parser CUDA launcher declarations.

#pragma once

// 前向声明（与原版本相同）
struct CudaContext;
struct ParsedData;
struct BatchInfo;

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// CUDA上下文管理函数（与原版本相同）
// ============================================================================

/**
 * @brief 创建并初始化CUDA资源上下文
 * @return 成功时返回上下文指针，失败时返回nullptr
 */
CudaContext* create_cuda_context();

/**
 * @brief 获取CUDA流
 * @param context CUDA上下文指针
 * @return CUDA流句柄
 */
cudaStream_t get_cuda_stream(const CudaContext* context);

/**
 * @brief 销毁CUDA资源上下文并释放所有相关资源
 * @param context 由create_cuda_context()创建的上下文指针
 */
void destroy_cuda_context(CudaContext* context);

// ============================================================================
// Kernel启动接口
// ============================================================================

/**
 * @brief 简化的GPU核函数启动接口
 *
 * 仅负责启动kernel，不包含BatchInfo预处理
 *
 * 特性：
 * - 保持Grid-Stride调度
 * - 直接读取包头
 * - 连续TPX4 event word由硬件合并访存
 *
 * @param stream CUDA流句柄
 * @param barData BAR数据指针（GPU统一内存或设备内存）
 * @param batchInfo 批次信息数组（主机端）
 * @param batchCount 批次数量
 * @param totalDataBlocks 总数据块数量
 * @param pParsedData 输出缓冲区指针
 * @param out_d_batchInfo [可选] 输出GPU端BatchInfo指针（用于释放）
 * @return bool 成功返回true，失败返回false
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
 * @brief 完整的Kernel启动接口
 *
 * 包含完整的BatchInfo预处理和GPU内存管理
 *
 * @param context CUDA上下文指针
 * @param barData BAR数据指针
 * @param batchCount 批次数量
 * @param headSize 包头大小（字节）
 * @param endSize 包尾大小（字节）
 * @param batchSizes 每个批次的数据大小数组
 * @param pParsedData 输出缓冲区指针
 * @param totalDataBlocks [输出] 总数据块数量
 * @return bool 成功返回true，失败返回false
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

// ============================================================================
// 使用说明
// ============================================================================
//
// 1. 编译方法：
//    make eventBuilder_kernel_warp_opt
//
// 2. 替换原版本：
//    在 eventBuild.cpp 中：
//    // #include "eventBuilder_kernel.h"
//    #include "eventBuilder_kernel_warp_opt.h"
//
//    launch_process_bar_data_tpx4_event_kernel(...)
//
// 3. 性能对比测试：
//    使用cudaEvent测量两个版本的执行时间
//    使用nvprof/ncu对比内存访问效率
//
// 4. 功能验证：
//    对比两个版本的输出ParsedData是否完全一致
//
// 5. 回滚方案：
//    如果性能不理想，直接切换回原版本即可
//
// ============================================================================
