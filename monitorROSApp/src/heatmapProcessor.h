#ifndef CUDA_HEATMAP_PROCESSOR_H
#define CUDA_HEATMAP_PROCESSOR_H

#include <memory>
#include <mutex>
#include <vector>
#include <cuda_runtime.h>
#include "shared_field_defs.h"
#include "VisualizationTypes.h"
#include "GlobalGpuHashTable.h" // [修改] 包含新的哈希表类头文件

enum class CudaResult {
    SUCCESS,
    ERROR_NOT_INITIALIZED,
    ERROR_MEMORY_ALLOCATION,
    ERROR_KERNEL_EXECUTION,
    ERROR_MEMORY_COPY,
    ERROR_INVALID_ARGUMENT
};

class heatmapProcessor {
public:
    static std::shared_ptr<heatmapProcessor> getInstance();
    ~heatmapProcessor();
    
    heatmapProcessor(const heatmapProcessor&) = delete;
    void operator=(const heatmapProcessor&) = delete;

    CudaResult initialize(size_t max_batch_size);
    bool isInitialized() const;
    void setVisualizationMode(VisualizationMode mode);
    void setVisualizationFields(FieldID x_field, FieldID y_field, FieldID z_field);

    CudaResult processDataAsync(const ParsedData* pData_pinned_host, size_t num_elements, 
                                cudaStream_t stream, cudaEvent_t completion_event);
    
    CudaResult resetHistogram();
    CudaResult getHistogramData(std::vector<double>& cpu_data, std::vector<int>& dims);

    // Unified Memory binding helpers (AGX Orin: avoid CPU/GPU concurrent access)
    CudaResult attachInternalToStream(cudaStream_t stream, unsigned int mode = cudaMemAttachSingle);
    CudaResult attachInternalToHost(cudaStream_t stream);

    // ⚠️ 维度常量（关键：GlobalGpuHashTable.cu 中的 __constant__ 定义必须与此处保持一致！）
    // 任何修改都必须同步更新两个文件，否则会导致内存越界和数据错误
    static constexpr int HISTOGRAM_BINS_1D = 4096;
    static constexpr int HISTOGRAM_ROWS_2D = 512;
    static constexpr int HISTOGRAM_COLS_2D = 450;
    static constexpr int HISTOGRAM_ROWS_3D = 128;
    static constexpr int HISTOGRAM_COLS_3D = 128;
    static constexpr int HISTOGRAM_DEPTH_3D = 64;

private:
    heatmapProcessor();

    CudaResult allocateDeviceMemory();
    void freeDeviceMemory();
    CudaResult attachInternalToStreamUnlocked(cudaStream_t stream, unsigned int mode);
    CudaResult attachInternalToHostUnlocked(cudaStream_t stream);

    // 单例和锁
    inline static std::shared_ptr<heatmapProcessor> instance_;
    inline static std::mutex instance_mutex_;
    mutable std::mutex processing_mutex_;

    // 模式与字段选择
    VisualizationMode current_mode_ = VisualizationMode::D2;
    FieldID current_x_field_ = FIELD_Col;
    FieldID current_y_field_ = FIELD_Row;
    FieldID current_z_field_ = FIELD_ToT;

    // 
    // [新增] 拥有一个 GlobalGpuHashTable 对象实例
    std::unique_ptr<GlobalGpuHashTable> m_hash_table;

    // 最终的有序直方图结果 (保持不变)
    int* d_histogram_1d_{nullptr};
    int* d_histogram_2d_{nullptr};
    int* d_histogram_3d_{nullptr};
    
    // 工作区内存
    bool* d_valid_flags_{nullptr};
    size_t max_batch_size_{0};
    bool   initialized_{false};

    static constexpr int THREADS_PER_BLOCK = 256;

    // 不加锁的内部辅助函数，供已持锁的代码路径复用
    CudaResult resetHistogramUnlocked();
};

#endif // CUDA_HEATMAP_PROCESSOR_H
