/**
 * @file ioc_registrar.cpp
 * @brief EPICS IOC 注册文件。
 * * 负责创建、连接并向EPICS数据库注册所有应用程序的核心C++对象和PV Record。
 */
#include <iostream>
#include <memory>
#include <string>
#include <vector>

// EPICS 核心库
#include <iocsh.h>
#include <epicsExport.h>
#include <pv/pvDatabase.h>
#include <pv/standardPVField.h>

// 包含我们项目的所有核心类的头文件
#include "rosMonitor.h"
#include "EpicsPvServer.h"
#include "HeatmapController.h"
#include "HeatmapConfigHandler.h"
#include "CommandHandler.h"
#include "ConfigReceiver.h"
#include "StatusPublisher.h"


// ===================================================================
// 全局指针，用于持有核心对象的生命周期，防止其在IOC运行期间被意外释放
// ===================================================================
static std::unique_ptr<rosMonitor> g_pRosMonitor;
static HeatmapControllerPtr    g_pHeatmapController;
static EpicsPvServerPtr        g_pImageRecord;
static HeatmapConfigHandlerPtr g_pHeatmapConfigRecord;
static CommandHandlerPtr       g_pCommandRecord;
static ConfigReceiverPtr       g_pConfigRecord;
static std::unique_ptr<StatusPublisher> g_pStatusPublisher;


// ===================================================================
// iocsh 中调用的主函数
// ===================================================================

/**
 * @brief 在IOC中创建并注册所有与DAQ应用程序相关的PV和服务。
 * @param prefix PV的前缀名 (例如 "TPX4")。
 */
void registerDaqApplication(const char* prefix)
{
    if (!prefix || std::string(prefix).empty()) {
        std::cerr << "Error: A valid PV Prefix must be provided." << std::endl;
        std::cerr << "Usage: registerDaqApplication <PV_PREFIX>" << std::endl;
        return;
    }

    std::string pv_prefix(prefix);
    std::cout << "Registering DAQ Application with PV Prefix: " << pv_prefix << std::endl;

    using namespace epics::pvDatabase;
    using namespace epics::pvData;
    PVDatabasePtr master = PVDatabase::getMaster();

    try {
        // --- 1. 创建主控制对象 ---
        // 假设 rosMonitor 的构造函数可以这样调用
        g_pRosMonitor = std::make_unique<rosMonitor>("config_file.json", "rosMonitorDriver");
        std::cout << "rosMonitor instance created." << std::endl;

        // 从 rosMonitor 中获取对其他核心对象的引用/指针
        // 这需要在 rosMonitor 中添加相应的 getter 方法
        // EpicsPvServerPtr imageRecord = g_pRosMonitor->getEpicsServerPtr();
        // HeatmapControllerPtr heatmapController = g_pRosMonitor->getHeatmapControllerPtr();
        // 为简化，直接创建和连接
        
        // --- 2. 创建所有PV记录，并将它们与相应的控制器关联 ---

        // a. 数据发布通道 (TPX4:Image)
        std::string image_pv_name = pv_prefix + ":Image";
        g_pImageRecord = EpicsPvServer::create(image_pv_name);
        master->addRecord(g_pImageRecord);

        // b. 业务逻辑核心 (HeatmapController)
        g_pHeatmapController = std::make_shared<HeatmapController>(g_pImageRecord);
        
        // c. 热力图配置通道 (TPX4:Heatmap:Config)
        std::string heatmap_config_pv_name = pv_prefix + ":Heatmap:Config";
        g_pHeatmapConfigRecord = HeatmapConfigHandler::create(heatmap_config_pv_name, g_pHeatmapController);
        master->addRecord(g_pHeatmapConfigRecord);
        
        // d.  DAQ系统命令通道 (TPX4:DAQ:Control)
        std::string daq_control_pv_name = pv_prefix + ":DAQ:Control";
        g_pCommandRecord = CommandHandler::create(daq_control_pv_name, g_pRosMonitor.get());
        master->addRecord(g_pCommandRecord);
        std::cout << "Record '" << daq_control_pv_name << "' registered." << std::endl;

        // e.  硬件配置通道 (TPX4:Config)
        std::string hw_config_pv_name = pv_prefix + ":Config";
        g_pConfigRecord = ConfigReceiver::create(hw_config_pv_name, g_pRosMonitor.get());
        master->addRecord(g_pConfigRecord);
        std::cout << "Record '" << hw_config_pv_name << "' registered." << std::endl;

        // f.  状态发布通道 (TPX4:Status)
        std::string status_pv_name = pv_prefix + ":Status";
        PVStructurePtr statusStructure = getPVDataCreate()->createPVStructure(
            createStructure("epics:nt/NTScalar:1.0", {{"value", pvString}})
        );
        PVRecordPtr statusRecord = PVRecord::create(status_pv_name, statusStructure);
        master->addRecord(statusRecord);
        g_pStatusPublisher = std::make_unique<StatusPublisher>(statusRecord, g_pRosMonitor.get(), g_pHeatmapController);
        g_pStatusPublisher->start(); // 启动后台发布线程
        std::cout << "Record '" << status_pv_name << "' registered and publisher started." << std::endl;

        // g.  可用字段发布通道 (TPX4:AvailableFields)
        std::string fields_pv_name = pv_prefix + ":AvailableFields";
        PVStructurePtr fieldsStructure = getPVDataCreate()->createPVStructure(
            createStructure("epics:nt/NTScalarArray:1.0", {{"value", pvStringArray}})
        );
        PVRecordPtr fieldsRecord = PVRecord::create(fields_pv_name, fieldsStructure);
        master->addRecord(fieldsRecord);
        std::vector<std::string> available_fields = g_pHeatmapController->getAvailableFields();
        fieldsRecord->lock();
        fieldsRecord->getPVStructure()->getSubFieldT<PVStringArray>("value")->replace(
            PVStringArray::svector(available_fields.begin(), available_fields.end())
        );
        fieldsRecord->process();
        fieldsRecord->unlock();
        std::cout << "Record '" << fields_pv_name << "' registered and populated." << std::endl;

        std::cout << "All DAQ Application PVs and controllers have been successfully registered." << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "FATAL ERROR during DAQ Application registration: " << e.what() << std::endl;
    }
}

// ===================================================================
// EPICS iocsh 注册样板代码
// ===================================================================
static const iocshArg registerArg0 = { "PV Prefix", iocshArgString };
static const iocshArg * const registerArgs[] = {&registerArg0};
static const iocshFuncDef registerAppFuncDef = {"registerDaqApplication", 1, registerArgs};

static void callRegisterApp(const iocshArgBuf *args) {
    registerDaqApplication(args[0].sval);
}

static void appRegistrar(void) {
    iocshRegister(&registerAppFuncDef, callRegisterApp);
}

epicsExportRegistrar(appRegistrar);