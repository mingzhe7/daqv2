#include "StreamPool.h"
#include <iostream>

StreamPool::StreamPool(int pool_size) :
    m_poolSize(pool_size),
    m_nextSlotIndex(0) 
{
    if (m_poolSize <= 0) {
        throw std::invalid_argument("Stream pool size must be positive.");
    }
    
    m_streams.resize(m_poolSize);
    m_events.resize(m_poolSize);
    m_isSlotInUse.resize(m_poolSize, false);

    for (int i = 0; i < m_poolSize; ++i) {
        if (cudaStreamCreate(&m_streams[i]) != cudaSuccess || cudaEventCreate(&m_events[i]) != cudaSuccess) {
            std::cerr << "Failed to create CUDA stream or event for pool index " << i << std::endl;
            // 在析构函数中进行清理
            throw std::runtime_error("Failed to initialize StreamPool resources.");
        }
    }
    std::cout << "StreamPool with " << m_poolSize << " slots created successfully." << std::endl;
}

StreamPool::~StreamPool() {
    for (int i = 0; i < m_poolSize; ++i) {
        if (m_streams[i]) {
            // 在销毁流之前，最好先同步，确保所有操作都已完成
            cudaStreamSynchronize(m_streams[i]);
            cudaStreamDestroy(m_streams[i]);
        }
        if (m_events[i]) {
            cudaEventDestroy(m_events[i]);
        }
    }
    std::cout << "StreamPool destroyed." << std::endl;
}

int StreamPool::checkForCompletedTask() {
    for (int i = 0; i < m_poolSize; ++i) {
        if (m_isSlotInUse[i]) {
            cudaError_t status = cudaEventQuery(m_events[i]);
            if (status == cudaSuccess) {
                return i; // 找到一个已完成的任务
            }
            if (status != cudaErrorNotReady) {
                // 如果事件查询出错，也认为该槽位可以被回收
                std::cerr << "CUDA event query failed on slot " << i << ". Error: " << cudaGetErrorString(status) << std::endl;
                return i;
            }
        }
    }
    return -1; // 没有任务完成
}

int StreamPool::acquireFreeSlotIndex() {
    for (int i = 0; i < m_poolSize; ++i) {
        int index = (m_nextSlotIndex + i) % m_poolSize;
        if (!m_isSlotInUse[index]) {
            m_isSlotInUse[index] = true;
            m_nextSlotIndex = (index + 1) % m_poolSize;
            return index;
        }
    }
    return -1; // 所有槽位都在使用中
}

void StreamPool::releaseSlot(int index) {
    if (index >= 0 && index < m_poolSize) {
        m_isSlotInUse[index] = false;
    }
}

cudaStream_t StreamPool::getStream(int index) const {
    if (index >= 0 && index < m_poolSize) {
        return m_streams[index];
    }
    return nullptr;
}

void StreamPool::recordEvent(int index) {
    if (index >= 0 && index < m_poolSize) {
        cudaEventRecord(m_events[index], m_streams[index]);
    }
}

int StreamPool::getSize() const {
    return m_poolSize;
}