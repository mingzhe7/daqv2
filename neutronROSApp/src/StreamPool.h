#ifndef STREAM_POOL_H
#define STREAM_POOL_H 1
#include <vector>
#include <cuda_runtime.h>

class StreamPool {
public:
    /**
     * @brief 构造函数，创建一个包含指定数量流和事件的池。
     * @param pool_size 池的大小。
     */
    explicit StreamPool(int pool_size);

    /**
     * @brief 析构函数，安全地销毁所有CUDA资源。
     */
    ~StreamPool();

    // 禁用拷贝和赋值，因为CUDA资源不应被随意拷贝
    StreamPool(const StreamPool&) = delete;
    StreamPool& operator=(const StreamPool&) = delete;

    /**
     * @brief 检查是否有任何已提交的任务完成，并返回其在池中的索引。
     * @return 如果有任务完成，返回其索引 (0 到 pool_size-1)；否则返回 -1。
     * 这是一个非阻塞操作。
     */
    int checkForCompletedTask();

    /**
     * @brief 请求一个空闲的流/事件槽位用于提交新任务。
     * @return 如果找到空闲槽位，返回其索引；否则返回 -1。
     */
    int acquireFreeSlotIndex();

    /**
     * @brief 释放一个槽位，使其可用于新任务。
     * 通常在处理完一个已完成的任务后调用。
     * @param index 要释放的槽位索引。
     */
    void releaseSlot(int index);

    /**
     * @brief 获取指定索引的CUDA流。
     * @param index 槽位索引。
     * @return cudaStream_t 句柄。
     */
    cudaStream_t getStream(int index) const;

    /**
     * @brief 在指定流上记录事件，标志着一个任务的提交。
     * @param index 槽位索引。
     */
    void recordEvent(int index);
    
    /**
     * @brief 获取池的大小。
     * @return 池的大小。
     */
    int getSize() const;


private:
    int m_poolSize;
    std::vector<cudaStream_t> m_streams;
    std::vector<cudaEvent_t> m_events;
    std::vector<bool> m_isSlotInUse; // 跟踪每个槽位是否正在使用
    int m_nextSlotIndex; // 用于轮询查找空闲槽位
};
#endif