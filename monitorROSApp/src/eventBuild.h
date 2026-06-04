// eventBuild.h

#pragma once

#include "eventBuilderBase.h" // 
#include "cudaRing.hpp"       //
#include "cudaRing1D.h" 
#include "cudaRingPD.h"      // 
#include <cstdint>
#include <thread>
#include <atomic>
class GuiManager; // forward declaration, GUI stripped


// 前向声明一个不透明的结构体。
// 这是实现 Pimpl (Pointer to Implementation) 模式的关键，
// 它允许我们在不知道其完整定义的情况下使用指向它的指针。
struct CudaContext;

// BatchInfo结构体（原本在eventBuilder_kernel.cu中）
struct BatchInfo {
    unsigned int cumulativeDataBlocks;
    unsigned int batchStartOffset;
};

class eventBuild : public eventBuilderBase {
public:

    eventBuild(cudaRing1D* pR2,cudaRing<ParsedData>* pR1,GuiManager* pGui1);


    ~eventBuild();


    int init() override;

    int  start() override ;

    int stop() override;
    
    // 新增：GPU预处理接口（将BatchInfo计算等从CUDA文件移到这里）
    /**
     * @brief 执行GPU预处理（BatchInfo计算、数据准备等）
     * @param pBar 输入数据块
     * @param sourceRing 源环形缓冲区
     * @param outBatchInfo 输出的BatchInfo数组
     * @param outBatchCount 输出的batch数量
     * @param outTotalDataBlocks 输出的总数据块数
     * @return 0成功，非0失败
     */
    int prepareGpuPreprocessing(void** pBar, cudaRing1D* sourceRing, 
                               BatchInfo*& outBatchInfo, int& outBatchCount, 
                               unsigned int& outTotalDataBlocks);
    
    /**
     * @brief 启动GPU核函数处理（预处理完成后调用）
     * @param pBar 输入数据块
     * @param pWriteBar 输出数据块的 bar 指针（用于绑定）
     * @param batchInfo 预处理好的BatchInfo
     * @param batchCount batch数量
     * @param totalDataBlocks 总数据块数
     * @param outputBuffer 输出缓冲区
     * @param event CUDA事件，用于同步
     * @param out_d_batchInfo 输出参数，返回GPU内存中的BatchInfo指针
     * @return 0成功，非0失败
     */
    int launchGpuKernel(void** pBar, void** pWriteBar, const BatchInfo* batchInfo, int batchCount,
                         unsigned int totalDataBlocks, ParsedData* outputBuffer,
                         cudaEvent_t event, BatchInfo** out_d_batchInfo = nullptr,
                         int headSize = 40);

    /**
     * @brief 解绑 GPU 处理完成后的 bar（AGX Orin 统一内存必须）
     * @param pBar 输入数据块
     * @param pWriteBar 输出数据块的 bar 指针
     * @return 0成功，非0失败
     */
    int unbindBarsAfterGpu(void** pBar, void** pWriteBar);
private:
    // 指向实现细节的不透明指针。
    // 所有CUDA相关的资源 (stream, event等) 都被封装在这个指针指向的对象中。
    void run() override;
    CudaContext* m_cudaContext; 
    cudaRing1D* pR2;
    cudaRing<ParsedData>* pR1;
    // 标志位，表示CUDA资源是否成功初始化。
    bool m_cudaInitialized;
    GuiManager* pGui; // 绘图对象，用于可视化数据
    std::thread m_processingThread;
    std::atomic<bool> m_stopRequested;
};
