#ifndef HEATMAP_CONTROLLER_H
#define HEATMAP_CONTROLLER_H

#include "VisualizationTypes.h"
#include "ImagePublisher.h"
#include "heatmapProcessor.h"
#include "FieldMapper.h"
#include "shared_field_defs.h"
#include <string>
#include <vector>
#include <memory>

/**
 * 直方图累加策略：
 *   PER_PUBLISH —— 每次 publish 完成后清零 hist，发出去的是"两次 publish 之间窗口图"
 *                  （连续高速数据流场景默认值，保留原始行为）
 *   CONTINUOUS —— 不自动清零，长期累加；用户主动 reset() 仍可清零
 *                  （脉冲/低频/触发式实验场景，希望看历史累积图）
 */
enum class AccumulationMode {
    PER_PUBLISH,
    CONTINUOUS,
};

/**
 * @class HeatmapController
 * @brief 协调热力图数据处理的核心业务逻辑类。
 *
 * 它接收来自ConfigParser的指令，
 * 控制GPU处理器（heatmapProcessor），并将最终数据交给发布器（ImagePublisher）。
 */
class HeatmapController {
public:
    /**
     * @brief 构造函数
     * @param data_publisher 指向用于发布NDArray数据的ImagePublisher实例的共享指针。
     * @param hist_dims 直方图维度配置（从 config.json 加载）
     */
    HeatmapController(std::shared_ptr<ImagePublisher> data_publisher,
                      const HistogramDimensions& hist_dims = HistogramDimensions{});
    
    /**
     * @brief 析构函数。
     */
    ~HeatmapController();

    // 禁止拷贝和赋值
    HeatmapController(const HeatmapController&) = delete;
    HeatmapController& operator=(const HeatmapController&) = delete;

    // --- 公共控制接口 (供 CommandHandler, ConfigReceiver 等调用) ---
    void startAcquisition();
    void stopAcquisition();
    void setMode(VisualizationMode mode);
    void setFields(const std::string& x_field, const std::string& y_field, const std::string& z_field);
    void setAccumulationMode(AccumulationMode mode);
    AccumulationMode getAccumulationMode() const { return m_accumulation_mode; }
    void reset();

    // --- 数据处理接口 (供 DataDispatcher 调用) ---
    void submitHeatmapTask(const ParsedData* data, size_t count, cudaStream_t stream, cudaEvent_t event);
    void publishHeatmap(cudaStream_t host_stream);
    // 获取可用字段列表
    std::vector<std::string> getAvailableFields() const;

private:
    // 内部方法，用于设置和验证字段
    bool setVisualizationFieldsInternal(const std::string& x, const std::string& y, const std::string& z);
    void initializeDefaultSettings();

    // 状态发布方法 (未来将由 StatusPublisher 调用)
    void publishStatus(const std::string& status);
    void publishError(const std::string& error_msg);
    void publishCurrentFields();
    void getVisualizationFields(std::string& x, std::string& y, std::string& z) const;

    // 成员变量
    std::shared_ptr<ImagePublisher> m_data_publisher; // 图像数据发布器
    std::shared_ptr<heatmapProcessor> m_gpu_processor;
    FieldMapper field_mapper_;
    
    bool m_is_running; // 控制采集是否正在运行
    AccumulationMode m_accumulation_mode = AccumulationMode::PER_PUBLISH;

    // 模式与字段状态
    VisualizationMode current_mode_;
    FieldID current_x_field_;
    FieldID current_y_field_;
    FieldID current_z_field_;
};

// 为方便使用，定义一个类型别名
typedef std::shared_ptr<HeatmapController> HeatmapControllerPtr;

#endif // HEATMAP_CONTROLLER_H
