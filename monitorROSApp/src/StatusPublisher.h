#ifndef STATUS_PUBLISHER_H
#define STATUS_PUBLISHER_H

#include <string>
#include <memory>
#include <atomic>

#include <epicsThread.h>
#include <pv/pvDatabase.h>
#include <pv/pvData.h>

// 前向声明，以减少头文件依赖
class rosMonitor;
class HeatmapController;

/**
 * @class StatusPublisher
 * @brief 在后台线程中运行，定期收集系统状态并发布到指定的EPICS PV。
 */
class StatusPublisher {
public:
    /**
     * @brief 构造函数
     * @param status_record 指向用于发布状态的PV Record的共享指针。
     * @param p_ros_monitor 指向主应用对象，用于获取状态。
     * @param p_heatmap_controller 指向热力图控制器，用于获取其状态。
     * @param update_rate_hz 发布频率 (Hz)。
     */
    StatusPublisher(epics::pvDatabase::PVRecordPtr status_record,
                    rosMonitor* p_ros_monitor,
                    std::shared_ptr<HeatmapController> p_heatmap_controller,
                    double update_rate_hz = 1.0);

    ~StatusPublisher();

    // 禁止拷贝和赋值
    StatusPublisher(const StatusPublisher&) = delete;
    StatusPublisher& operator=(const StatusPublisher&) = delete;

    /**
     * @brief 启动后台发布线程。
     */
    void start();

    /**
     * @brief 停止后台发布线程。
     */
    void stop();

private:
    /**
     * @brief 线程主循环函数。
     */
    void run();

    /**
     * @brief 静态的线程入口函数，用于适配epicsThreadCreate。
     */
    static void threadEntryPoint(void* arg);

    // 成员变量
    epics::pvDatabase::PVRecordPtr m_status_record; // 要更新的状态PV
    rosMonitor* m_ros_monitor;
    std::shared_ptr<HeatmapController> m_heatmap_controller;

    double m_update_interval_sec; // 更新周期（秒）
    std::atomic<bool> m_is_running; // 控制线程运行的原子标志
    std::unique_ptr<epicsThread> m_thread; // EPICS线程对象
};

#endif // STATUS_PUBLISHER_H