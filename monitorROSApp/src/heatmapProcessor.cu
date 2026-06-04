#include "heatmapProcessor.h"
#include "GpuDataUtils.hpp" // 包含独立的GPU辅助工具头文件
#include <iostream>
#include <stdexcept>
#include <cstdio>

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
	    bool is_all_zero = GpuDataUtils::isAllZeroDevice(pd);
	    bool is_valid = (!is_all_zero && pd.EoC <= 223);

	    valid_flags[i] = is_valid;

	    if (i < 16 || (is_valid && i < 2048)) {
	        printf("[heatmapFilter] i=%d valid=%u zero=%u PID=%llu SID=%u TPX4=%u EoC=%u Col=%d Row=%d ToA=%u ToT=%u POS=%d\\n",
	               i,
	               (unsigned int)is_valid,
	               (unsigned int)is_all_zero,
	               (unsigned long long)pd.PID,
	               (unsigned int)pd.SID,
	               (unsigned int)pd.TPX4_ID,
	               (unsigned int)pd.EoC,
	               pd.Col,
	               pd.Row,
	               (unsigned int)pd.ToA,
	               (unsigned int)pd.ToT,
	               pd.POS);
	    }
	}


// ===================================================================
//                 heatmapProcessor 成员函数实现
// ===================================================================

heatmapProcessor::heatmapProcessor() {
    // 两种聚合器都实例化，运行时按 aggregator_type_ 选用。
    m_hash_table = std::make_unique<GlobalGpuHashTable>();
    m_direct_hist = std::make_unique<DirectHistogram>();
}

heatmapProcessor::~heatmapProcessor() {
    if (m_agg_start_event_) cudaEventDestroy(m_agg_start_event_);
    if (m_agg_end_event_)   cudaEventDestroy(m_agg_end_event_);
    // std::unique_ptr 会自动调用 m_hash_table 的析构函数
}

void heatmapProcessor::setAggregatorType(AggregatorType type) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    if (aggregator_type_ != type) {
        aggregator_type_ = type;
        std::cout << "[heatmapProcessor] Aggregator 切换为: "
                  << (type == AggregatorType::HASHTABLE ? "HASHTABLE" : "DIRECT")
                  << std::endl;
    }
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

CudaResult heatmapProcessor::initialize(size_t max_batch_size, const HistogramDimensions& dims) {
    std::lock_guard<std::mutex> lock(processing_mutex_);
    if (initialized_) return CudaResult::SUCCESS;
    max_batch_size_ = max_batch_size;
    dims_ = dims;

    // 将维度配置同步到 GPU __constant__ 内存（聚合 kernel + eventBuilder kernel + DirectHistogram）
    syncHistogramDimensionsToGpu(dims_);
    syncChipLayoutToEventBuilder(dims_);
    syncDirectHistogramDims(dims_);

    // 创建时序诊断事件（非 DisableTiming，要测 elapsed time）
    cudaEventCreate(&m_agg_start_event_);
    cudaEventCreate(&m_agg_end_event_);
    std::cout << "[heatmapProcessor] 初始化维度: "
              << "1D=" << dims_.bins_1d
              << ", 2D=" << dims_.rows_2d << "x" << dims_.cols_2d
              << ", 3D=" << dims_.rows_3d << "x" << dims_.cols_3d << "x" << dims_.depth_3d
              << std::endl;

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

    // 计算当前模式对应的直方图缓冲区字节大小
    size_t hist_bytes = 0;
    switch (current_mode_) {
        case VisualizationMode::D1:
            hist_bytes = (size_t)dims_.bins_1d * sizeof(int);
            break;
        case VisualizationMode::D2:
            hist_bytes = (size_t)dims_.rows_2d * dims_.cols_2d * sizeof(int);
            break;
        case VisualizationMode::D3:
            hist_bytes = (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d * sizeof(int);
            break;
    }

    // 非阻塞查询上一帧的聚合耗时（若已就绪），累计统计
    if (m_frame_count_ > 0 && m_agg_start_event_ && m_agg_end_event_) {
        if (cudaEventQuery(m_agg_end_event_) == cudaSuccess) {
            float last_ms = 0.0f;
            if (cudaEventElapsedTime(&last_ms, m_agg_start_event_, m_agg_end_event_) == cudaSuccess) {
                m_agg_time_acc_ms_ += last_ms;
                m_agg_time_samples_++;
                if (last_ms > m_agg_time_max_ms_) m_agg_time_max_ms_ = last_ms;
            }
        }
    }

    // 每 100 帧打印一次统计
    if (m_frame_count_ > 0 && (m_frame_count_ % 100) == 0) {
        double avg = (m_agg_time_samples_ > 0)
                     ? (m_agg_time_acc_ms_ / static_cast<double>(m_agg_time_samples_))
                     : -1.0;
        std::cout << "[heatmapProcessor] agg="
                  << (aggregator_type_ == AggregatorType::HASHTABLE ? "HASHTABLE" : "DIRECT")
                  << " frame=" << m_frame_count_
                  << " N=" << num_elements
                  << " last100: avg=" << avg << "ms"
                  << " max=" << m_agg_time_max_ms_ << "ms"
                  << " samples=" << m_agg_time_samples_ << std::endl;
        m_agg_time_acc_ms_ = 0.0;
        m_agg_time_max_ms_ = 0.0;
        m_agg_time_samples_ = 0;
    }
    m_frame_count_++;

    // 聚合耗时开始打点（诊断）
    if (m_agg_start_event_) cudaEventRecord(m_agg_start_event_, stream);

    // --- 步骤 0: publish 触发的清零（时间窗口累加的起点）---
    // 只有当 publish 刚读完 hist 并 mark 过，下一帧开头才清零，
    // 保证两次 publish 之间所有 aggregate 累加到同一 hist
    if (m_should_clear_.exchange(false, std::memory_order_acq_rel)) {
        int* target_hist = nullptr;
        switch (current_mode_) {
            case VisualizationMode::D1: target_hist = d_histogram_1d_; break;
            case VisualizationMode::D2: target_hist = d_histogram_2d_; break;
            case VisualizationMode::D3: target_hist = d_histogram_3d_; break;
        }
        if (target_hist && hist_bytes > 0) {
            cudaMemsetAsync(target_hist, 0, hist_bytes, stream);
        }
    }

    // --- 步骤 1: 筛选数据 (两种聚合器都需要) ---
    int threads = THREADS_PER_BLOCK;
    int blocks = (num_elements + threads - 1) / threads;
    filterDataKernel<<<blocks, threads, 0, stream>>>(pData_pinned_host, num_elements, d_valid_flags_);

    if (aggregator_type_ == AggregatorType::HASHTABLE) {
        // 现行路径：clear → aggregate → scatter
        m_hash_table->clear(stream);
        m_hash_table->aggregate(pData_pinned_host, num_elements, d_valid_flags_,
                                current_x_field_, current_y_field_, current_z_field_,
                                current_mode_, stream);
        m_hash_table->scatter(d_histogram_1d_, d_histogram_2d_, d_histogram_3d_,
                              current_mode_, stream, hist_bytes);
    } else {
        // DIRECT 路径：memset hist + warp-merge + atomicAdd（单 kernel）
        m_direct_hist->aggregate(pData_pinned_host, num_elements, d_valid_flags_,
                                 current_x_field_, current_y_field_, current_z_field_,
                                 current_mode_, stream,
                                 d_histogram_1d_, d_histogram_2d_, d_histogram_3d_,
                                 hist_bytes);
    }

    // 聚合耗时结束打点
    if (m_agg_end_event_) cudaEventRecord(m_agg_end_event_, stream);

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
    m_hash_table->clear(0);

    // 2. 清空最终的直方图（使用运行时维度）
    cudaMemset(d_histogram_1d_, 0, (size_t)dims_.bins_1d * sizeof(int));
    cudaMemset(d_histogram_2d_, 0, (size_t)dims_.rows_2d * dims_.cols_2d * sizeof(int));
    cudaMemset(d_histogram_3d_, 0, (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d * sizeof(int));

    cudaDeviceSynchronize();

    // 显式清零后，下一帧不用再清一次
    m_should_clear_.store(false, std::memory_order_release);

    return CudaResult::SUCCESS;
}

/**
 * @brief [缺失的函数实现] 从GPU获取计算完成的直方图数据
 */
CudaResult heatmapProcessor::getHistogramData(std::vector<int>& cpu_data, std::vector<int>& out_dims) {
    // 不使用 processing_mutex_ 锁，避免与 processDataAsync 产生锁竞争
    // 调用者已经通过 cudaEventSynchronize 确保了当前 job 的 GPU 写入完成
    if (!initialized_) return CudaResult::ERROR_NOT_INITIALIZED;

    cpu_data.clear();
    out_dims.clear();

    switch (current_mode_) {
        case VisualizationMode::D1: {
            size_t size = dims_.bins_1d;
            cpu_data.assign(d_histogram_1d_, d_histogram_1d_ + size);
            out_dims = {dims_.bins_1d};
            break;
        }
        case VisualizationMode::D2: {
            size_t size = (size_t)dims_.rows_2d * dims_.cols_2d;
            cpu_data.assign(d_histogram_2d_, d_histogram_2d_ + size);
            // NTNDArray 约定: dim[0]=x(cols, 最快变化), dim[1]=y(rows, 慢变化)
            out_dims = {dims_.cols_2d, dims_.rows_2d};
            break;
        }
        case VisualizationMode::D3: {
            size_t size = (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d;
            cpu_data.assign(d_histogram_3d_, d_histogram_3d_ + size);
            out_dims = {dims_.depth_3d, dims_.rows_3d, dims_.cols_3d};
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

    // 2. 分配自己需要的内存（使用运行时维度）
    err = cudaMallocManaged(&d_histogram_1d_, (size_t)dims_.bins_1d * sizeof(int));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;
    err = cudaMallocManaged(&d_histogram_2d_, (size_t)dims_.rows_2d * dims_.cols_2d * sizeof(int));
    if (err != cudaSuccess) return CudaResult::ERROR_MEMORY_ALLOCATION;
    err = cudaMallocManaged(&d_histogram_3d_, (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d * sizeof(int));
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

    if (!attach(d_histogram_1d_, (size_t)dims_.bins_1d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_2d_, (size_t)dims_.rows_2d * dims_.cols_2d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_3d_, (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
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

    if (!attach(d_histogram_1d_, (size_t)dims_.bins_1d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_2d_, (size_t)dims_.rows_2d * dims_.cols_2d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_histogram_3d_, (size_t)dims_.rows_3d * dims_.cols_3d * dims_.depth_3d * sizeof(int))) return CudaResult::ERROR_MEMORY_COPY;
    if (!attach(d_valid_flags_, max_batch_size_ * sizeof(bool))) return CudaResult::ERROR_MEMORY_COPY;

    return CudaResult::SUCCESS;
}
