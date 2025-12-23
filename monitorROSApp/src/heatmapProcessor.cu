#include "heatmapProcessor.h"
#include "GpuDataUtils.hpp" // 包含独立的GPU辅助工具头文件
#include <iostream>
#include <stdexcept>

// =========================================================================
// heatmapProcessor 内部使用的 CUDA 核函数
// (只剩下与自身业务相关的内核)
// =========================================================================

/**
 * @brief 核函数: 数据筛选
 */
__global__ void filterDataKernel(const ParsedData* pData, size_t num_elements, bool* valid_flags) {
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= num_elements) return;
    const ParsedData& pd = pData[i];
    
    // 使用 GpuDataUtils 类来调用辅助函数
    bool is_valid = (!GpuDataUtils::isAllZeroDevice(pd) &&
                     pd.Pileup == 0 &&
                     pd.EoC <= 223);
                     
    valid_flags[i] = is_valid;
}


// ===================================================================
//                 heatmapProcessor 成员函数实现
// ===================================================================

heatmapProcessor::heatmapProcessor() {
    // 在构造函数中创建哈希表实例
    m_hash_table = std::make_unique<GlobalGpuHashTable>();
}

heatmapProcessor::~heatmapProcessor() {
    // std::unique_ptr 会自动调用 m_hash_table 的析构函数，
    // 该析构函数会调用 free() 来释放哈希表的内存，无需手动操作。
}

std::shared_ptr<heatmapProcessor> heatmapProcessor::getInstance() {
    std::lock_guard<std::mutex> lock(instance_mutex_);
    if (!instance_) {
        instance_.reset(new heatmapProcessor());
    }
    return instance_;
}

bool heatmapProcessor::isInitialized() const {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    return initialized_;
}

/**
 * @brief [缺失的函数实现] 设置当前的可视化模式
 */
void heatmapProcessor::setVisualizationMode(VisualizationMode mode) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    current_mode_ = mode;
}

/**
 * @brief [缺失的函数实现] 设置当前用于可视化的字段
 */
void heatmapProcessor::setVisualizationFields(FieldID x_field, FieldID y_field, FieldID z_field) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    current_x_field_ = x_field;
    current_y_field_ = y_field;
    current_z_field_ = z_field;
}

CudaResult heatmapProcessor::initialize(size_t max_batch_size) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    if (initialized_) return CudaResult::SUCCESS;
    max_batch_size_ = max_batch_size;
    CudaResult result = allocateDeviceMemory();
    if (result == CudaResult::SUCCESS) {
        initialized_ = true;
        return resetHistogramUnlocked();
    }
    return result;
}

CudaResult heatmapProcessor::processDataAsync(const ParsedData* pData_pinned_host, size_t num_elements, 
                                            cudaStream_t stream, cudaEvent_t completion_event) 
{
    std::lock_guard<std::mutex> lock(processing_mutex_);
    if (!initialized_ || !m_hash_table) return CudaResult::ERROR_NOT_INITIALIZED;

    // Guard: prevent out-of-bounds on d_valid_flags_ when caller submits a larger batch than we allocated for.
    if (num_elements > max_batch_size_) {
        // Still record the event to avoid downstream deadlock waiting on an unrecorded event.
        cudaEventRecord(completion_event, stream);
        return CudaResult::ERROR_INVALID_ARGUMENT;
    }

    // 【关键】AGX Orin Unified Memory：绑定内部工作区到当前stream（单流独占）
    // 必须先于任何kernel/async memset/copy提交到该stream。
    CudaResult attachRes = attachInternalToStreamUnlocked(stream, cudaMemAttachSingle);
    if (attachRes != CudaResult::SUCCESS) {
        return attachRes;
    }

    if (!pData_pinned_host || num_elements == 0) {
        cudaEventRecord(completion_event, stream);
        return CudaResult::SUCCESS;
    }

    // --- 步骤 1: 筛选数据 (自身职责) ---
    int threads = THREADS_PER_BLOCK;
    int blocks = (num_elements + threads - 1) / threads;
    filterDataKernel<<<blocks, threads, 0, stream>>>(pData_pinned_host, num_elements, d_valid_flags_);
    
    // --- 步骤 2: (阶段一) 委托给哈希表进行聚合 ---
    m_hash_table->aggregate(pData_pinned_host, num_elements, d_valid_flags_,
                             current_x_field_, current_y_field_, current_z_field_,
                             current_mode_, stream);

    // --- 步骤 3: (阶段二) 委托给哈希表进行散播 ---
    m_hash_table->scatter(d_histogram_1d_, d_histogram_2d_, d_histogram_3d_,
                           current_mode_, stream);

    // 4. 在流水线末尾记录事件
    cudaError_t err = cudaEventRecord(completion_event, stream);
    if (err != cudaSuccess) {
        std::cerr << "cudaEventRecord failed: " << cudaGetErrorString(err) << std::endl;
        return CudaResult::ERROR_KERNEL_EXECUTION;
    }
    
    return CudaResult::SUCCESS;
}

CudaResult heatmapProcessor::resetHistogram() {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    return resetHistogramUnlocked();
}

CudaResult heatmapProcessor::resetHistogramUnlocked() {
    if (!initialized_ || !m_hash_table) return CudaResult::ERROR_NOT_INITIALIZED;

    // 1. 委托哈希表清空它自己的内部状态
    m_hash_table->clear(0); // 在默认流上清空

    // 2. 清空最终的直方图
    cudaMemset(d_histogram_1d_, 0, (size_t)HISTOGRAM_BINS_1D * sizeof(int));
    cudaMemset(d_histogram_2d_, 0, (size_t)HISTOGRAM_ROWS_2D * HISTOGRAM_COLS_2D * sizeof(int));
    cudaMemset(d_histogram_3d_, 0, (size_t)HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D * HISTOGRAM_DEPTH_3D * sizeof(int));
    
    // 等待所有清空操作完成
    cudaDeviceSynchronize();

    return CudaResult::SUCCESS;
}

/**
 * @brief [缺失的函数实现] 从GPU获取计算完成的直方图数据
 */
CudaResult heatmapProcessor::getHistogramData(std::vector<double>& cpu_data, std::vector<int>& dims) {
    // 不使用 processing_mutex_ 锁，避免与 processDataAsync 产生锁竞争
    // 调用者已经通过 cudaEventSynchronize 确保了当前 job 的 GPU 写入完成
    // 注意：这意味着读取的是"某个时刻"的直方图快照，可能不包含最新数据
    if (!initialized_) return CudaResult::ERROR_NOT_INITIALIZED;

    cpu_data.clear();
    dims.clear();

    // 直接从 Unified Memory 读取数据
    // 调用者已经通过 cudaEventSynchronize 确保了 GPU 写入完成
    switch (current_mode_) {
        case VisualizationMode::D1: {
            size_t size = HISTOGRAM_BINS_1D;
            cpu_data.resize(size);
            for (size_t i = 0; i < size; ++i) cpu_data[i] = static_cast<double>(d_histogram_1d_[i]);
            dims = {HISTOGRAM_BINS_1D};
            break;
        }
        case VisualizationMode::D2: {
            size_t size = (size_t)HISTOGRAM_ROWS_2D * HISTOGRAM_COLS_2D;
            cpu_data.resize(size);
            for (size_t i = 0; i < size; ++i) cpu_data[i] = static_cast<double>(d_histogram_2d_[i]);
            dims = {HISTOGRAM_ROWS_2D, HISTOGRAM_COLS_2D};
            break;
        }
        case VisualizationMode::D3: {
            size_t size = (size_t)HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D * HISTOGRAM_DEPTH_3D;
            cpu_data.resize(size);
            for (size_t i = 0; i < size; ++i) cpu_data[i] = static_cast<double>(d_histogram_3d_[i]);
            dims = {HISTOGRAM_DEPTH_3D, HISTOGRAM_ROWS_3D, HISTOGRAM_COLS_3D};
            break;
        }
    }
    return CudaResult::SUCCESS;
}

CudaResult heatmapProcessor::allocateDeviceMemory() {
    cudaError_t err;

    // 1. 委托哈希表分配它自己的内存
    try {
        m_hash_table->allocate();
    } catch (const std::exception& e) {
        std::cerr << "Failed to allocate GlobalGpuHashTable: " << e.what() << std::endl;
        return CudaResult::ERROR_MEMORY_ALLOCATION;
    }

    // 2. 分配自己需要的内存
    err = cudaMallocManaged(&d_histogram_1d_, (size_t)HISTOGRAM_BINS_1D * sizeof(int));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;
    err = cudaMallocManaged(&d_histogram_2d_, (size_t)HISTOGRAM_ROWS_2D * HISTOGRAM_COLS_2D * sizeof(int));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;
    err = cudaMallocManaged(&d_histogram_3d_, (size_t)HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D * HISTOGRAM_DEPTH_3D * sizeof(int));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;
    
    err = cudaMallocManaged(&d_valid_flags_, max_batch_size_ * sizeof(bool));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;

    return CudaResult::SUCCESS;
}

void heatmapProcessor::freeDeviceMemory() {
    // 委托哈希表释放它自己的内存
    if(m_hash_table) {
        m_hash_table->free();
    }

    // 释放自己的内存
    cudaFree(d_histogram_1d_); d_histogram_1d_ = nullptr;
    cudaFree(d_histogram_2d_); d_histogram_2d_ = nullptr;
    cudaFree(d_histogram_3d_); d_histogram_3d_ = nullptr;
    
    cudaFree(d_valid_flags_); d_valid_flags_ = nullptr;
    
    initialized_ = false;
}

CudaResult heatmapProcessor::attachInternalToStream(cudaStream_t stream, unsigned int mode) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    return attachInternalToStreamUnlocked(stream, mode);
}

CudaResult heatmapProcessor::attachInternalToHost(cudaStream_t stream) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    return attachInternalToHostUnlocked(stream);
}

CudaResult heatmapProcessor::attachInternalToStreamUnlocked(cudaStream_t stream, unsigned int mode) {
    if (!initialized_ || !m_hash_table) return CudaResult::ERROR_NOT_INITIALIZED;

    cudaError_t err;
    auto attach = [&](void* ptr, size_t bytes) -> bool {
        if (!ptr) return true;
        err = cudaStreamAttachMemAsync(stream, ptr, bytes, mode);
        return err == cudaSuccess;
    };

    if (!m_hash_table->attachToStream(stream, mode)) {
        return CudaResult::ERROR_MEMORY_COPY;
    }

    if (!attach(d_histogram_1d_, (size_t)HISTOGRAM_BINS_1D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_2d_, (size_t)HISTOGRAM_ROWS_2D * HISTOGRAM_COLS_2D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_3d_, (size_t)HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D * HISTOGRAM_DEPTH_3D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_valid_flags_, max_batch_size_ * sizeof(bool))) return CudaResult::ERROR_MEMORY_COPY;

    return CudaResult::SUCCESS;
}

CudaResult heatmapProcessor::attachInternalToHostUnlocked(cudaStream_t stream) {
    if (!initialized_ || !m_hash_table) return CudaResult::ERROR_NOT_INITIALIZED;

    cudaError_t err;
    auto attach = [&](void* ptr, size_t bytes) -> bool {
        if (!ptr) return true;
        err = cudaStreamAttachMemAsync(stream, ptr, bytes, cudaMemAttachHost);
        return err == cudaSuccess;
    };

    if (!m_hash_table->attachToHost(stream)) {
        return CudaResult::ERROR_MEMORY_COPY;
    }

    if (!attach(d_histogram_1d_, (size_t)HISTOGRAM_BINS_1D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_2d_, (size_t)HISTOGRAM_ROWS_2D * HISTOGRAM_COLS_2D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_3d_, (size_t)HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D * HISTOGRAM_DEPTH_3D * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_valid_flags_, max_batch_size_ * sizeof(bool))) return CudaResult::ERROR_MEMORY_COPY;

    return CudaResult::SUCCESS;
}
