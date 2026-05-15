#include "HeatmapController.h"
#include "heatmapProcessor.h"
#include "ImagePublisher.h" // 用于发布图像数据
#include <stdexcept>
#include <iostream>

HeatmapController::HeatmapController(std::shared_ptr<ImagePublisher> data_publisher,
                                     const HistogramDimensions& hist_dims)
    : m_data_publisher(data_publisher),
      m_is_running(false),
      current_mode_(VisualizationMode::D2),
      current_x_field_(FIELD_Col),
      current_y_field_(FIELD_Row),
      current_z_field_(FIELD_ToT)
{
    if (!m_data_publisher) {
        throw std::runtime_error("HeatmapController requires a valid data publisher (ImagePublisher).");
    }

    m_gpu_processor = heatmapProcessor::getInstance();

    if (m_gpu_processor && !m_gpu_processor->isInitialized()) {
        CudaResult result = m_gpu_processor->initialize(7000000, hist_dims);
        if (result != CudaResult::SUCCESS) {
            std::cerr << "[ERROR] HeatmapController: heatmapProcessor initialize FAILED, disabling heatmap. result="
                      << static_cast<int>(result) << std::endl;
            m_gpu_processor.reset();
        }
    }
    
    initializeDefaultSettings();
}

HeatmapController::~HeatmapController() {}

void HeatmapController::initializeDefaultSettings() {
    if (m_gpu_processor) {
        m_gpu_processor->setVisualizationMode(current_mode_);
        m_gpu_processor->setVisualizationFields(current_x_field_, current_y_field_, current_z_field_);
    }
    std::cout << "HeatmapController initialized with default settings." << std::endl;
    publishStatus("INITIALIZED");
}

// --- 公共控制接口实现 ---

void HeatmapController::startAcquisition() {
    if(m_is_running) return;
    std::cout << "HeatmapController: Acquisition STARTED." << std::endl;
    m_is_running = true;
    publishStatus("RUNNING");
    // 可以在这里添加其他启动逻辑
}

void HeatmapController::stopAcquisition() {
    if(!m_is_running) return;
    std::cout << "HeatmapController: Acquisition STOPPED." << std::endl;
    m_is_running = false;
    publishStatus("STOPPED");
    // 可以在这里添加其他停止逻辑
}

void HeatmapController::setMode(VisualizationMode mode) {
    if (current_mode_ != mode) {
        current_mode_ = mode;
        if (m_gpu_processor) {
            m_gpu_processor->setVisualizationMode(mode);
        }
        std::cout << "HeatmapController: Mode set to " << static_cast<int>(current_mode_) << std::endl;
        reset(); // 切换模式后重置图像
        publishCurrentFields();
        publishStatus("READY");
    }
}

void HeatmapController::setAccumulationMode(AccumulationMode mode) {
    if (m_accumulation_mode == mode) return;
    m_accumulation_mode = mode;
    // 切到 CONTINUOUS 时清一下 hist，避免把切换前残留的窗口数据混进累加图
    if (mode == AccumulationMode::CONTINUOUS && m_gpu_processor) {
        m_gpu_processor->resetHistogram();
    }
    std::cout << "HeatmapController: AccumulationMode = "
              << (mode == AccumulationMode::CONTINUOUS ? "CONTINUOUS" : "PER_PUBLISH")
              << std::endl;
}

void HeatmapController::setFields(const std::string& x_field, const std::string& y_field, const std::string& z_field) {
    std::cout << "HeatmapController: Field selection change request: X=" << x_field << ", Y=" << y_field << ", Z=" << z_field << std::endl;
    if (setVisualizationFieldsInternal(x_field, y_field, z_field)) {
        publishStatus("READY");
    } else {
        publishStatus("ERROR");
    }
}

void HeatmapController::reset() {
    if (m_gpu_processor) {
        m_gpu_processor->resetHistogram();
        if (m_data_publisher) {
            m_data_publisher->updateHeatmap({}, {}); // 发布空数据以清空客户端显示
        }
        std::cout << "HeatmapController: Reset command executed." << std::endl;
    }
}

// --- 数据处理接口实现 ---

void HeatmapController::submitHeatmapTask(const ParsedData* data, size_t count, cudaStream_t stream, cudaEvent_t event) {
    std::cout << "[DEBUG submitHeatmapTask] 提交任务, count=" << count
              << ", m_is_running=" << m_is_running << std::endl;

    if (m_gpu_processor && m_is_running) { // 只在运行时处理数据
        CudaResult res = m_gpu_processor->processDataAsync(data, count, stream, event);
        if (res != CudaResult::SUCCESS) {
            std::cerr << "[ERROR submitHeatmapTask] processDataAsync failed, count=" << count
                      << ", result=" << static_cast<int>(res) << std::endl;
        }
        std::cout << "[DEBUG submitHeatmapTask] 已调用processDataAsync" << std::endl;
    } else {
        std::cout << "[DEBUG submitHeatmapTask] 跳过处理 (gpu="
                  << (m_gpu_processor ? "有效" : "空")
                  << ", running=" << m_is_running << ")" << std::endl;
    }
}

void HeatmapController::publishHeatmap(cudaStream_t host_stream) {
    std::cout << "[DEBUG publishHeatmap] 进入函数" << std::endl;

    if (!m_gpu_processor) {
        std::cout << "[DEBUG publishHeatmap] m_gpu_processor为空，退出" << std::endl;
        return;
    }
    if (!m_data_publisher) {
        std::cout << "[DEBUG publishHeatmap] m_data_publisher为空，退出" << std::endl;
        return;
    }
    if (!m_is_running) {
        std::cout << "[DEBUG publishHeatmap] m_is_running=false，退出" << std::endl;
        return;
    }

    // 【关键】AGX Orin Unified Memory：发布前将heatmapProcessor内部UM缓冲区绑定回Host，
    // 否则在 cudaMemAttachSingle 模式下 CPU 可能无法稳定读取。
    CudaResult bindRes = m_gpu_processor->attachInternalToHost(host_stream);
    if (bindRes != CudaResult::SUCCESS) {
        publishError("Failed to attach heatmap internal buffers to host.");
        return;
    }
    cudaError_t hostSyncErr = cudaStreamSynchronize(host_stream);
    if (hostSyncErr != cudaSuccess) {
        publishError(std::string("Failed to synchronize host stream: ") + cudaGetErrorString(hostSyncErr));
        return;
    }

    std::vector<int> heatmap_data;
    std::vector<int> dims;

    std::cout << "[DEBUG publishHeatmap] 调用getHistogramData..." << std::endl;
    CudaResult result = m_gpu_processor->getHistogramData(heatmap_data, dims);

    std::cout << "[DEBUG publishHeatmap] getHistogramData返回: "
              << (result == CudaResult::SUCCESS ? "SUCCESS" : "FAILED") << std::endl;
    std::cout << "[DEBUG publishHeatmap] 数据大小: " << heatmap_data.size()
              << ", 维度数: " << dims.size() << std::endl;

    if (!dims.empty()) {
        std::cout << "[DEBUG publishHeatmap] 维度值: ";
        for (int d : dims) std::cout << d << " ";
        std::cout << std::endl;
    }

    if (result == CudaResult::SUCCESS) {
        std::cout << "[DEBUG publishHeatmap] 调用updateHeatmap..." << std::endl;
        m_data_publisher->updateHeatmap(heatmap_data, dims);
        std::cout << "[DEBUG publishHeatmap] updateHeatmap完成" << std::endl;

        // PER_PUBLISH 模式：每次 publish 后清零，发的是窗口图
        // CONTINUOUS 模式：跳过清零，hist 长期累加（用户主动 reset 仍可清）
        if (m_accumulation_mode == AccumulationMode::PER_PUBLISH) {
            m_gpu_processor->markForClearNextFrame();
        }
    } else {
        publishError("Failed to get heatmap data from GPU.");
    }
}

// --- 私有方法实现 ---

bool HeatmapController::setVisualizationFieldsInternal(const std::string& x_field, const std::string& y_field, const std::string& z_field) {
    FieldID x_id = current_x_field_, y_id = current_y_field_, z_id = current_z_field_;
    bool is_valid = true;

    switch (current_mode_) {
        case VisualizationMode::D1:
            is_valid = field_mapper_.isVisualizableField(x_field);
            if (is_valid) x_id = field_mapper_.getFieldID(x_field);
            break;
        case VisualizationMode::D2:
            is_valid = field_mapper_.isVisualizableField(x_field) && field_mapper_.isVisualizableField(y_field);
            if (is_valid) {
                x_id = field_mapper_.getFieldID(x_field);
                y_id = field_mapper_.getFieldID(y_field);
            }
            break;
        case VisualizationMode::D3:
            is_valid = field_mapper_.isVisualizableField(x_field) && field_mapper_.isVisualizableField(y_field) && field_mapper_.isVisualizableField(z_field);
            if (is_valid) {
                x_id = field_mapper_.getFieldID(x_field);
                y_id = field_mapper_.getFieldID(y_field);
                z_id = field_mapper_.getFieldID(z_field);
            }
            break;
    }

    if (!is_valid) {
        publishError("Invalid field selection for the current visualization mode.");
        return false;
    }

    current_x_field_ = x_id;
    current_y_field_ = y_id;
    current_z_field_ = z_id;

    if (m_gpu_processor) {
        m_gpu_processor->setVisualizationFields(current_x_field_, current_y_field_, current_z_field_);
    }

    publishCurrentFields();
    reset();
    return true;
}

// --- 状态发布等辅助方法 ---

std::vector<std::string> HeatmapController::getAvailableFields() const {
    return field_mapper_.getVisualizableFields();
}

void HeatmapController::getVisualizationFields(std::string& x, std::string& y, std::string& z) const {
    x = field_mapper_.getFieldName(current_x_field_);
    y = field_mapper_.getFieldName(current_y_field_);
    z = field_mapper_.getFieldName(current_z_field_);
}

void HeatmapController::publishStatus(const std::string& status) {
    // 未来: 这个函数会把状态传递给 StatusPublisher 类
    std::cout << "[STATUS] HeatmapController status: " << status << std::endl;
}

void HeatmapController::publishError(const std::string& error_msg) {
    // 未来: 这个函数会把错误传递给 StatusPublisher 类
    std::cerr << "[ERROR] HeatmapController error: " << error_msg << std::endl;
}

void HeatmapController::publishCurrentFields() {
    // 未来: 这个函数会把当前字段信息传递给 StatusPublisher 类
    std::string x, y, z;
    getVisualizationFields(x, y, z);
    std::cout << "[INFO] Current fields: X=" << x << ", Y=" << y << ", Z=" << z << std::endl;
}
