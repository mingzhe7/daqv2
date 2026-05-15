/**
 * @file ioc_registrar.cpp
 * @brief EPICS IOC 注册文件（新架构 - 使用 ConfigParser 替代三个独立类）
 * 
 * 架构层次：
 * ┌──────────────────────┐
 * │  EPICS Client (GUI)  │
 * └──────────┬───────────┘
 *            │ PV 协议
 *            ↓
 * ┌──────────────────────┐
 * │  ConfigParser        │  ← 控制接口层（对外）
 * │  - Request/Response  │
 * │  - MonitorStream     │
 * └──────────┬───────────┘
 *            │ deviceCtrl()
 *            ↓
 * ┌──────────────────────┐
 * │  rosMonitor          │  ← 业务逻辑层（核心）
 * │  - 状态机管理        │
 * │  - 硬件控制          │
 * └──────────┬───────────┘
 *            │
 *    ┌───────┼───────┐
 *    ↓       ↓       ↓
 *  DMA    RBCP    Packer   ← 硬件驱动层
 * 
 * ConfigParser 整合了：CommandHandler + ConfigReceiver + StatusPublisher
 * ConfigParser 将命令转发给 rosMonitor 执行
 */
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <sstream>
#include <fstream>

// EPICS 核心库
#include <iocsh.h>
#include <epicsExport.h>
#include <pv/pvDatabase.h>
#include <pv/standardPVField.h>
#include <pv/ntndarray.h>

// rapidjson（用于解析 config.json 中的 Histogram 维度配置）
#include <rapidjson/document.h>

// 包含项目核心类的头文件
#include "rosMonitor.h"
#include "ImagePublisher.h"
#include "HeatmapController.h"
#include "HeatmapConfigHandler.h"
#include "heatmapProcessor.h"
#include "AvailableFieldsPublisher.h"
#include "ConfigParser.h"

// 声明获取已存在的 rosDevice 实例的函数
extern "C" rosDevice* getRosDeviceInstance();

// ===================================================================
// 全局指针，用于持有核心对象的生命周期
// ===================================================================
// 全局指针，用于持有核心对象的生命周期
// ===================================================================
// 注意：rosMonitor 实例由 monitorROSRegister.cpp 中的 monitorROSConfigure 创建和管理
// 我们通过 getRosDeviceInstance() 获取已存在的实例，不在此处创建
static HeatmapControllerPtr    g_pHeatmapController;
static ImagePublisherPtr       g_pImageRecord;
// static HeatmapConfigHandlerPtr g_pHeatmapConfigRecord;  // [已废弃] 功能已整合到 ConfigParser

// 去掉 static 以便 test_configparser.cpp 可以访问
ConfigParserPtr         g_pConfigParser;  

namespace {

std::string joinPath(const std::string& base, const std::string& child) {
    if (base.empty()) {
        return child;
    }
    if (base.back() == '/') {
        return base + child;
    }
    return base + "/" + child;
}

std::string getTopPath() {
    const char* top = std::getenv("TOP");
    if (top && *top) {
        return std::string(top);
    }
    return ".";
}

std::string getSrcDirectory() {
    static const std::string srcDir = joinPath(joinPath(getTopPath(), "monitorROSApp"), "src");
    return srcDir;
}

std::string getSrcFilePath(const std::string& filename) {
    return joinPath(getSrcDirectory(), filename);
}

} // namespace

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
    std::cout << "========================================" << std::endl;
    std::cout << "Registering DAQ Application" << std::endl;
    std::cout << "PV Prefix: " << pv_prefix << std::endl;
    std::cout << "========================================" << std::endl;

    using namespace epics::pvDatabase;
    using namespace epics::pvData;
    PVDatabasePtr master = PVDatabase::getMaster();

    try {
        // ================================================================
        // 步骤 1: 获取已存在的 rosMonitor 实例
        // ================================================================
        std::cout << "[1/5] Getting existing rosMonitor instance..." << std::endl;
        rosDevice* pRosDevice = getRosDeviceInstance();
        if (!pRosDevice) {
            throw std::runtime_error("rosMonitor instance not found! Make sure monitorROSConfigure was called first.");
        }
        
        // 将 rosDevice* 转换为 rosMonitor*（rosMonitor 继承自 rosDevice）
        rosMonitor* pRosMonitor = dynamic_cast<rosMonitor*>(pRosDevice);
        if (!pRosMonitor) {
            throw std::runtime_error("Failed to cast rosDevice to rosMonitor!");
        }
        
        std::cout << "      ✓ Using existing rosMonitor instance (created by monitorROSConfigure)." << std::endl;

        // ================================================================
        // 步骤 2: 创建数据发布通道 (TPX4:Image) + 验证
        // ================================================================
        std::cout << "[2/5] Creating Image Publisher PV..." << std::endl;
        std::string image_pv_name = pv_prefix + ":Image";

        // 直接创建ImagePublisher实例（它继承自PVRecord并内部创建NTNDArray结构）
        g_pImageRecord = ImagePublisher::create(image_pv_name);
        if (!g_pImageRecord) {
            throw std::runtime_error("Failed to create ImagePublisher instance");
        }
        std::cout << "      ✓ ImagePublisher instance created." << std::endl;

        // 验证 PVStructure
        auto imagePVS = g_pImageRecord->getPVStructure();
        if (!imagePVS) {
            std::cerr << "ERROR: Image PVStructure is NULL!" << std::endl;
            throw std::runtime_error("Image PVStructure is null");
        }

        std::cout << "      → PVStructure validated: " << imagePVS.get() << std::endl;
        std::cout << "      → Reference count: " << imagePVS.use_count() << std::endl;

        // 注册ImagePublisher到PVDatabase（关键！）
        bool added = master->addRecord(g_pImageRecord);
        if (!added) {
            std::cerr << "WARNING: Failed to add Image PV (may already exist)" << std::endl;
        }
        std::cout << "      ✓ PV '" << image_pv_name << "' registered to PVDatabase." << std::endl;

        // ================================================================
        // 步骤 3: 从 config.json 读取直方图维度，创建热力图控制器
        // ================================================================
        std::cout << "[3/5] Creating Heatmap Controller..." << std::endl;

        // 从 rosMonitor 的 config.json 读取 Histogram 维度和芯片布局配置
        HistogramDimensions hist_dims;
        {
            std::string config_path = pRosMonitor->getConfigPath();
            std::ifstream ifs(config_path.c_str());
            if (ifs.is_open()) {
                std::string json_content((std::istreambuf_iterator<char>(ifs)),
                                         std::istreambuf_iterator<char>());
                ifs.close();
                rapidjson::Document doc;
                doc.Parse(json_content.c_str());
                if (!doc.HasParseError() && doc.IsObject() && doc.HasMember("Histogram")) {
                    const auto& h = doc["Histogram"];
                    if (h.IsObject()) {
                        if (h.HasMember("bins_1d")   && h["bins_1d"].IsInt())   hist_dims.bins_1d   = h["bins_1d"].GetInt();
                        if (h.HasMember("chip_rows")  && h["chip_rows"].IsInt())  hist_dims.chip_rows  = h["chip_rows"].GetInt();
                        if (h.HasMember("chip_cols")  && h["chip_cols"].IsInt())  hist_dims.chip_cols  = h["chip_cols"].GetInt();
                        if (h.HasMember("rows_3d")   && h["rows_3d"].IsInt())   hist_dims.rows_3d   = h["rows_3d"].GetInt();
                        if (h.HasMember("cols_3d")    && h["cols_3d"].IsInt())    hist_dims.cols_3d    = h["cols_3d"].GetInt();
                        if (h.HasMember("depth_3d")  && h["depth_3d"].IsInt())  hist_dims.depth_3d  = h["depth_3d"].GetInt();

                        // 解析芯片布局: "layout": [[0,1],[2,3]]
                        if (h.HasMember("layout") && h["layout"].IsArray()) {
                            const auto& layout = h["layout"];
                            int grid_rows = layout.Size();
                            int grid_cols = 0;
                            int max_chip_id = -1;

                            for (int r = 0; r < grid_rows; ++r) {
                                if (!layout[r].IsArray()) continue;
                                int row_len = layout[r].Size();
                                if (row_len > grid_cols) grid_cols = row_len;
                                for (int c = 0; c < row_len; ++c) {
                                    if (!layout[r][c].IsInt()) continue;
                                    int chip_id = layout[r][c].GetInt();
                                    if (chip_id >= 0 && chip_id < MAX_CHIPS) {
                                        hist_dims.chip_offset_row[chip_id] = r * hist_dims.chip_rows;
                                        hist_dims.chip_offset_col[chip_id] = c * hist_dims.chip_cols;
                                        if (chip_id > max_chip_id) max_chip_id = chip_id;
                                    }
                                }
                            }

                            hist_dims.num_chips = max_chip_id + 1;
                            hist_dims.rows_2d = grid_rows * hist_dims.chip_rows;
                            hist_dims.cols_2d = grid_cols * hist_dims.chip_cols;

                            std::cout << "      ✓ 芯片布局: " << grid_rows << "x" << grid_cols
                                      << " (" << hist_dims.num_chips << " 芯片)"
                                      << ", 全局尺寸: " << hist_dims.rows_2d << "x" << hist_dims.cols_2d << std::endl;
                            for (int i = 0; i < hist_dims.num_chips; ++i) {
                                std::cout << "        Chip " << i << ": offset=("
                                          << hist_dims.chip_offset_row[i] << ", "
                                          << hist_dims.chip_offset_col[i] << ")" << std::endl;
                            }
                        } else {
                            // 无 layout 段：单芯片模式
                            hist_dims.rows_2d = hist_dims.chip_rows;
                            hist_dims.cols_2d = hist_dims.chip_cols;
                            hist_dims.num_chips = 1;
                        }

                        std::cout << "      ✓ 直方图维度: "
                                  << "1D=" << hist_dims.bins_1d
                                  << ", 2D=" << hist_dims.rows_2d << "x" << hist_dims.cols_2d
                                  << ", 3D=" << hist_dims.rows_3d << "x" << hist_dims.cols_3d << "x" << hist_dims.depth_3d
                                  << std::endl;
                    }
                } else {
                    std::cout << "      → config.json 无 Histogram 段，使用默认维度" << std::endl;
                }
            } else {
                std::cout << "      → 无法打开 config.json (" << config_path << ")，使用默认维度" << std::endl;
            }
        }

        g_pHeatmapController = std::make_shared<HeatmapController>(g_pImageRecord, hist_dims);
        if (!g_pHeatmapController) {
            throw std::runtime_error("Failed to create HeatmapController");
        }
        std::cout << "      ✓ HeatmapController created." << std::endl;

        // 从 config.json 读取 Aggregator 开关：hashtable（默认）/ direct
        // 顺带读取 AccumulationMode：per_publish（默认）/ continuous
        {
            std::string config_path = pRosMonitor->getConfigPath();
            std::ifstream ifs(config_path.c_str());
            if (ifs.is_open()) {
                std::string json_content((std::istreambuf_iterator<char>(ifs)),
                                         std::istreambuf_iterator<char>());
                ifs.close();
                rapidjson::Document doc;
                doc.Parse(json_content.c_str());
                if (!doc.HasParseError() && doc.IsObject()) {
                    if (doc.HasMember("Aggregator") && doc["Aggregator"].IsString()) {
                        std::string agg = doc["Aggregator"].GetString();
                        auto hp = heatmapProcessor::getInstance();
                        if (hp) {
                            if (agg == "direct") {
                                hp->setAggregatorType(AggregatorType::DIRECT);
                            } else {
                                hp->setAggregatorType(AggregatorType::HASHTABLE);
                            }
                            std::cout << "      ✓ Aggregator 设置: " << agg << std::endl;
                        }
                    }
                    if (doc.HasMember("AccumulationMode") && doc["AccumulationMode"].IsString()) {
                        std::string am = doc["AccumulationMode"].GetString();
                        if (am == "continuous") {
                            g_pHeatmapController->setAccumulationMode(AccumulationMode::CONTINUOUS);
                            std::cout << "      ✓ AccumulationMode: continuous（长期累加，不自动清零）" << std::endl;
                        } else {
                            g_pHeatmapController->setAccumulationMode(AccumulationMode::PER_PUBLISH);
                            std::cout << "      ✓ AccumulationMode: per_publish（每次发布后清零）" << std::endl;
                        }
                    }
                }
            }
        }

        // ================================================================
        // 【关键修复】将创建的ImagePublisher和HeatmapController设置回rosMonitor
        // 这样rosMonitor使用的是已注册到PVDatabase的实例，而不是自己创建的未注册实例
        // ================================================================
        std::cout << "      → Setting ImagePublisher and HeatmapController to rosMonitor..." << std::endl;
        pRosMonitor->setImagePublisher(g_pImageRecord);
        pRosMonitor->setHeatmapController(g_pHeatmapController.get());
        std::cout << "      ✓ rosMonitor now uses registered ImagePublisher instance." << std::endl;

        // ================================================================
        // 【关键修复】重新创建 DataDispatcher（因为它依赖 HeatmapController）
        // ================================================================
        std::cout << "      → Recreating DataDispatcher with registered HeatmapController..." << std::endl;
        pRosMonitor->recreateDataDispatcher();
        std::cout << "      ✓ DataDispatcher recreated successfully." << std::endl;

        // 创建热力图配置通道 (TPX4:Heatmap:Config)
        std::string heatmap_config_pv_name = pv_prefix + ":Heatmap:Config";
        auto g_pHeatmapConfigRecord = HeatmapConfigHandler::create(heatmap_config_pv_name, g_pHeatmapController);
        if (!g_pHeatmapConfigRecord) {
            throw std::runtime_error("Failed to create HeatmapConfigHandler");
        }
        bool heatmapConfigAdded = master->addRecord(g_pHeatmapConfigRecord);
        if (!heatmapConfigAdded) {
            throw std::runtime_error("Failed to register HeatmapConfigHandler to PVDatabase");
        }
        std::cout << "      ✓ PV '" << heatmap_config_pv_name << "' registered." << std::endl;

        // ================================================================
        // 步骤 4: 【新架构核心】创建 ConfigParser
        // 整合了：CommandHandler + ConfigReceiver + StatusPublisher
        // ================================================================
        std::cout << "[4/5] Creating ConfigParser (Unified Control Interface)..." << std::endl;
        std::string config_parser_pv_name = pv_prefix + ":Control";

        // 配置文件路径（根据实际部署环境调整）
        std::string pv_config_path = getSrcFilePath("pv_config.json");
        std::string mapping_path = getSrcFilePath("pv_mapping.json");

        // 使用标准的 create() 工厂方法
        // [修复] 移除了 enable_shared_from_this 继承后，init() 调用不再冲突
        std::cout << "      → Creating ConfigParser..." << std::endl;

        g_pConfigParser = ConfigParser::create(
            config_parser_pv_name,
            pRosMonitor,
            pv_config_path,
            mapping_path
        );

        if (!g_pConfigParser) {
            throw std::runtime_error("Failed to create ConfigParser handler");
        }

        std::cout << "      → ConfigParser created and initialized" << std::endl;

        // ConfigParser 本身就是 PVRecord，直接注册即可
        // EPICS 会在客户端 pvput 时自动调用 ConfigParser::process()
        std::cout << "      → Registering ConfigParser as PVRecord..." << std::endl;

        // 直接注册 ConfigParser（已经继承了 PVRecord）
        bool addResult = master->addRecord(g_pConfigParser);
        if (!addResult) {
            throw std::runtime_error("Failed to register ConfigParser to PVDatabase!");
        }

        std::cout << "      ✓ PV '" << config_parser_pv_name << "' registered successfully." << std::endl;

        if (pRosMonitor->getConfigManager()) {
            g_pConfigParser->setConfigManager(pRosMonitor->getConfigManager());
            g_pConfigParser->startMonitoring();
            std::cout << "      ✓ ConfigParser connected to configManager for runtime variable PV sync." << std::endl;
        } else {
            std::cerr << "      ✗ WARNING: rosMonitor configManager is null, runtime variable PV sync disabled." << std::endl;
        }

        // ================================================================
        // 步骤 5: 创建可用字段发布通道
        // ================================================================
        std::cout << "[5/5] Creating Available Fields Publisher..." << std::endl;
        std::string fields_pv_name = pv_prefix + ":AvailableFields";

        // 填充可用字段列表
        std::vector<std::string> available_fields = g_pHeatmapController->getAvailableFields();

        auto fieldsRecord = AvailableFieldsPublisher::create(fields_pv_name, available_fields);
        if (!fieldsRecord) {
            throw std::runtime_error("Failed to create AvailableFieldsPublisher");
        }
        bool fieldsAdded = master->addRecord(fieldsRecord);
        if (!fieldsAdded) {
            throw std::runtime_error("Failed to register AvailableFieldsPublisher to PVDatabase");
        }
        
        std::cout << "      ✓ PV '" << fields_pv_name << "' registered with " 
                  << available_fields.size() << " fields." << std::endl;

        // ================================================================
        // 注册完成
        // ================================================================
        std::cout << "========================================" << std::endl;
        std::cout << "✓ All DAQ Application PVs registered successfully!" << std::endl;
        std::cout << "========================================" << std::endl;
        std::cout << "Available PVs:" << std::endl;
        std::cout << "  • " << config_parser_pv_name << " (统一控制接口)" << std::endl;
        std::cout << "    - .Request       : 发送所有命令和配置" << std::endl;
        std::cout << "                       - 系统控制: {\"cmd\":\"runctrl\", \"value\":\"start\"}" << std::endl;
        std::cout << "                       - 硬件配置: {\"cmd\":\"writeReg\", ...}" << std::endl;
        std::cout << "                       - 热力图配置: {\"cmd\":\"heatmapConfig\", ...}" << std::endl;
        std::cout << "    - .Response      : 接收命令执行结果" << std::endl;
        std::cout << "    - .MonitorStream : 实时状态推送（1秒间隔）" << std::endl;
        std::cout << "  • " << image_pv_name << " (图像数据流)" << std::endl;
        std::cout << "  • " << fields_pv_name << " (可用字段列表)" << std::endl;
        std::cout << "========================================" << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "========================================" << std::endl;
        std::cerr << "✗ FATAL ERROR during registration:" << std::endl;
        std::cerr << "  " << e.what() << std::endl;
        std::cerr << "========================================" << std::endl;
        
        // 清理已创建的对象
        g_pConfigParser.reset();
        g_pHeatmapController.reset();
        g_pImageRecord.reset();
        
        // 注意：rosMonitor 实例由 monitorROSConfigure() 创建和管理，不在此处清理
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
