#include "CommandHandler.h"
#include "rosMonitor.h" // 包含rosMonitor的完整定义以调用其方法
#include <iostream>

// 引入 rapidjson 的头文件
#include "rapidjson/document.h"
#include "rapidjson/error/en.h"

namespace epics { namespace pvData {
    using std::tr1::static_pointer_cast;
    using namespace epics::pvData;
}}

// --- 工厂方法和构造函数 ---

CommandHandlerPtr CommandHandler::create(
    std::string const & recordName, 
    rosMonitor* p_ros_monitor)
{
    using namespace epics::pvData;
    
    // 创建一个NTScalar结构，其值为一个字符串，用于接收命令
    PVStructurePtr pvStructure = getPVDataCreate()->createPVStructure(
        createStructure("epics:nt/NTScalar:1.0", {{"value", pvString}})
    );
    
    CommandHandlerPtr pvRecord(new CommandHandler(recordName, pvStructure, p_ros_monitor));

    if (!pvRecord->init()) {
        pvRecord.reset();
    }
    return pvRecord;
}

CommandHandler::CommandHandler(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    rosMonitor* p_ros_monitor)
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_ros_monitor(p_ros_monitor)
{
    pvValue = pvStructure->getSubField<epics::pvData::PVString>("value");
}

// --- 核心处理逻辑 ---

void CommandHandler::process()
{
    std::string command_str = pvValue->get();
    
    std::cout << "CommandHandler received command: \"" << command_str << "\"" << std::endl;

    if (!m_ros_monitor) {
        std::cerr << "CommandHandler Error: rosMonitor instance is not attached." << std::endl;
        epics::pvDatabase::PVRecord::process();
        return;
    }

    // 根据TODO清单，支持的命令类型包括 "initialize", "configure", "start", "stop", "reset", "status"
    // 我们直接比较字符串来解析这些简单命令
    if (command_str == "start") {
        m_ros_monitor->start(nullptr, nullptr);
        std::cout << "Executed rosMonitor->start()" << std::endl;
    } else if (command_str == "stop") {
        m_ros_monitor->stop(nullptr, nullptr);
        std::cout << "Executed rosMonitor->stop()" << std::endl;
    } else if (command_str == "initialize") {
        m_ros_monitor->init(nullptr, nullptr);
        std::cout << "Executed rosMonitor->init()" << std::endl;
    } else if (command_str == "reset") {
        // 假设 rosMonitor 最终会有一个 reset 方法
        // m_ros_monitor->reset(nullptr, nullptr);
        std::cout << "Reset command received but is not yet implemented in rosMonitor." << std::endl;
    } else if (command_str == "status") {
        // 查询状态的职责在 StatusPublisher，CommandHandler不处理
        std::cout << "Status query received, but this should be handled by monitoring the Status PV." << std::endl;
    } else {
        // 也可以尝试解析更复杂的JSON命令，例如 configure
        // (这部分逻辑与 ConfigReceiver 更相关)
        std::cerr << "Unknown command received in CommandHandler: \"" << command_str << "\"" << std::endl;
    }
    
    // 调用基类的process()来清除isDirty标志，准备接收下一条命令
    epics::pvDatabase::PVRecord::process();
}