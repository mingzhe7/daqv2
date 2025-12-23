/**
 * @file DimensionManager.h
 * @brief 多维度可视化管理器 - 支持客户端动态维度选择和分布式绘图
 */

#ifndef DIMENSION_MANAGER_H
#define DIMENSION_MANAGER_H

#include "shared_field_defs.h"
#include "ParsedData.h"
#include "SharedMemoryHashTable.hpp"
#include <vector>
#include <array>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <string>

/**
 * 维度配置结构
 */
struct DimensionConfig {
    FieldID field;           // 字段ID
    float min_value;         // 最小值
    float max_value;         // 最大值
    int bins;               // 分bin数量
    std::string name;       // 维度名称
    
    DimensionConfig() : field(FIELD_Col), min_value(0.0f), max_value(1.0f), bins(100), name("") {}
    
    DimensionConfig(FieldID f, float min_val, float max_val, int bin_count, const std::string& dim_name)
        : field(f), min_value(min_val), max_value(max_val), bins(bin_count), name(dim_name) {}
};

/**
 * 多维度绘图请求
 */
struct VisualizationRequest {
    std::vector<DimensionConfig> dimensions;    // 选择的维度配置
    VisualizationMode mode;                    // 可视化模式：D1/D2/D3
    float threshold;                           // 数据阈值
    bool use_log_scale;                       // 是否使用对数尺度
    
    VisualizationRequest() 
        : mode(VisualizationMode::D2)
        , threshold(0.0f)
        , use_log_scale(false) {}
    
    // 验证请求有效性
    bool isValid() const {
        size_t dim_count = dimensions.size();
        
        // 检查维度数量与模式匹配
        switch (mode) {
            case VisualizationMode::D1:
                return dim_count == 1;
            case VisualizationMode::D2:
                return dim_count == 2;
            case VisualizationMode::D3:
                return dim_count == 3;
            default:
                return false;
        }
    }
    
    // 自动推断可视化模式
    VisualizationMode inferMode() const {
        switch (dimensions.size()) {
            case 1: return VisualizationMode::D1;
            case 2: return VisualizationMode::D2;
            case 3: return VisualizationMode::D3;
            default: return VisualizationMode::D2;
        }
    }
    
    // 获取维度组合的唯一标识
    std::string getDimensionKey() const {
        std::string key = "D" + std::to_string(static_cast<int>(mode)) + "_";
        for (const auto& dim : dimensions) {
            key += std::to_string(static_cast<int>(dim.field)) + "_";
        }
        return key;
    }
};

/**
 * Block处理结果
 */
struct BlockResult {
    int block_id;
    size_t processed_events;
    std::vector<std::pair<uint64_t, float>> data_points;  // key-value对
    
    BlockResult() : block_id(-1), processed_events(0) {}
};

/**
 * GPU内核配置
 */
struct KernelConfig {
    static constexpr int HASH_TABLE_SIZE = 1024;
    static constexpr uint64_t EMPTY_KEY = UINT64_MAX;
    static constexpr int MAX_BLOCKS = 256;
    static constexpr int THREADS_PER_BLOCK = 256;
    
    using HashTableType = SharedMemoryHashTable<uint64_t, float, HASH_TABLE_SIZE, EMPTY_KEY>;
};

/**
 * 多维度可视化管理器
 */
class DimensionManager {
public:
    /**
     * 客户端连接状态
     */
    struct ClientConnection {
        std::string client_id;
        VisualizationRequest current_request;
        bool active;
        std::chrono::system_clock::time_point last_update;
    };

    /**
     * 处理统计信息
     */
    struct ProcessingStats {
        uint64_t total_events_processed = 0;
        uint64_t total_blocks_executed = 0;
        double avg_processing_time_ms = 0.0;
        std::unordered_map<std::string, size_t> dimension_usage_count;
    };

public:
    explicit DimensionManager();
    ~DimensionManager();

    // 客户端管理
    bool registerClient(const std::string& client_id);
    bool unregisterClient(const std::string& client_id);
    bool updateClientRequest(const std::string& client_id, const VisualizationRequest& request);
    
    // 维度配置
    bool setDimensionConfig(const std::string& dimension_name, const DimensionConfig& config);
    DimensionConfig getDimensionConfig(const std::string& dimension_name) const;
    std::vector<std::string> getAvailableDimensions() const;
    
    // 数据处理
    bool processEvents(const std::vector<ParsedData>& events);
    bool processEventsDistributed(const ParsedData* events, size_t event_count);
    
    // 结果获取
    std::vector<float> getVisualizationData(const std::string& client_id, 
                                          std::vector<int>& dimensions_out) const;
    bool getVisualizationMatrix(const std::string& client_id, 
                               std::vector<float>& matrix_data,
                               std::vector<int>& matrix_dimensions) const;
    
    // 性能监控
    ProcessingStats getProcessingStats() const;
    void resetStats();
    
    // GPU内存管理
    bool initializeGpuMemory();
    void cleanupGpuMemory();
    
    // 调试功能
    void printClientStatus() const;
    void printDimensionConfigs() const;

private:
    // 数据成员
    std::unordered_map<std::string, ClientConnection> clients_;
    std::unordered_map<std::string, DimensionConfig> dimension_configs_;
    mutable std::mutex clients_mutex_;
    mutable std::mutex configs_mutex_;
    
    // GPU内存
    ParsedData* d_events_;
    float* d_results_;
    BlockResult* d_block_results_;
    size_t max_events_;
    size_t max_results_;
    
    // 性能统计
    ProcessingStats stats_;
    mutable std::mutex stats_mutex_;
    
    // 私有方法
    bool validateDimensionCombination(const std::vector<DimensionConfig>& dimensions) const;
    uint64_t encodeMultiDimensionalKey(const std::vector<float>& values, 
                                      const std::vector<DimensionConfig>& dimensions) const;
    std::vector<float> decodeMultiDimensionalKey(uint64_t encoded_key,
                                               const std::vector<DimensionConfig>& dimensions) const;
    
    void launchDistributedKernel(const ParsedData* events, size_t event_count,
                                const VisualizationRequest& request);
    void collectBlockResults(const VisualizationRequest& request, 
                           std::vector<float>& output_data,
                           std::vector<int>& output_dimensions) const;
    
    // GPU辅助函数
    bool allocateGpuMemory();
    void freeGpuMemory();
    
    // 默认配置
    void initializeDefaultConfigs();
};

/**
 * GPU内核函数声明
 */
extern "C" {
    // 分布式多维度处理内核
    void launchMultiDimensionalKernel(const ParsedData* events, size_t event_count,
                                     const DimensionConfig* dimensions, int num_dimensions,
                                     float* results, BlockResult* block_results,
                                     int grid_size, int block_size);
    
    // Block结果合并内核  
    void launchResultMergeKernel(const BlockResult* block_results, int num_blocks,
                                float* merged_results, int* result_dimensions);
}

#endif // DIMENSION_MANAGER_H