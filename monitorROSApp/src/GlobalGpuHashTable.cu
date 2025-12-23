#include "GlobalGpuHashTable.h"
#include "GpuDataUtils.hpp" // 包含独立的GPU辅助工具头文件
#include <iostream>
#include <stdexcept>

// =========================================================================
// 直方图维度常量 (必须与 heatmapProcessor.h 中的定义保持一致)
// =========================================================================
__constant__ int HISTOGRAM_BINS_1D = 4096;
__constant__ int HISTOGRAM_COLS_2D = 450;  // [修复] 从 256 改为 450，与 heatmapProcessor.h 一致
__constant__ int HISTOGRAM_ROWS_2D = 512;  // [修复] 从 256 改为 512，与 heatmapProcessor.h 一致
__constant__ int HISTOGRAM_COLS_3D = 128;  // [修复] 从 64 改为 128，与 heatmapProcessor.h 一致
__constant__ int HISTOGRAM_ROWS_3D = 128;  // [修复] 从 64 改为 128，与 heatmapProcessor.h 一致
__constant__ int HISTOGRAM_DEPTH_3D = 64;

// =========================================================================
// GlobalGpuHashTable 内部使用的 CUDA 核函数
// =========================================================================

/**
 * @brief 核函数: 初始化/清空全局哈希表的键数组
 */
__global__ void clearGlobalHashTableKernel(unsigned long long* keys, int size, unsigned long long empty_key) {
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < size) {
        keys[i] = empty_key;
    }
}

/**
 * @brief 核函数: (阶段一) 并发地将数据聚合到一个全局线性探测哈希表
 */
__global__ void aggregateToGlobalHashTableKernel(const ParsedData* pData, int num_elements,
                                                 bool* valid_flags,
                                                 FieldID x_field, FieldID y_field, FieldID z_field,
                                                 VisualizationMode mode,
                                                 unsigned long long* hash_keys, int* hash_values,
                                                 int table_size, unsigned long long empty_key)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= num_elements || !valid_flags[i]) return;

    const ParsedData& pd = pData[i];
    unsigned long long key;

    // 使用 GpuDataUtils 类来调用辅助函数
    int x = static_cast<int>(GpuDataUtils::getFieldValue(pd, x_field));
    if (mode == VisualizationMode::D1) {
        key = x;
    } else {
        int y = static_cast<int>(GpuDataUtils::getFieldValue(pd, y_field));
        if (mode == VisualizationMode::D2) {
            key = GpuDataUtils::pack_key_2d(x, y);
        } else { // D3
            int z = static_cast<int>(GpuDataUtils::getFieldValue(pd, z_field));
            key = GpuDataUtils::pack_key_3d(x, y, z);
        }
    }
    
    // 核心：无锁线性探测插入/累加逻辑
    int hash_idx = static_cast<unsigned int>(key) % table_size;

    for (int j = 0; j < table_size; ++j) {
        int current_idx = (hash_idx + j) % table_size;
        
        unsigned long long old_key = atomicCAS(&hash_keys[current_idx], empty_key, key);

        if (old_key == empty_key || old_key == key) {
            atomicAdd(&hash_values[current_idx], 1);
            return;
        }
    }
}

/**
 * @brief 核函数: (阶段二) 将无序的哈希表结果散播到有序的最终直方图
 */
__global__ void scatterHashToHistogramKernel(unsigned long long* hash_keys, int* hash_values,
                                             int table_size, unsigned long long empty_key,
                                             VisualizationMode mode,
                                             int* hist1d, int* hist2d, int* hist3d)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= table_size) return;

    unsigned long long key = hash_keys[i];
    if (key != empty_key) {
        // 读取value。注意：这里我们假设在scatter之前，整个聚合已经完成。
        // 如果需要持续累加，这里的逻辑会更复杂。
        // 在当前的设计中，每次processDataAsync都会清空并重建，所以直接读取即可。
        int value = hash_values[i];
        
        if (mode == VisualizationMode::D1) {
            int bin = static_cast<int>(key);
            if (bin >= 0 && bin < HISTOGRAM_BINS_1D) {
                hist1d[bin] = value;
            }
        } else if (mode == VisualizationMode::D2) {
            int x, y;
            GpuDataUtils::unpack_key_2d(key, x, y);
            if (x >= 0 && x < HISTOGRAM_COLS_2D && y >= 0 && y < HISTOGRAM_ROWS_2D) {
                hist2d[y * HISTOGRAM_COLS_2D + x] = value;
            }
        } else { // D3
            int x, y, z;
            GpuDataUtils::unpack_key_3d(key, x, y, z);
            if (x >= 0 && x < HISTOGRAM_COLS_3D && 
                y >= 0 && y < HISTOGRAM_ROWS_3D &&
                z >= 0 && z < HISTOGRAM_DEPTH_3D) {
                int idx = z * (HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D) +
                          y * HISTOGRAM_COLS_3D + x;
                hist3d[idx] = value;
            }
        }
    }
}

// ===================================================================
//                 GlobalGpuHashTable 成员函数实现
// ===================================================================

GlobalGpuHashTable::GlobalGpuHashTable() : d_keys_(nullptr), d_values_(nullptr) {}

GlobalGpuHashTable::~GlobalGpuHashTable() {
    // 自动调用 free() 来释放资源
    free();
}

void GlobalGpuHashTable::allocate() {
    // 防止内存泄漏：如果指针非空，说明可能已经分配
    if (d_keys_ != nullptr || d_values_ != nullptr) {
        std::cout << "Warning: GlobalGpuHashTable::allocate() called on an already allocated object. Ignoring." << std::endl;
        return;
    }
    
    cudaError_t err_k, err_v;
    err_k = cudaMallocManaged(&d_keys_, (size_t)TABLE_SIZE * sizeof(long long));
    err_v = cudaMallocManaged(&d_values_, (size_t)TABLE_SIZE * sizeof(int));
    
    if (err_k != cudaSuccess || err_v != cudaSuccess) {
        // 如果任何一个分配失败，确保所有已分配的内存都被释放
        free(); 
        throw std::runtime_error("Failed to allocate memory for GlobalGpuHashTable");
    }
    
    std::cout << "GlobalGpuHashTable memory allocated successfully." << std::endl;
}

void GlobalGpuHashTable::free() {
    cudaFree(d_keys_);
    d_keys_ = nullptr;
    cudaFree(d_values_);
    d_values_ = nullptr;
}

void GlobalGpuHashTable::clear(cudaStream_t stream) {
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        // 如果内存未分配，则不执行任何操作
        return;
    }
    int blocks = (TABLE_SIZE + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    clearGlobalHashTableKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(d_keys_, TABLE_SIZE, EMPTY_KEY);
    cudaMemsetAsync(d_values_, 0, (size_t)TABLE_SIZE * sizeof(int), stream);
}

void GlobalGpuHashTable::aggregate(const ParsedData* pData, int num_elements, bool* valid_flags,
                                   FieldID x_field, FieldID y_field, FieldID z_field,
                                   VisualizationMode mode, cudaStream_t stream)
{
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        throw std::runtime_error("HashTable is not allocated. Cannot call aggregate().");
    }

    int blocks = (num_elements + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    aggregateToGlobalHashTableKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(
        pData, num_elements, valid_flags,
        x_field, y_field, z_field,
        mode, d_keys_, d_values_,
        TABLE_SIZE, EMPTY_KEY
    );
}

void GlobalGpuHashTable::scatter(int* hist1d, int* hist2d, int* hist3d,
                                 VisualizationMode mode, cudaStream_t stream)
{
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        throw std::runtime_error("HashTable is not allocated. Cannot call scatter().");
    }

    int blocks = (TABLE_SIZE + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    scatterHashToHistogramKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(
        d_keys_, d_values_, TABLE_SIZE, EMPTY_KEY,
        mode, hist1d, hist2d, hist3d
    );
}

bool GlobalGpuHashTable::attachToStream(cudaStream_t stream, unsigned int mode) {
    if (d_keys_ == nullptr || d_values_ == nullptr) return false;

    cudaError_t err;
    err = cudaStreamAttachMemAsync(stream, d_keys_, (size_t)TABLE_SIZE * sizeof(unsigned long long), mode);
    if (err != cudaSuccess) return false;
    err = cudaStreamAttachMemAsync(stream, d_values_, (size_t)TABLE_SIZE * sizeof(int), mode);
    if (err != cudaSuccess) return false;

    return true;
}

bool GlobalGpuHashTable::attachToHost(cudaStream_t stream) {
    return attachToStream(stream, cudaMemAttachHost);
}
