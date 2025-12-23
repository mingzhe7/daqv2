/**
 * Filename: DataDispatcher.h
 * Desc:  高性能数据处理流水线调度器。
 * 采用“单一分发、并行处理”模式，确保数据处理的顺序性和安全性。
 */
#ifndef DATA_DISPATCHER_H
#define DATA_DISPATCHER_H

#include "ThreadSafeQueue.h"
#include "HeatmapController.h" 
#include <cuda_runtime.h>
#include "cudaRingPD.h"
#include "cudaRing1D.h"
#include "eventBuild.h"
#include "rawProducer.h"
#include <map>
#include <mutex>
#include <atomic>
#include <thread>
#include <set>
#include <chrono>
#include <mutex>

// 前向声明 BatchInfo，以避免在头文件中包含 CUDA 内核细节
struct BatchInfo;

// 提交给第一阶段回收线程的作业
struct GpuJob {
    unsigned int id;
    void** pBar_source;      // 输入缓冲区 (来自 sourceRing)
    void** pBar_target;      // 输出缓冲区 (来自 targetRing)
    cudaEvent_t build_event; // 追踪 eventBuild 完成的事件
    BatchInfo* batchInfo;    // CPU 端的元数据，需要释放
    BatchInfo* d_batchInfo;  // GPU 端的元数据，需要释放
    unsigned int totalDataBlocks;
};

// 提交给第二阶段回收线程的作业
struct FinalCleanupJob {
    unsigned int id;
    void** pBar_source;
    void** pBar_target;
    cudaEvent_t heatmap_event; // 追踪 heatmap 完成的事件
};

class DataDispatcher {
public:
    DataDispatcher(cudaRing1D* sourceRing, cudaRingPD* targetRing, 
                   eventBuild* builder, rawProducer* rawKafkaProducer, 
                   HeatmapController* heatmapController);  
    ~DataDispatcher();
    
    int start();
    int stop();

private:
    // 流水线的三个核心线程
    void dispatchLoop();    // 主分发线程：获取数据、分派CPU/GPU任务
    void gpuReaperLoop();   // 第一阶段GPU回收线程：等待事件构建，启动热力图
    void finalCleanupLoop();// 第二阶段GPU回收线程：等待热力图，发布，最终释放资源

    // --- 依赖的组件 ---
    cudaRing1D* m_sourceRing;
    cudaRingPD* m_targetRing;
    eventBuild* m_builder;
    rawProducer* m_rawProducer;
    HeatmapController* m_heatmapController;

    // --- 线程管理 ---
    std::thread m_dispatchThread;
    std::thread m_gpuReaperThread;
    std::thread m_finalCleanupThread;
    std::atomic<bool> m_stopRequested;

    // --- CUDA 资源 ---
    cudaStream_t m_heatmapStream; // 热力图处理专用 CUDA 流
    cudaStream_t m_cleanupStream; // 解绑/回收专用 CUDA 流（避免被后续job插队）
    std::mutex m_heatmapStreamMutex; // 串行化：提交heatmap任务 vs CPU发布

    // --- 状态与同步机制 ---
    std::chrono::steady_clock::time_point m_last_heatmap_publish_time;
    const std::chrono::milliseconds m_heatmap_publish_interval;

    ThreadSafeQueue<GpuJob> m_gpuReaperQueue;
    ThreadSafeQueue<FinalCleanupJob> m_finalCleanupQueue;

    // 用于有序地调度和释放源环形缓冲区
    std::atomic<unsigned int> m_dispatchedId; // 下一个要派发的任务ID
    std::atomic<unsigned int> m_commitId;     // 最后一个已完全处理并释放的任务ID
    std::set<unsigned int> m_completedGpuJobs;
    std::mutex m_commitMutex;
};

#endif
