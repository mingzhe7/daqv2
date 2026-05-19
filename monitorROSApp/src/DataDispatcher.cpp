/**
 * Filename: DataDispatcher.cpp
 * Desc:  DataDispatcher 的实现。
 */
#include "DataDispatcher.h"
#include <iostream>
#include <chrono>
#include <future> // 用于 std::async
#include <utility>
#include <tuple>   // 用于 std::make_tuple
#include <exception>
#include <mutex>
#include <cuda_runtime.h>

DataDispatcher::DataDispatcher(cudaRing1D* sourceRing, cudaRingPD* targetRing, 
                               eventBuild* builder, rawProducer* rawKafkaProducer, 
                               HeatmapController* heatmapController) :
    m_sourceRing(sourceRing),
    m_targetRing(targetRing),
    m_builder(builder),
    m_rawProducer(rawKafkaProducer),
    m_heatmapController(heatmapController), 
    m_stopRequested(false),
    m_dispatchedId(0),
    m_commitId(0),
    m_heatmap_publish_interval(100)
{
    if (!m_sourceRing || !m_targetRing || !m_builder || !m_rawProducer || !m_heatmapController) {
        throw std::runtime_error("DataDispatcher received null dependencies.");
    }
    
    cudaError_t err = cudaStreamCreateWithFlags(&m_heatmapStream, cudaStreamNonBlocking);
    if (err != cudaSuccess) {
        throw std::runtime_error("Failed to create CUDA stream for heatmap.");
    }
    err = cudaStreamCreateWithFlags(&m_cleanupStream, cudaStreamNonBlocking);
    if (err != cudaSuccess) {
        cudaStreamDestroy(m_heatmapStream);
        throw std::runtime_error("Failed to create CUDA stream for cleanup.");
    }
    m_last_heatmap_publish_time = std::chrono::steady_clock::now();
}

DataDispatcher::~DataDispatcher() {
    if (m_dispatchThread.joinable()) {
        stop();
    }
    cudaStreamDestroy(m_cleanupStream);
    cudaStreamDestroy(m_heatmapStream);
}

int DataDispatcher::start() {
    m_stopRequested = false;

    // 丢弃上一轮 stop 时仍在飞行的 Job ID 状态，从干净的 0 重新派发。
    // 不复位会出现两类问题：
    //   1. dispatchLoop 起手算 bias = dispatchedId - commitId，若旧值有差，立即
    //      去 sourceRing 取"过期 bar"造成爆量；
    //   2. finalCleanupLoop 的 while(m_completedGpuJobs.count(m_commitId)) 推进
    //      逻辑遇到旧空洞会永远卡住，导致 commit 不前进。
    m_dispatchedId.store(0);
    m_commitId.store(0);
    {
        std::lock_guard<std::mutex> lock(m_commitMutex);
        m_completedGpuJobs.clear();
    }
    m_last_heatmap_publish_time = std::chrono::steady_clock::now();

    // 重置队列状态，清除上一轮 stop() 设置的 stopped_ 标记
    m_gpuReaperQueue.reset();
    m_finalCleanupQueue.reset();
    m_dispatchThread = std::thread(&DataDispatcher::dispatchLoop, this);
    m_gpuReaperThread = std::thread(&DataDispatcher::gpuReaperLoop, this);
    m_finalCleanupThread = std::thread(&DataDispatcher::finalCleanupLoop, this);
    std::cout << "DataDispatcher started with a 3-thread pipeline." << std::endl;
    return 0;
}

int DataDispatcher::stop() {
    m_stopRequested.store(true);
    m_gpuReaperQueue.stop();
    m_finalCleanupQueue.stop();
    
    if (m_dispatchThread.joinable()) m_dispatchThread.join();
    if (m_gpuReaperThread.joinable()) m_gpuReaperThread.join();
    if (m_finalCleanupThread.joinable()) m_finalCleanupThread.join();

    std::cout << "DataDispatcher stopped." << std::endl;
    return 0;
}

void DataDispatcher::dispatchLoop() {
    std::cout << "[DataDispatcher] dispatchLoop STARTED, entering main loop..." << std::endl;
    std::cout.flush();

    static uint64_t loop_count = 0;
    static uint64_t null_count = 0;

    while (!m_stopRequested.load()) {
        // 1. 计算需要"预查"的偏移量(bias)
        unsigned int bias = m_dispatchedId.load(std::memory_order_relaxed) - m_commitId.load(std::memory_order_relaxed);

        // 临时调试：每100次循环输出一次 usedSize
        if (++loop_count % 100 == 0) {
            unsigned int usedSize = m_sourceRing->getUsedSize();
            std::cout << "[DataDispatcher] loop=" << loop_count
                      << ", usedSize=" << usedSize
                      << ", bias=" << bias << std::endl;
        }

        // 2. 使用 bias 安全地获取下一个新数据块，不移动读指针
        void** pBar = m_sourceRing->getReadBar(bias);

        // 临时调试：打印前50次循环的状态
        if (loop_count <= 50) {
            if (pBar == nullptr) {
                null_count++;
                if (null_count % 10 == 0) {
                    std::cout << "[DataDispatcher] getReadBar returned nullptr, count="
                              << null_count << ", bias=" << bias << std::endl;
                }
            } else {
                std::cout << "[DataDispatcher] Got data bar! jobId=" << m_dispatchedId.load()
                          << ", bias=" << bias << std::endl;
            }
        }

        if (pBar == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        // 【诊断日志】获取到数据块
        std::cout << "[DataDispatcher] ========== Job #" << m_dispatchedId.load()
                  << " 开始处理 ==========" << std::endl;
        std::cout << "[DataDispatcher] pBar地址: " << std::hex << pBar << std::dec << std::endl;

        // 3. 成功获取新数据块，分配任务ID
        unsigned int currentJobId = m_dispatchedId.fetch_add(1);

        // 4. 并行启动两个 CPU 任务
        auto kafkaFuture = std::async(std::launch::async, &rawProducer::processDataBlock, m_rawProducer, pBar);
        auto gpuPrepFuture = std::async(std::launch::async, [this, pBar] {
            BatchInfo* batchInfo = nullptr;
            int batchCount = 0;
            unsigned int totalDataBlocks = 0;
            int result = m_builder->prepareGpuPreprocessing(pBar, m_sourceRing, batchInfo, batchCount, totalDataBlocks);
            return std::make_tuple(result, batchInfo, batchCount, totalDataBlocks);
        });

        // 5. 等待两个 CPU 任务完成
        int kafkaResult = kafkaFuture.get();
        auto [prepResult, batchInfo, batchCount, totalDataBlocks] = gpuPrepFuture.get();

        std::cout << "[DataDispatcher] Job #" << currentJobId
                  << " CPU预处理完成, batchCount=" << batchCount
                  << ", totalDataBlocks=" << totalDataBlocks << std::endl;

        if (kafkaResult != 0) {
            std::cerr << "[DataDispatcher] Job #" << currentJobId << " Kafka失败" << std::endl;
        }
        if (prepResult != 0 || batchInfo == nullptr) {
            std::cerr << "[DataDispatcher] Job #" << currentJobId << " GPU预处理失败" << std::endl;
            m_dispatchedId.fetch_sub(1); // 失败，回退ID
            // 注意：因为读指针未移动，所以无需释放Bar
            continue;
        }

        // 6. 准备并启动主 GPU 任务
        cudaEvent_t buildEvent;
        cudaError_t eventErr = cudaEventCreateWithFlags(&buildEvent, cudaEventDisableTiming);
        if (eventErr != cudaSuccess) {
            std::cerr << "[DataDispatcher] Job #" << currentJobId
                      << " cudaEventCreate failed: " << cudaGetErrorString(eventErr) << std::endl;
            delete[] batchInfo;
            m_dispatchedId.fetch_sub(1); // 失败，回退ID
            continue;
        }

        // 使用 bias 参数获取写 bar，跳过正在使用的 bar
        // bias = 当前正在飞行的任务数量（已分配但未完成）
        unsigned int write_bias = currentJobId - m_commitId.load();
        void** pWriteBar = m_targetRing->getWriteBar(write_bias);

        if (!pWriteBar) {
            std::cerr << "[DataDispatcher] Job #" << currentJobId
                      << " 无法获取写入bar (bias=" << write_bias << ")" << std::endl;
            delete[] batchInfo;
            cudaEventDestroy(buildEvent);
            m_dispatchedId.fetch_sub(1); // 失败，回退ID
            continue;
        }

        std::cout << "[DataDispatcher] Job #" << currentJobId
                  << " got pWriteBar, bias=" << write_bias << std::endl;

        ParsedData* outputBuffer = static_cast<ParsedData*>(*pWriteBar);
        BatchInfo* d_batchInfo = nullptr;

        std::cout << "[DataDispatcher] Job #" << currentJobId
                  << " 准备启动GPU kernel..." << std::endl;

        if (m_builder->launchGpuKernel(pBar, pWriteBar, batchInfo, batchCount, totalDataBlocks, outputBuffer, buildEvent, &d_batchInfo) == 0) {
            std::cout << "[DataDispatcher] ✓ Job #" << currentJobId
                      << " GPU kernel启动成功，提交到回收队列" << std::endl;
            // 成功启动，将作业移交给 GPU 回收线程
            m_gpuReaperQueue.push({currentJobId, pBar, pWriteBar, buildEvent, batchInfo, d_batchInfo, totalDataBlocks});
        } else {
            std::cerr << "[DataDispatcher] ✗ Job #" << currentJobId
                      << " GPU kernel启动失败" << std::endl;
            delete[] batchInfo;
            cudaEventDestroy(buildEvent);

            m_dispatchedId.fetch_sub(1); // 失败，回退ID
        }
    }
}

void DataDispatcher::gpuReaperLoop() {
    std::cout << "[DataDispatcher] gpuReaperLoop STARTED, entering main loop..." << std::endl;
    std::cout.flush();

    while (!m_stopRequested.load() || !m_gpuReaperQueue.empty()) {
        GpuJob job;
        if (!m_gpuReaperQueue.pop(job)) {
            if (m_stopRequested.load()) break;
            // 添加短暂休眠,避免紧密循环消耗CPU
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        std::cout << "[gpuReaperLoop] 开始处理 Job #" << job.id << std::endl;

        // 1. 等待 eventBuild GPU 任务完成
        std::cout << "[gpuReaperLoop] Job #" << job.id << " 等待GPU完成..." << std::endl;
        cudaEventSynchronize(job.build_event);
        cudaEventDestroy(job.build_event);
        std::cout << "[gpuReaperLoop] ✓ Job #" << job.id << " GPU处理完成" << std::endl;

        // 2. 准备启动热力图任务
        const ParsedData* data_ptr = static_cast<const ParsedData*>(*job.pBar_target);

        cudaEvent_t heatmapEvent = nullptr;
        {
            // 串行化：防止CPU发布时，另一个线程继续往同一个heatmap stream里塞GPU任务
            // （否则发布线程即使同步了event，也可能与后续job并发更新直方图）
            std::lock_guard<std::mutex> lock(m_heatmapStreamMutex);

            // 3. 将目标内存附加到热力图流
            std::cout << "[gpuReaperLoop] Job #" << job.id << " 绑定到热力图流..." << std::endl;
            if (m_targetRing->attachBarToStream(job.pBar_target, m_heatmapStream, cudaMemAttachSingle) != 0) {
                std::cerr << "[gpuReaperLoop] Job #" << job.id << " attachBarToStream failed, skip heatmap." << std::endl;
            }

            cudaError_t heatmapEventErr = cudaEventCreateWithFlags(&heatmapEvent, cudaEventDisableTiming);
            if (heatmapEventErr != cudaSuccess) {
                std::cerr << "[gpuReaperLoop] Job #" << job.id
                          << " cudaEventCreate failed: " << cudaGetErrorString(heatmapEventErr) << std::endl;
                // 兜底：保证finalCleanup不会卡死
                // 注意：这里不销毁heatmapEvent（未成功创建）
                if (job.batchInfo) delete[] job.batchInfo;
                if (job.d_batchInfo) cudaFree(job.d_batchInfo);
                m_finalCleanupQueue.push({job.id, job.pBar_source, job.pBar_target, nullptr});
                continue;
            }

            if (m_heatmapController && job.totalDataBlocks > 0
                && m_targetRing->getBarBoundStream(job.pBar_target) == m_heatmapStream) {
                std::cout << "[gpuReaperLoop] Job #" << job.id << " 提交热力图任务" << std::endl;
                m_heatmapController->submitHeatmapTask(data_ptr, job.totalDataBlocks, m_heatmapStream, heatmapEvent);
            } else {
                cudaEventRecord(heatmapEvent, m_heatmapStream);
            }
        }

        // 4. 将作业移交给最终清理线程
        m_finalCleanupQueue.push({job.id, job.pBar_source, job.pBar_target, heatmapEvent});
        std::cout << "[gpuReaperLoop] Job #" << job.id << " 提交到最终清理队列" << std::endl;

        // 5. 清理此阶段的 CPU 和 GPU 资源
        if (job.batchInfo) delete[] job.batchInfo;
        if (job.d_batchInfo) cudaFree(job.d_batchInfo);

        // 不在此调用 afterWrite()，因为热力图任务还未完成
        // afterWrite() 应该在 finalCleanupLoop 中调用，确保所有GPU任务完成后才释放写指针
        // m_targetRing->afterWrite();  // ← 移除，避免过早释放写指针导致bar复用冲突
        std::cout << "[gpuReaperLoop] ✓ Job #" << job.id << " 完成，移交到最终清理" << std::endl;
    }
}

void DataDispatcher::finalCleanupLoop() {
    std::cout << "[finalCleanupLoop] ========== 线程启动 ==========" << std::endl;
    std::cout.flush();

    try {
        std::cout << "[finalCleanupLoop] 准备进入主循环..." << std::endl;
        std::cout.flush();

        while (!m_stopRequested.load() || !m_finalCleanupQueue.empty()) {
            FinalCleanupJob job;
            if (!m_finalCleanupQueue.pop(job)) {
                if (m_stopRequested.load()) break;
                // 添加短暂休眠,避免紧密循环消耗CPU
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }

            std::cout << "[finalCleanupLoop] 开始处理 Job #" << job.id << std::endl;

            // 1. 等待热力图 GPU 任务完成
            std::cout << "[finalCleanupLoop] Job #" << job.id << " 等待热力图完成..." << std::endl;
            if (job.heatmap_event) {
                cudaEventSynchronize(job.heatmap_event);
                cudaEventDestroy(job.heatmap_event);
            }
            std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 热力图完成" << std::endl;

            // 2. 将bar解绑回主机（用独立stream，避免被heatmap stream里后续job插队）
            // 必须在释放ring指针（afterWrite/afterRead/afterRead(source)）之前完成解绑，否则bar复用后CPU/GPU会并发访问同一块UM。
            std::cout << "[finalCleanupLoop] Job #" << job.id << " 解绑bar到Host..." << std::endl;
            bool attach_ok = true;
            if (m_targetRing->attachBarToHost(job.pBar_target, m_cleanupStream) != 0) attach_ok = false;
            if (m_sourceRing->attachBarToHost(job.pBar_source, m_cleanupStream) != 0) attach_ok = false;
            cudaError_t attachSyncErr = cudaStreamSynchronize(m_cleanupStream);
            if (!attach_ok || attachSyncErr != cudaSuccess) {
                std::cerr << "[finalCleanupLoop] Job #" << job.id
                          << " bar解绑失败: attach_ok=" << attach_ok
                          << ", syncErr=" << cudaGetErrorString(attachSyncErr) << std::endl;
            } else {
                std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " bar已解绑" << std::endl;
            }

            // 3. 定时发布热力图
            auto now = std::chrono::steady_clock::now();
            if (now - m_last_heatmap_publish_time > m_heatmap_publish_interval) {
                std::lock_guard<std::mutex> lock(m_heatmapStreamMutex);
                // 同步 heatmap stream，确保所有排队的 scatter kernel 完成后 CPU 才能安全读直方图
                cudaStreamSynchronize(m_heatmapStream);
                std::cout << "[finalCleanupLoop] Job #" << job.id << " 发布热力图..." << std::endl;
                m_heatmapController->publishHeatmap(m_cleanupStream);
                m_last_heatmap_publish_time = now;
            }

            // 在所有 GPU 任务完成后调用 afterWrite()
            // 这样确保数据完全写入后才标记为"可读"
            // 配合 dispatchLoop 中的 getWriteBar(bias)，实现正确的流控
            std::cout << "[finalCleanupLoop] Job #" << job.id << " 标记写入完成..." << std::endl;
            m_targetRing->afterWrite();
            std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 写入完成，数据可读" << std::endl;

            std::cout << "[finalCleanupLoop] Job #" << job.id << " 释放目标ring读指针..." << std::endl;
            m_targetRing->afterRead();
            std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 目标bar已回收" << std::endl;

            // 4. 有序释放源缓冲区
            std::cout << "[finalCleanupLoop] Job #" << job.id << " 准备释放源bar..." << std::endl;
            {
                std::lock_guard<std::mutex> lock(m_commitMutex);
                m_completedGpuJobs.insert(job.id);

                int released_count = 0;
                while (m_completedGpuJobs.count(m_commitId.load())) {
                    unsigned int releasing_id = m_commitId.load();
                    m_completedGpuJobs.erase(releasing_id);
                    // 在这里调用 afterRead()，真正移动读指针，释放读锁
                    m_sourceRing->afterRead();
                    m_commitId.fetch_add(1);
                    released_count++;
                }

                if (released_count > 0) {
                    std::cout << "[finalCleanupLoop] ✓ 释放了 " << released_count
                              << " 个源bar, 当前commitId=" << m_commitId.load() << std::endl;
                }
            }

            std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 完成" << std::endl;
        }

        std::cout << "[finalCleanupLoop] 主循环退出" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[finalCleanupLoop] 异常: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "[finalCleanupLoop] 未知异常" << std::endl;
    }

    std::cout << "[finalCleanupLoop] ========== 线程结束 ==========" << std::endl;
}
