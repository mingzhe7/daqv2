// eventBuild.cpp

#include "eventBuild.h"
#include "eventBuilder_kernel.h" // TPX4 event parser CUDA kernel
#include <iostream>
#include <vector>
#include <chrono>
eventBuild::eventBuild(cudaRing1D* pR2,cudaRing<ParsedData>* pR1,GuiManager* pGui1):

      m_cudaContext(nullptr), // 总是将指针初始化为nullptr
      m_cudaInitialized(false),
      pR2(pR2),
      pR1(pR1),
      pGui (pGui1),
      m_stopRequested(false)
      
{
    // 通过C接口创建所有CUDA相关的资源
    m_cudaContext = create_cuda_context();
    
    if (m_cudaContext != nullptr) {
        m_cudaInitialized = true;
    } else {
        std::cerr << "Error: Failed to initialize CUDA context in eventBuild." << std::endl;
    }
}

eventBuild::~eventBuild() {
    // 通过C接口安全地销毁所有CUDA资源
    destroy_cuda_context(m_cudaContext);
    m_cudaContext = nullptr; // 良好的实践，防止悬挂指针
}

int eventBuild::init() {
    return m_cudaInitialized ? 0 : -1;
}
int eventBuild::start(){
    // 【重要】现在使用 DataDispatcher 流水线，不再启动独立的 run() 线程
    // 禁用旧的线程启动，避免与 DataDispatcher 并发访问 cudaRing1D 导致竞争条件
    //
    // if (m_processingThread.joinable()) {
    //     // 如果线程已经在运行，则不执行任何操作
    //     return 0;
    // }
    // m_stopRequested = false;
    // // 启动一个新线程，该线程将执行 run() 方法
    // // &eventBuild::run 是成员函数指针，this 是对象实例
    // m_processingThread = std::thread(&eventBuild::run, this);

    m_stopRequested = false;
    std::cout << "eventBuild: 使用 DataDispatcher 流水线，不启动独立线程" << std::endl;
    return 0;
}
int eventBuild::stop(){
    m_stopRequested.store(true); // 设置停止标志
    if (m_processingThread.joinable()) {
        m_processingThread.join(); // 等待线程执行完毕
    }
    return 0;
}
// void eventBuild::run() {
//     std::cout<<"start Build "<<std::endl;
//     // 检查所有依赖项是否有效
//     if (!m_cudaInitialized || !pR2 ) {
//         std::cout<<"not pR2"<<std::endl;
//         return  ;

//     }
    
//     void** pBar = nullptr;
//     int* pAux = nullptr;
//     if(!pR2){
//         std::cout<<"pR2 is null " <<std::endl;
//     }
//     if(!pR1){
//         std::cout<<"pR1 is null " <<std::endl;
//     }
//     if(!pDraw){
//         std::cout<<"pDraw is null " <<std::endl;
//     }
//     if(!m_cudaContext){
//         std::cout<<"m_cudaContext is null " <<std::endl;
//     }

//     while (!m_stopRequested) {
//         std::cout<<"pBar "<<pBar<<std::endl;
//         //std::cout <<"开始聚合cudaaaaa------"<<std::endl;
//         //std::cout<<"enter build while"<<std::endl;
//         pAux = pR2->getAux(pBar);
//         if (!pAux) {
//             pR2->afterRead();
//             continue;
//         }
        
//         unsigned int auxSize = pR2->getAuxLength();
//         void** pWriteBar = pR1->getWriteBar();
//         if (!pWriteBar) {
//             // 如果无法写入，则不应继续处理
//             pR2->afterRead(); // 释放读锁
//             continue;
//         }
//         ParsedData* pParsedData = static_cast<ParsedData*>(*pWriteBar);

//         int batchCount = pAux[0];
//         int headSize = pAux[1];
//         int endSize = pAux[2];

//         if (batchCount <= 0 || (unsigned int)batchCount > (auxSize - 3)) {
//             pR2->afterRead();
           
//             continue;
//         }

//         std::vector<unsigned int> batchSizes(batchCount);
//         for (int i = 0; i < batchCount; i++) {
//             batchSizes[i] = pAux[3 + i]-headSize-endSize;
//         }
//         unsigned int totalSize = 0;
//         std::cout<<"//////////////////start CUDA kernel deal data/////////////////////"<<std::endl;
//         // 调用CUDA封装函数，将不透明指针传递给它
//         bool success = launch_process_bar_data_kernel(
//             m_cudaContext,
//             static_cast<char*>(*pBar),
//             batchCount,
//             headSize,
//             endSize,
//             batchSizes.data(),
//             pParsedData,
//             totalSize
//         );

//         if (!success) {
//             fprintf(stderr, "Error: Failed to process data bar with CUDA kernel.\n");
//         }

//         pR2->afterRead();
//         pR1->afterWrite();
//         void** pBarDraw = pR2->getReadBar();
//         ParsedData* pDrawData = static_cast<ParsedData*>(*pBarDraw);
//         if (pParsedData) {
//             pDraw->updateHeatmap(pDrawData, totalSize);
//             pR2->afterRead();}

//     }

// }
void eventBuild::run() {
    std::cout << "start Build" << std::endl;
    // 1. 启动前的依赖项检查（GUI 已屏蔽，去除对 pGui 的依赖）
    if (!m_cudaInitialized || !pR2 || !pR1) {
        std::cerr << "Error: eventBuild dependencies are not properly initialized. Thread will exit." << std::endl;
        return;
    }

    // 2. 外部主循环，确保线程在没有收到停止请求时一直存活
    while (!m_stopRequested.load()) {
        
        bool workDoneInThisCycle = false; // 标记本轮循环是否处理了数据
        void** pBar = nullptr;

        // 3. 内部处理循环，处理所有在环形缓冲区中排队的数据
        //    这个循环会一次性处理完所有可读的数据，然后再进入下一次主循环的检查
        while ((pBar = pR2->getReadBar(0)) != nullptr) {
            //printf("DEBUG: pBar address from ring buffer: %p\n", *pBar); // 打印地址
            workDoneInThisCycle = true; // 成功获取数据，标记为已工作
            cudaStream_t stream = get_cuda_stream(m_cudaContext);

            // ------------ 以下是单次数据处理的完整逻辑 -------------

            //std::cout << "Processing data bar at: " << pBar << std::endl;
            
            int* pAux = pR2->getAux(pBar);
            if (!pAux) {
                // 辅助数据无效，跳过这个数据块
                pR2->afterRead();
                continue; // 继续处理下一个
            }
            
            unsigned int auxSize = pR2->getAuxLength();
            void** pWriteBar = pR1->getWriteBar();
            if (!pWriteBar) {
                // 无法获取写入目标，暂时无法处理，释放读锁并等待下一轮
               // pR2->afterRead(); 
                break; // 跳出内部循环，稍后重试
            }
            
            ParsedData* pParsedData = static_cast<ParsedData*>(*pWriteBar);
            std::cout << "Base address of ParsedData: " << &pParsedData[0] << std::endl;

            int batchCount = pAux[0];
            int headSize = pAux[1];
            int endSize = pAux[2];

            // 检查辅助数据中的包数量是否有效
            if (batchCount <= 0 || (unsigned int)batchCount > (auxSize - 3)) {
                // 包数量异常，跳过
               // pR1->popWrite(); // 归还未使用的写入位置
                pR2->afterRead();
                continue; // 继续处理下一个
            }

            // 准备调用CUDA核函数的数据
            std::vector<unsigned int> batchSizes(batchCount);
            for (int i = 0; i < batchCount; i++) {
                // 从辅助数据中读取每个包的大小
                batchSizes[i] = pAux[3 + i] - headSize - endSize;
            }

            unsigned int totalSize = 0;
            std::cout << "////////////////// Starting TPX4 event parser CUDA kernel /////////////////////" << std::endl;
            pR2->attachBarToStream(pBar, stream); // 绑定输入缓冲区到CUDA流
            pR1->attachBarToStream(pWriteBar, stream); //
            // 调用 CUDA 封装函数进行 TPX4 event 数据解析
            bool success = launch_process_bar_data_tpx4_event_kernel(
                m_cudaContext,
                static_cast<char*>(*pBar),
                batchCount,
                headSize,
                endSize,
                batchSizes.data(),
                pParsedData,
                totalSize
            );

            if (!success) {
                fprintf(stderr, "Error: Failed to process data bar with CUDA kernel.\n");
            }
            pR2->attachBarToHost(pBar,stream); // 解绑输入缓冲区
            pR1->attachBarToHost(pWriteBar,stream); // 解绑输出缓冲区

            cudaError_t syncError = cudaStreamSynchronize(stream);
            int* pR1Aux = pR1->getAux(pWriteBar);
            if (pR1Aux) {
                pR1Aux[0] = totalSize; // 更新输出缓冲区的辅助数据
            }
            if (syncError != cudaSuccess) {
                fprintf(stderr, "CUDA流同步错误: %s\n", cudaGetErrorString(syncError));

            }
            
            // 释放源环形缓冲区 (pR2) 的读锁
            pR2->afterRead();
            // 提交目标环形缓冲区 (pR1) 的写操作
            pR1->afterWrite();

            // 更新绘图数据 (从pR1读取刚刚处理完的数据)
            // 注意：这里需要重新获取读指针，因为afterWrite后指针可能才有效
            // void** pBarDraw = pR1->getReadBar(0);
            // if (pBarDraw) {
            //     ParsedData* pDrawData = static_cast<ParsedData*>(*pBarDraw);
            //    // pGui->updateHeatmapData(pDrawData, totalSize);
            //     std::cout << "Heatmap data updated with " << totalSize << " elements." << std::endl;
            //     pR1->afterRead(); // 绘图使用完毕后，释放pR1的读锁
            // }
            std::cout << "Heatmap data updated with " << totalSize << " elements." << std::endl;
            pR1->afterRead();
            // ------------ 单次数据处理逻辑结束 -------------
        }

        // 4. 如果本轮循环没有处理任何数据，则休眠
        if (!workDoneInThisCycle) {
            // 短暂休眠以避免CPU空转，让出执行权给其他线程
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    std::cout << "Event build thread has stopped." << std::endl;
}

// 新增：GPU预处理实现（将BatchInfo计算从CUDA文件移到这里）
int eventBuild::prepareGpuPreprocessing(void** pBar, cudaRing1D* sourceRing, 
                                       BatchInfo*& outBatchInfo, int& outBatchCount, 
                                       unsigned int& outTotalDataBlocks) {
    if (!pBar || !(*pBar) || !sourceRing) {
        return -1;
    }
    
    // 从环形缓冲区获取辅助数据
    int* pAux = sourceRing->getAux(pBar);
    if (!pAux) {
        return -1;
    }
    
    // 获取基本参数
    outBatchCount = pAux[0];
    int headSize = pAux[1];
    int endSize = pAux[2];
    
    if (outBatchCount <= 0) {
        return -1;
    }
    
    // 分配BatchInfo数组
    outBatchInfo = new BatchInfo[outBatchCount];
    outTotalDataBlocks = 0;
    
    // 计算BatchInfo（这部分原本在eventBuilder_kernel.cu的launch_process_bar_data_kernel函数中）
    const int BYTES_PER_DATA_ITEM = 8;
    unsigned int cumulativeOffset = 0;
    
    for (int i = 0; i < outBatchCount; i++) {
        outBatchInfo[i].cumulativeDataBlocks = outTotalDataBlocks;
        outBatchInfo[i].batchStartOffset = cumulativeOffset;

        // 计算当前batch的纯数据大小
        unsigned int batchSize = pAux[3 + i] - headSize - endSize;
        outTotalDataBlocks += (batchSize + BYTES_PER_DATA_ITEM - 1) / BYTES_PER_DATA_ITEM;

        // 计算下一个batch的总偏移量（对齐到8字节）
        unsigned int batchTotalSize = headSize + batchSize + endSize;
        unsigned int alignedBatchTotalSize = (batchTotalSize + 7) & ~7;
        cumulativeOffset += alignedBatchTotalSize;
    }
    
    return 0;
}

// 新增：启动GPU核函数实现
int eventBuild::launchGpuKernel(void** pBar, void** pWriteBar, const BatchInfo* batchInfo, int batchCount,
                                unsigned int totalDataBlocks, ParsedData* outputBuffer,
                                cudaEvent_t event, BatchInfo** out_d_batchInfo,
                                int headSize) {
    if (!pBar || !(*pBar) || !pWriteBar || !batchInfo || batchCount <= 0 || totalDataBlocks == 0 || !outputBuffer) {
        return -1;
    }

    if (!m_cudaInitialized || !m_cudaContext) {
        return -1;
    }

    // 获取CUDA流
    cudaStream_t stream = get_cuda_stream(m_cudaContext);

    // 【关键】AGX Orin 统一内存：绑定源 bar 到 GPU 流（单流独占模式）
    if (pR2) {
        pR2->attachBarToStream(pBar, stream, cudaMemAttachSingle);
    }
    std::cout<<"pBar"<<pBar<<std::endl;

    // 【关键】绑定目标 bar 到 GPU 流
    if (pR1) {
        pR1->attachBarToStream(pWriteBar, stream, cudaMemAttachSingle);
    }

    // 启动GPU核函数（调用 TPX4 event parser 的简化 CUDA 函数）
    BatchInfo* d_batchInfo = nullptr;
    int effectiveHeadSize = headSize;
    if (pR2) {
        int* aux = pR2->getAux(pBar);
        if (aux && aux[1] > 0) {
            effectiveHeadSize = aux[1];
        }
    }
    bool success = launch_tpx4_event_kernel_only(stream, static_cast<char*>(*pBar), batchInfo,
                                         batchCount, totalDataBlocks, outputBuffer, &d_batchInfo,
                                         effectiveHeadSize);

    if (!success) {
        // 失败时解绑
        if (pR2) {
            pR2->attachBarToHost(pBar, stream);
        }
        if (pR1) {
            pR1->attachBarToHost(pWriteBar, stream);
        }
        return -1;
    }

    // 记录事件（不要立即同步，由 gpuReaperLoop 等待）
    cudaEventRecord(event, stream);

    // 如果调用者提供了输出参数，返回GPU内存指针
    if (out_d_batchInfo) {
        *out_d_batchInfo = d_batchInfo;
    }

    return 0;
}

// 解绑 GPU 处理完成后的 bar
int eventBuild::unbindBarsAfterGpu(void** pBar, void** pWriteBar) {
    if (!pBar || !pWriteBar) {
        return -1;
    }

    if (!m_cudaInitialized || !m_cudaContext) {
        return -1;
    }

    // 获取CUDA流
    cudaStream_t stream = get_cuda_stream(m_cudaContext);

    // 解绑源 bar（绑定回主机）
    if (pR2) {
        pR2->attachBarToHost(pBar, stream);
    }

    // 解绑目标 bar（绑定回主机）
    if (pR1) {
        pR1->attachBarToHost(pWriteBar, stream);
    }

    return 0;
}
