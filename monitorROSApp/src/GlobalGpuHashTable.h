#ifndef GLOBAL_GPU_HASHTABLE_H
#define GLOBAL_GPU_HASHTABLE_H

#include <cuda_runtime.h>
#include "shared_field_defs.h" // For ParsedData, FieldID
#include "VisualizationTypes.h" // For VisualizationMode
#include "GpuDataUtils.hpp"
/**
 * @class GlobalGpuHashTable
 * @brief 一个基于GPU全局内存的、使用线性探测解决冲突的并行哈希表。
 * * 该类封装了在GPU上进行大规模数据聚合所需的所有逻辑，包括内存管理、
 * 并发插入和结果转换。它被设计为线程安全的，并可通过CUDA流进行异步操作。
 */
class GlobalGpuHashTable {
public:
    /**
     * @brief 构造函数。
     */
    GlobalGpuHashTable();

    /**
     * @brief 析构函数，自动释放GPU内存。
     */
    ~GlobalGpuHashTable();

    // 禁止拷贝和赋值，确保资源管理的唯一性
    GlobalGpuHashTable(const GlobalGpuHashTable&) = delete;
    GlobalGpuHashTable& operator=(const GlobalGpuHashTable&) = delete;

    /**
     * @brief 分配哈希表所需的GPU内存。
     * @throws std::runtime_error 如果内存分配失败。
     */
    void allocate();

    /**
     * @brief 释放哈希表占用的GPU内存。
     */
    void free();

    /**
     * @brief 异步清空哈希表，为下一次聚合做准备。
     * @param stream 用于执行清空操作的CUDA流。
     */
    void clear(cudaStream_t stream);

    /**
     * @brief (阶段一) 异步地将一批原始数据聚合到哈希表中。
     * @param pData 指向原始数据的GPU指针。
     * @param num_elements 原始数据的数量。
     * @param valid_flags 指向一个布尔数组的GPU指针，标记哪些数据是有效的。
     * @param x_field, y_field, z_field 用于构成哈希键的字段ID。
     * @param mode 当前的可视化模式 (1D, 2D, 3D)。
     * @param stream 用于执行聚合操作的CUDA流。
     */
    void aggregate(const ParsedData* pData, int num_elements, bool* valid_flags,
                   FieldID x_field, FieldID y_field, FieldID z_field,
                   VisualizationMode mode, cudaStream_t stream);

    /**
     * @brief (阶段二) 异步地将哈希表中无序的聚合结果散播(scatter)到有序的最终直方图缓冲区中。
     * @param hist1d, hist2d, hist3d 指向最终1D/2D/3D直方图缓冲区的GPU指针。
     * @param mode 当前的可视化模式，用于决定如何解包key和写入哪个缓冲区。
     * @param stream 用于执行散播操作的CUDA流。
     */
    void scatter(int* hist1d, int* hist2d, int* hist3d,
                 VisualizationMode mode, cudaStream_t stream);

    // Unified Memory binding helpers (AGX Orin)
    bool attachToStream(cudaStream_t stream, unsigned int mode = cudaMemAttachSingle);
    bool attachToHost(cudaStream_t stream);

private:
    // 哈希表配置常量
    static constexpr int TABLE_SIZE = 4 * 1024 * 1024; // 419万个槽位
    static constexpr unsigned long long EMPTY_KEY = static_cast<unsigned long long>(-1); // 空键的特殊标记值
    static constexpr int THREADS_PER_BLOCK = 256;      // CUDA核函数配置

    // 指向GPU全局内存的指针
    unsigned long long* d_keys_{nullptr}; // 存储哈希键的数组
    int* d_values_{nullptr};     // 存储哈希值的数组
};

#endif // GLOBAL_GPU_HASHTABLE_H
