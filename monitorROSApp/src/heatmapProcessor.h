#ifndef CUDA_HEATMAP_PROCESSOR_H
#define CUDA_HEATMAP_PROCESSOR_H

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <cuda_runtime.h>
#include "shared_field_defs.h"
#include "VisualizationTypes.h"
#include "GlobalGpuHashTable.h"
#include "DirectHistogram.h"

/// 聚合器选择：hashtable（当前实现）或 direct（warp-merge + atomicAdd）
enum class AggregatorType {
    HASHTABLE,
    DIRECT
};

enum class CudaResult {
    SUCCESS,
    ERROR_NOT_INITIALIZED,
    ERROR_MEMORY_ALLOCATION,
    ERROR_KERNEL_EXECUTION,
    ERROR_MEMORY_COPY,
    ERROR_INVALID_ARGUMENT
};

/// 最大支持的芯片数量
static constexpr int MAX_CHIPS = 8;

/**
 * @brief 直方图维度配置结构体
 * 通过 config.json 的 "Histogram" 段加载，支持运行时配置。
 *
 * 芯片布局通过 chip_offset_row/col 数组定义每个 TPX4_ID 对应的全局像素偏移。
 * rows_2d/cols_2d 由 layout 自动计算为全局图像尺寸。
 */
struct HistogramDimensions {
    int bins_1d  = 4096;
    int rows_2d  = 512;       // 全局图像行数（= grid_rows × chip_rows）
    int cols_2d  = 450;       // 全局图像列数（= grid_cols × chip_cols）
    int rows_3d  = 128;
    int cols_3d  = 128;
    int depth_3d = 64;

    // 芯片布局
    int chip_rows = 512;      // 单芯片行数
    int chip_cols = 450;      // 单芯片列数
    int num_chips = 1;        // 芯片总数
    int chip_offset_row[MAX_CHIPS] = {0};  // 每个 TPX4_ID 的行偏移
    int chip_offset_col[MAX_CHIPS] = {0};  // 每个 TPX4_ID 的列偏移
};

/**
 * @brief 将维度配置和芯片偏移同步到 GPU __constant__ 内存（聚合 kernel 用）
 */
void syncHistogramDimensionsToGpu(const HistogramDimensions& dims);

/**
 * @brief 将芯片布局同步到 eventBuilder kernel 的 __constant__ 内存（POS 计算用）
 */
void syncChipLayoutToEventBuilder(const HistogramDimensions& dims);

class heatmapProcessor {
public:
    static std::shared_ptr<heatmapProcessor> getInstance();
    ~heatmapProcessor();

    heatmapProcessor(const heatmapProcessor&) = delete;
    void operator=(const heatmapProcessor&) = delete;

    /**
     * @brief 初始化处理器
     * @param max_batch_size 每批次最大 ParsedData 数量
     * @param dims 直方图维度配置（从 config.json 加载）
     */
    CudaResult initialize(size_t max_batch_size, const HistogramDimensions& dims = HistogramDimensions{});
    bool isInitialized() const;
    void setVisualizationMode(VisualizationMode mode);
    void setVisualizationFields(FieldID x_field, FieldID y_field, FieldID z_field);

    /// 聚合器切换（须在 initialize 前或处理空闲时调用）
    void setAggregatorType(AggregatorType type);
    AggregatorType getAggregatorType() const { return aggregator_type_; }

    /// 由 publish 端调用：通知聚合器"下一帧 aggregate 开头清零当前 mode 的 histogram"。
    /// 这样两次 publish 之间所有 aggregate 累加为时间窗口图。
    void markForClearNextFrame() { m_should_clear_.store(true, std::memory_order_release); }

    CudaResult processDataAsync(const ParsedData* pData_pinned_host, size_t num_elements,
                                cudaStream_t stream, cudaEvent_t completion_event);

    CudaResult resetHistogram();
    CudaResult getHistogramData(std::vector<double>& cpu_data, std::vector<int>& dims);

    // Unified Memory binding helpers (AGX Orin)
    CudaResult attachInternalToStream(cudaStream_t stream, unsigned int mode = cudaMemAttachSingle);
    CudaResult attachInternalToHost(cudaStream_t stream);

    // 获取当前维度配置
    const HistogramDimensions& getDimensions() const { return dims_; }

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

    // 运行时维度配置（取代原来的 static constexpr）
    HistogramDimensions dims_;

    // 模式与字段选择
    VisualizationMode current_mode_ = VisualizationMode::D2;
    FieldID current_x_field_ = FIELD_Col;
    FieldID current_y_field_ = FIELD_Row;
    FieldID current_z_field_ = FIELD_ToT;

    std::unique_ptr<GlobalGpuHashTable> m_hash_table;
    std::unique_ptr<DirectHistogram>    m_direct_hist;

    AggregatorType aggregator_type_ = AggregatorType::HASHTABLE;

    // 发布端→聚合端的"清零请求"信号。publish 读完 hist 后 set true，
    // 下一帧 aggregate 开头若看到 true 则 memset 当前 mode hist 并清掉 flag。
    std::atomic<bool> m_should_clear_{false};

    // 每帧聚合耗时诊断（cudaEvent 测量，每 N 帧打印一次）
    cudaEvent_t m_agg_start_event_{nullptr};
    cudaEvent_t m_agg_end_event_{nullptr};
    uint64_t    m_frame_count_{0};
    double      m_agg_time_acc_ms_{0.0};
    double      m_agg_time_max_ms_{0.0};
    uint64_t    m_agg_time_samples_{0};

    // 最终的有序直方图结果
    int* d_histogram_1d_{nullptr};
    int* d_histogram_2d_{nullptr};
    int* d_histogram_3d_{nullptr};

    // 工作区内存
    bool* d_valid_flags_{nullptr};
    size_t max_batch_size_{0};
    bool   initialized_{false};

    static constexpr int THREADS_PER_BLOCK = 256;

    CudaResult resetHistogramUnlocked();
};

#endif // CUDA_HEATMAP_PROCESSOR_H
