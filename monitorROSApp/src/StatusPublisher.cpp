#include "StatusPublisher.h"
#include "rosMonitor.h"
#include "HeatmapController.h"
#include <iostream>
#include <stdexcept>

// 引入 rapidjson 用于构建JSON
#include "rapidjson/document.h"
#include "rapidjson/writer.h"
#include "rapidjson/stringbuffer.h"

StatusPublisher::StatusPublisher(
    epics::pvDatabase::PVRecordPtr status_record,
    rosMonitor* p_ros_monitor,
    std::shared_ptr<HeatmapController> p_heatmap_controller,
    double update_rate_hz)
: m_status_record(status_record),
  m_ros_monitor(p_ros_monitor),
  m_heatmap_controller(p_heatmap_controller),
  m_is_running(false)
{
    if (update_rate_hz <= 0) {
        m_update_interval_sec = 1.0;
    } else {
        m_update_interval_sec = 1.0 / update_rate_hz;
    }

    if (!m_status_record) {
        throw std::invalid_argument("StatusPublisher: status_record cannot be null.");
    }
    if (!m_ros_monitor) {
        throw std::invalid_argument("StatusPublisher: rosMonitor pointer cannot be null.");
    }
}

StatusPublisher::~StatusPublisher() {
    stop();
}

void StatusPublisher::start() {
    if (m_is_running) return;

    m_is_running = true;
    m_thread = std::make_unique<epicsThread>(
        *this,
        "statusPubThread", // 线程名
        epicsThreadGetStackSize(epicsThreadStackMedium),
        epicsThreadPriorityMedium
    );
    m_thread->start();
    std::cout << "StatusPublisher thread started." << std::endl;
}

void StatusPublisher::stop() {
    m_is_running = false;
    if (m_thread && m_thread->isOk()) {
        m_thread->exitWait();
    }
}

// 静态入口，调用对象的 run 方法
void StatusPublisher::threadEntryPoint(void* arg) {
    StatusPublisher* publisher = static_cast<StatusPublisher*>(arg);
    if (publisher) {
        publisher->run();
    }
}

void StatusPublisher::run() {
    while (m_is_running) {
        epicsThreadSleep(m_update_interval_sec);

        // 使用 rapidjson 构建 JSON 对象
        rapidjson::Document doc;
        doc.SetObject();
        rapidjson::Document::AllocatorType& allocator = doc.GetAllocator();

        // 1. 收集系统状态
        rapidjson::Value system_status(rapidjson::kObjectType);
        // 假设 rosMonitor 提供了获取状态的方法
        // system_status.AddMember("status", rapidjson::Value(m_ros_monitor->getStatusString().c_str(), allocator), allocator);
        // system_status.AddMember("uptime", m_ros_monitor->getUptime(), allocator);
        system_status.AddMember("status", "running", allocator); // 示例
        system_status.AddMember("uptime", 12345, allocator);     // 示例
        doc.AddMember("system", system_status, allocator);

        // 2. 收集数据处理状态
        rapidjson::Value data_status(rapidjson::kObjectType);
        // 假设 rosMonitor 能访问到 DataDispatcher 并获取统计信息
        // data_status.AddMember("event_count", m_ros_monitor->getEventCount(), allocator);
        // data_status.AddMember("data_rate", m_ros_monitor->getDataRate(), allocator);
        data_status.AddMember("event_count", 10000, allocator); // 示例
        data_status.AddMember("data_rate", 50.5, allocator);   // 示例
        doc.AddMember("data", data_status, allocator);
        
        // 3. 收集设备状态
        rapidjson::Value device_status(rapidjson::kObjectType);
        // device_status.AddMember("temperature", m_ros_monitor->getTemperature(), allocator);
        device_status.AddMember("temperature", 35.5, allocator); // 示例
        doc.AddMember("devices", device_status, allocator);

        // 将JSON对象转换为字符串
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        doc.Accept(writer);
        std::string json_string = buffer.GetString();
        
        // 4. 更新PV
        m_status_record->lock();
        try {
            m_status_record->beginGroupPut();
            // 假设状态PV是一个NTScalar(string)
            epics::pvData::PVStringPtr pvValue = m_status_record->getPVStructure()->getSubField<epics::pvData::PVString>("value");
            if(pvValue) {
                pvValue->put(json_string);
            }
            m_status_record->endGroupPut();
        } catch (const std::exception& e) {
            std::cerr << "Exception in StatusPublisher::run: " << e.what() << std::endl;
        }
        m_status_record->unlock();
    }
}