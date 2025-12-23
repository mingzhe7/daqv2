#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

#include <string>
#include <memory>
#include <pv/pvDatabase.h>
#include <pv/pvData.h>
#include <pv/standardPVField.h>

// 前向声明主应用类，以避免在头文件中包含其完整定义
class rosMonitor;

/**
 * @class CommandHandler
 * @brief 监听 TPX4:DAQ:Control PV，解析命令并分发给 rosMonitor。
 */
class CommandHandler : public epics::pvDatabase::PVRecord, public std::tr1::enable_shared_from_this<CommandHandler>
{
public:
    /**
     * @brief 工厂方法，创建此EPICS记录。
     * @param recordName PV的全名 (e.g., "TPX4:DAQ:Control")
     * @param p_ros_monitor 指向主控制对象 rosMonitor 的指针
     * @return 一个指向新创建记录的共享指针
     */
    static std::tr1::shared_ptr<CommandHandler> create(
        std::string const & recordName, 
        rosMonitor* p_ros_monitor);
    
    virtual ~CommandHandler() {}

    // EPICS框架调用的标准接口
    virtual void process();
    virtual bool init() { return true; }
    virtual void destroy() {}

private:
    CommandHandler(std::string const & recordName,
                   epics::pvData::PVStructurePtr const & pvStructure,
                   rosMonitor* p_ros_monitor);

    // 指向要控制的目标主应用对象
    rosMonitor* m_ros_monitor;
    
    // 指向PV内部数据结构的指针
    epics::pvData::PVStringPtr pvValue;
};

typedef std::tr1::shared_ptr<CommandHandler> CommandHandlerPtr;

#endif // COMMAND_HANDLER_H