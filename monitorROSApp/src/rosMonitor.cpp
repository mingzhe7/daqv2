/**
 *  Filename: rosMonitor.cpp
 *      Desc: TODO (some description)
 *    Author: Haiyun Teng, haiyun.teng@gmail.com
 *   Company: CSNS
 */
#include <iostream>
#include <sstream>

#include "rosMonitor.h"
#include "rbcpConfig.h"
#include "dataPacker.h"
#include "rapidjson/document.h"
#include "rapidjson/filereadstream.h"
#include "udpDataPacker.h"
#include "UDPClient.h"
#include "eventBuild.h"
#include "monitorCommon.h"
#include "common.h"
#include "ParsedData.h"
#include <cstdlib>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <iomanip>
#include <unistd.h>
#include <limits.h>
#include <fstream>
#include <set>
#include <mutex>
using namespace std;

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

std::string getConfigBasePath() {
    static const std::string base = joinPath(joinPath(joinPath(getTopPath(), "iocBoot"), "iocmonitorDAQ"), "sequences");
    return base;
}

std::string getConfigFilePath(const std::string& filename) {
    return joinPath(getConfigBasePath(), filename);
}

std::string getUdpResponseLogPath() {
    const char* path = std::getenv("TPX4_UDP_RESPONSE_LOG");
    if (path && *path) {
        return std::string(path);
    }
    return joinPath(joinPath(joinPath(getTopPath(), "iocBoot"), "iocmonitorDAQ"), "udp_responses.log");
}

std::mutex& udpResponseLogMutex() {
    static std::mutex mutex;
    return mutex;
}

void appendUdpResponseLog(const std::string& line) {
    std::lock_guard<std::mutex> lock(udpResponseLogMutex());
    std::ofstream out(getUdpResponseLogPath(), std::ios::app);
    if (out.is_open()) {
        out << line << '\n';
    }
}

bool shouldPrintUdpResponseToStdout() {
    const char* value = std::getenv("TPX4_UDP_RESPONSE_STDOUT");
    if (!value) {
        return true;
    }
    std::string text(value);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return !(text == "0" || text == "false" || text == "no" || text == "off");
}

std::string jsonEscape(const std::string& input) {
    std::ostringstream os;
    for (char ch : input) {
        switch (ch) {
            case '"': os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\b': os << "\\b"; break;
            case '\f': os << "\\f"; break;
            case '\n': os << "\\n"; break;
            case '\r': os << "\\r"; break;
            case '\t': os << "\\t"; break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    os << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                       << static_cast<int>(static_cast<unsigned char>(ch));
                } else {
                    os << ch;
                }
        }
    }
    return os.str();
}

std::string formatHex16(uint16_t value) {
    std::ostringstream os;
    os << "0x" << std::hex << std::setw(4) << std::setfill('0') << value;
    return os.str();
}

std::string formatRegisterReadbackJson(const std::string& device,
                                       const std::string& reg,
                                       const rbcpConfig::RegisterReadback& readback) {
    std::ostringstream os;
    os << "{\"status\":\"success\""
       << ",\"command\":\"read\""
       << ",\"device\":\"" << jsonEscape(device) << "\""
       << ",\"register\":\"" << jsonEscape(reg) << "\""
       << ",\"type\":\"" << (readback.type == rbcpConfig::AckType::TPX4 ? "TPX4" : "APB") << "\""
       << ",\"address\":\"" << formatHex16(readback.address) << "\""
       << ",\"is_read\":" << (readback.is_read ? "true" : "false")
       << ",\"bcc_ok\":" << (readback.bcc_ok ? "true" : "false");

    if (readback.type == rbcpConfig::AckType::TPX4) {
        os << ",\"tpx4_id\":" << readback.tpx4_id
           << ",\"status_code\":" << static_cast<unsigned int>(readback.status);
    } else {
        os << ",\"operation\":" << readback.operation;
    }

    os << ",\"value\":\"" << jsonEscape(readback.value_hex) << "\"";
    os << ",\"data_words\":[";
    for (size_t i = 0; i < readback.data_words.size(); ++i) {
        if (i) {
            os << ",";
        }
        os << "\"0x" << std::hex << std::setw(8) << std::setfill('0')
           << readback.data_words[i] << std::dec << "\"";
    }
    os << "]"
       << ",\"raw\":\"" << jsonEscape(readback.raw_hex) << "\""
       << ",\"message\":\"" << jsonEscape(readback.message) << "\""
       << "}";
    return os.str();
}

std::string formatRegisterReadbackErrorJson(const std::string& device,
                                            const std::string& reg,
                                            const std::string& raw,
                                            const std::string& message) {
    std::ostringstream os;
    os << "{\"status\":\"error\""
       << ",\"command\":\"read\""
       << ",\"device\":\"" << jsonEscape(device) << "\""
       << ",\"register\":\"" << jsonEscape(reg) << "\""
       << ",\"message\":\"" << jsonEscape(message) << "\""
       << ",\"raw\":\"" << jsonEscape(raw) << "\""
       << "}";
    return os.str();
}

std::string ackTypeLabel(rbcpConfig::AckType type) {
    switch (type) {
        case rbcpConfig::AckType::TPX4: return "TPX4";
        case rbcpConfig::AckType::REGISTER: return "APB";
        case rbcpConfig::AckType::CLOCK: return "CLOCK";
        default: return "UNKNOWN";
    }
}

std::string formatCommandAckDetailJson(const rbcpConfig::CommandAckDetail& detail) {
    std::ostringstream os;
    os << "{\"packet_index\":" << detail.packet_index
       << ",\"ack_type\":\"" << ackTypeLabel(detail.ack_type) << "\""
       << ",\"status\":\"" << (detail.success ? "success" : "error") << "\""
       << ",\"bcc_ok\":" << (detail.bcc_ok ? "true" : "false");

    if (detail.ack_type == rbcpConfig::AckType::TPX4 ||
        detail.ack_type == rbcpConfig::AckType::REGISTER) {
        os << ",\"address\":\"" << formatHex16(detail.address) << "\""
           << ",\"is_read\":" << (detail.is_read ? "true" : "false")
           << ",\"value\":\"" << jsonEscape(detail.value_hex) << "\"";
    }

    if (detail.ack_type == rbcpConfig::AckType::TPX4) {
        os << ",\"tpx4_id\":" << detail.tpx4_id
           << ",\"status_code\":" << static_cast<unsigned int>(detail.status);
    } else if (detail.ack_type == rbcpConfig::AckType::REGISTER) {
        os << ",\"operation\":" << detail.operation;
    }

    if (!detail.raw_hex.empty()) {
        os << ",\"raw\":\"" << jsonEscape(detail.raw_hex) << "\"";
    }

    os << ",\"message\":\"" << jsonEscape(detail.message) << "\""
       << "}";
    return os.str();
}

std::string formatSequenceResponseJson(const std::string& sequence,
                                       const rbcpConfig::CommandAckSummary& summary) {
    std::ostringstream os;
    os << "{\"status\":\"" << (summary.success ? "success" : "error") << "\""
       << ",\"command\":\"sequence\""
       << ",\"sequence\":\"" << jsonEscape(sequence) << "\""
       << ",\"confirmed_packets\":" << summary.confirmed_packets
       << ",\"total_packets\":" << summary.total_packets
       << ",\"timed_out_packets\":" << summary.timed_out_packets
       << ",\"failed_packet_index\":" << summary.failed_packet_index
       << ",\"ack_type\":\"" << ackTypeLabel(summary.failed_ack_type) << "\""
       << ",\"message\":\"" << jsonEscape(summary.message.empty()
            ? (summary.success ? "sequence confirmed" : "sequence failed")
            : summary.message) << "\"";
    os << ",\"results\":[";
    for (size_t i = 0; i < summary.details.size(); ++i) {
        if (i) {
            os << ",";
        }
        os << formatCommandAckDetailJson(summary.details[i]);
    }
    os << "]"
       << "}";
    return os.str();
}

// 从 iocSh 传入的 config.json 读 dataSource 与 udp 子节；任何错误一律回落到 DMA 模式。
// 必须在构造函数早期调用，因为后续要据此创建 UDPClient / DMAClient / 对应的 dataPacker。
static void readBaseConfig(const std::string& path, std::string& dataSource, UDPClientConfig& udpCfg) {
    dataSource = "dma";  // 默认值
    udpCfg = UDPClientConfig{};

    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        std::cerr << "[readBaseConfig] cannot open " << path
                  << ", defaulting to dma" << std::endl;
        return;
    }
    char readBuf[4096];
    rapidjson::FileReadStream is(fp, readBuf, sizeof(readBuf));
    rapidjson::Document doc;
    doc.ParseStream(is);
    std::fclose(fp);

    if (doc.HasParseError() || !doc.IsObject()) {
        std::cerr << "[readBaseConfig] parse error, defaulting to dma" << std::endl;
        return;
    }
    if (doc.HasMember("dataSource") && doc["dataSource"].IsString()) {
        dataSource = doc["dataSource"].GetString();
    }
    if (doc.HasMember("udp") && doc["udp"].IsObject()) {
        const auto& u = doc["udp"];
        if (u.HasMember("targetIp") && u["targetIp"].IsString())
            udpCfg.targetIp = u["targetIp"].GetString();
        if (u.HasMember("targetPort") && u["targetPort"].IsUint())
            udpCfg.targetPort = static_cast<uint16_t>(u["targetPort"].GetUint());
        if (u.HasMember("localListenPort") && u["localListenPort"].IsUint())
            udpCfg.localListenPort = static_cast<uint16_t>(u["localListenPort"].GetUint());
        if (u.HasMember("recvBufBytes") && u["recvBufBytes"].IsUint())
            udpCfg.recvBufBytes = u["recvBufBytes"].GetUint();
        if (u.HasMember("maxDatagramBytes") && u["maxDatagramBytes"].IsUint())
            udpCfg.maxDatagramBytes = u["maxDatagramBytes"].GetUint();
        if (u.HasMember("timeoutMs") && u["timeoutMs"].IsUint())
            udpCfg.timeoutMs = u["timeoutMs"].GetUint();
    }
    std::cout << "[readBaseConfig] dataSource=" << dataSource
              << " udp.timeoutMs=" << udpCfg.timeoutMs << std::endl;
}

} // namespace

// ============================================================================
// 命令键枚举定义
// ============================================================================
/**
 * @brief 命令类型枚举
 *
 * 支持的命令类型：
 * 1. RUN_CTRL: FSM状态机控制命令 (runctrl=init/conf/start/stop)
 * 2. SEQ_COMMAND: 执行配置段命令 (seq_command=Device1.TPX.Init)
 * 3. W_PARAM: 写参数命令 (w_param=write/writeReg/writeTPX4Reg/writeClockReg/variable)
 * 4. R_PARAM: 读参数命令 (r_param=read/readReg/readTPX4Reg/variable)
 * 5. CONFIG_LOAD: 加载配置文件命令 (config=loadConfig filename [deviceId])
 * 6. SIM_CTRL: 模拟数据源控制命令 (simctrl=enable/disable/interval)
 * 7. UNKNOWN: 未知命令
 */
enum class CommandKey {
    RUN_CTRL,      // runctrl=xxx
    SEQ_COMMAND,   // seq_command=xxx
    W_PARAM,       // w_param=xxx
    R_PARAM,       // r_param=xxx
    CONFIG_LOAD,   // config=loadConfig xxx
    SIM_CTRL,      // simctrl=xxx
    UNKNOWN        // 未知命令
};

/**
 * @brief 将字符串命令键转换为枚举类型
 * @param key 命令键字符串 (e.g., "runctrl", "w_param", "config")
 * @return 对应的 CommandKey 枚举值
 */
inline CommandKey stringToCommandKey(const std::string& key) {
    if (key == "runctrl") {
        return CommandKey::RUN_CTRL;
    } else if (key == "seq_command") {
        return CommandKey::SEQ_COMMAND;
    } else if (key == "w_param") {
        return CommandKey::W_PARAM;
    } else if (key == "r_param") {
        return CommandKey::R_PARAM;
    } else if (key == "config") {
        return CommandKey::CONFIG_LOAD;
    } else if (key == "simctrl") {
        return CommandKey::SIM_CTRL;
    } else {
        return CommandKey::UNKNOWN;
    }
}

// ============================================================================
// 全局常量
// ============================================================================
const int size0[4] = {1000000000, 1000000000, 1000000000, 1000000000};

rosMonitor::rosMonitor(const string& cf, const string &n, const int* rs, const int* qs, const int& pl) : rosDevice(n, qs, pl) {
    // iocSh 传入的 config 路径通常是相对的（如 "config.json"），构造期 cwd 是 iocBoot/iocmonitorDAQ
    // 但 st.cmd 在 monitorROSConfigure 之后会 cd 回 TOP，导致 ioc_registrar 之后用相对路径找不到。
    // 因此构造时把路径转成绝对路径并存到 conf，后续解析时永远能找到。
    if (!cf.empty() && cf[0] == '/') {
        conf = cf;
    } else {
        char cwd_buf[PATH_MAX];
        if (getcwd(cwd_buf, sizeof(cwd_buf))) {
            conf = std::string(cwd_buf) + "/" + cf;
        } else {
            conf = cf;
        }
    }
    std::cout << "[rosMonitor] config path = " << conf << std::endl;

    // 初始化回调信息
    m_pending_read_callback.callback = nullptr;
    m_pending_read_callback.user_data = nullptr;

    size_t barRingSize = 20;       // 20个bar
    size_t barSize = 250 * 1024 * 1024;  // 每个bar 250MB（单位：元素数量，char=1字节）
    size_t auxSize = 10 * 1024 *1024;      // 辅助数据大小（根据需求调整）
    size_t markSize = 256;

    pR1D1=createCUDARing1D(10, barSize, auxSize, markSize);  // cudaRing1D 10 个 bar

    //cout << "create rosMonitor." << endl;
    // cudaRingPD 存储 ParsedData（aarch64: sizeof(ParsedData)=64B），需要足够大的缓冲区
    // 【重要】simulation 模式下包变大（例如 32KB）时，单个 bar 的 totalDataBlocks 可能达到 ~6.6M，
    // 原 200MB 容量（3.27M elements）会导致 GPU kernel 越界写，触发 "illegal memory access"。
    // 因此将单 bar 容量提升到 400MB（6.55M elements）以覆盖 32KB + MAX_T0_PER_BAR=100 的测试配置。
    // ring数量需要足够大以支持流水线中同时存在多个job（dispatch+gpuReaper+finalCleanup）
    size_t parsedDataBarSize = 400 * 1024 * 1024 / sizeof(ParsedData);
    pRP1=createCUDARingPD(barRingSize, parsedDataBarSize, auxSize/10, markSize);  // 20个bar

    cout << "create rosMonitor." << endl;
    unsigned int length =pRP1->getBarLength();
    std::cout << "ParsedData bar length: " << length << std::endl;

    // === 读 config.json 的 dataSource / udp 段，决定数据源 ===
    UDPClientConfig udpCfg;
    readBaseConfig(conf, this->dataSource, udpCfg);

    if (dataSource == "udp") {
        ringNum = 1;
        pRing = new std::vector<dataRing*>(ringNum);
        (*pRing)[0] = new dataRing();
    } else {
        ringNum = 4;
        pRing = new std::vector<dataRing*>(ringNum);
        for (int i = 0; i < ringNum; i++) {
            (*pRing)[i] = new dataRing();
        }
    }
    cout << "create rosMonitor. ringNum=" << ringNum
         << " dataSource=" << dataSource << endl;
    if (rs != NULL) ringSize = rs;
    else            ringSize = size0;
    isRing = ((ringSize[0] <= 0) ? false : true);
    pGui = nullptr;

    if (dataSource == "udp") {
        printf("create rosMonitor. rbcp.\n");
        pRbcp = (rbcpConfig*) new rbcpConfig();
        pRbcp->setNetworkParams(udpCfg.targetIp, udpCfg.targetPort, udpCfg.localListenPort);
        printf("create rosMonitor. UDPClient.\n");
        pUdp  = new UDPClient(pRing, pRbcp, udpCfg);
        printf("create rosMonitor. udpDataPacker.\n");
        pPacker = (dataPackerBase*) new udpDataPacker(pRing, pR1D1);
        // pDma 保持 nullptr
    } else {
        printf("create rosMonitor. DMA.\n");
        pDma  = (DMAClient*)  new DMAClient(pRing);
        printf("create rosMonitor. rbcp.\n");
        //pTCP = new tcpClient(pRing[0], pPointer[0]);0
        pRbcp = (rbcpConfig*) new rbcpConfig();
        pRbcp->setNetworkParams(udpCfg.targetIp, udpCfg.targetPort, udpCfg.localListenPort);
        printf("create rosMonitor. dataPacker.\n");
        pPacker = (dataPackerBase*) new dataPacker(pRing, pR1D1);
    }
    printf("create rosMonitor. eventBuild.\n");
    printf("create rosMonitor. StreamPool and eventBuild.\n");
    pBuild = (eventBuild*) new eventBuild(pR1D1, pRP1, pGui);
    pRawProducer = new rawProducer(pR1D1);
    pEventProducer = new eventProducer(pRP1);

    // 注意：pEpicsServer 和 pHeatmapController 不在此创建，而是由 ioc_registrar_new.cpp 中的 registerDaqApplication() 创建并通过 setter 设置
    // 原因：ImagePublisher::init() 调用 initPVRecord() 需要 shared_from_this()，在构造函数中调用会导致 bad_weak_ptr
    // pEpicsServer = ImagePublisher::create("TPX4:Image");
    // pHeatmapController = new HeatmapController(pEpicsServer);

    // 初始化为 nullptr，等待 registerDaqApplication 设置
    pEpicsServer = nullptr;
    pHeatmapController = nullptr;

    
    try {
        pDispatcher = new DataDispatcher(
            pR1D1,
            pRP1,
            pBuild,
            dynamic_cast<rawProducer*>(pRawProducer), // 需要从基类指针转回具体类型
            pHeatmapController
        );
    } catch (const std::exception& e) {
        std::cerr << "FATAL: Failed to create DataDispatcher: " << e.what() << std::endl;
        pDispatcher = nullptr;
    }
    
    isConfigured = false;
    cout << "create rosMonitor." << cf << endl;
    //pROS = this;
}

rosMonitor::~rosMonitor() {
    delete pDispatcher;
    delete pHeatmapController;
    // pEpicsServer 是 shared_ptr，会自动释放
    delete pEventProducer;
    delete pRawProducer;
    delete pBuild;
    delete pPacker;
    delete pRbcp;
    //delete pTCP;
    //delete pBuilder;


    delete pDma;       // pDma 可能为 nullptr，delete nullptr 是安全的
    delete pUdp;       // 同上
    delete pRing;
    delete pR1D1;
    delete pRP1;
    // GUI stripped: no pGui allocated
}

// 重新创建 DataDispatcher（在 HeatmapController 设置后调用）
void rosMonitor::recreateDataDispatcher() {
    std::cout << "[rosMonitor::recreateDataDispatcher] Deleting old DataDispatcher..." << std::endl;

    // 删除旧的 DataDispatcher（如果存在）
    if (pDispatcher) {
        delete pDispatcher;
        pDispatcher = nullptr;
    }

    std::cout << "[rosMonitor::recreateDataDispatcher] Creating new DataDispatcher..." << std::endl;

    // 重新创建 DataDispatcher（现在 pHeatmapController 不是 nullptr 了）
    try {
        pDispatcher = new DataDispatcher(
            pR1D1,
            pRP1,
            pBuild,
            dynamic_cast<rawProducer*>(pRawProducer),
            pHeatmapController
        );
        std::cout << "[rosMonitor::recreateDataDispatcher] DataDispatcher created successfully." << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[rosMonitor::recreateDataDispatcher] FATAL: Failed to create DataDispatcher: " << e.what() << std::endl;
        pDispatcher = nullptr;
    }
}

/**
 * @brief 处理所有来自 ConfigParser 的网络命令。
 * 这个函数实现 FSM 和命令分发逻辑。
 * @param request 来自客户端的原始命令字符串 (e.g., "runctrl=start").
 * @return 操作结果的JSON响应字符串。
 */
std::string rosMonitor::deviceCtrl(const std::string& request)
{
    std::cout << "[rosMonitor] Executing deviceCtrl with command: \"" << request << "\"" << std::endl;

    std::string key, value;
    size_t eq_pos = request.find('=');
    if (eq_pos == std::string::npos) {
        return "{\"status\":\"error\", \"message\":\"Invalid command format. Expected key=value.\"}";
    }
    
    key = request.substr(0, eq_pos);
    value = request.substr(eq_pos + 1);

    //  调用转换函数，将字符串key转换为枚举
    CommandKey cmd_key = stringToCommandKey(key);

    // 使用 switch 语句进行分发
    switch (cmd_key) {
        case CommandKey::RUN_CTRL: {
            std::cout << "[rosMonitor] FSM command: " << value << std::endl;
            int before = stId;
            int after = before;
            if (value == "init") {
                std::string initFile = conf;
                void* params[] = { &initFile };
                after = doAction(smBase::CMID_INIT, nullptr, params);
            } else if (value == "conf" || value == "configure") {
                std::string configSet = "a";
                void* params[] = { &configSet };
                after = doAction(smBase::CMID_CONF, nullptr, params);
            } else if (value == "start") {
                after = doAction(smBase::CMID_START, nullptr, nullptr);
            } else if (value == "stop") {
                after = doAction(smBase::CMID_STOP, nullptr, nullptr);
            } else if (value == "clear_image") {
                if (pHeatmapController) {
                    pHeatmapController->reset();
                    return "{\"status\":\"success\", \"message\":\"Image PV cleared.\", \"state\":" +
                           std::to_string(after) + "}";
                }
                return "{\"status\":\"error\", \"message\":\"HeatmapController is not initialized.\"}";
            } else {
                return "{\"status\":\"error\", \"message\":\"Unknown runCtrl command\"}";
            }

            if (after == before &&
                ((value == "init" && before != smBase::STID_INITIALIZED) ||
                 ((value == "conf" || value == "configure") && before != smBase::STID_READY) ||
                 (value == "start" && before != smBase::STID_RUNNING) ||
                 (value == "stop" && before != smBase::STID_READY))) {
                return "{\"status\":\"error\", \"message\":\"FSM command '" + value +
                       "' rejected by current state.\", \"state\":" + std::to_string(after) + "}";
            }

            return "{\"status\":\"success\", \"message\":\"FSM command '" + value +
                   "' executed.\", \"state\":" + std::to_string(after) + "}";
        }
        case CommandKey::SEQ_COMMAND: {
            std::cout << "[rosMonitor] Execute sequence command: " << value << std::endl;
            // rbcpConfig::configure() consumes the configManager path directly:
            // Device1.<cata>.<action>, e.g. Device1.TPX-0001.Init.
            std::string rbcp_command = value;
            void* params[] = { &rbcp_command };
            int rc = configure(nullptr, params);
            if (pRbcp) {
                return formatSequenceResponseJson(value, pRbcp->getLastCommandAckSummary());
            }
            return (rc >= 0)
                ? "{\"status\":\"success\", \"command\":\"sequence\", \"sequence\":\"" + jsonEscape(value) + "\", \"message\":\"sequence confirmed\"}"
                : "{\"status\":\"error\", \"command\":\"sequence\", \"sequence\":\"" + jsonEscape(value) + "\", \"message\":\"sequence failed or timed out\"}";
        }
        case CommandKey::CONFIG_LOAD: {
            std::cout << "[rosMonitor] Config load command: " << value << std::endl;
            
            // 检查value是否以 "loadConfig" 开头
            if (value.find("loadConfig") == 0) {
                // 提取参数（去掉 "loadConfig" 前缀）
                std::string params = value.substr(10); // "loadConfig" 长度为10
                
                // 去除可能的前导空格
                size_t start = params.find_first_not_of(" \t");
                if (start != std::string::npos) {
                    params = params.substr(start);
                }
                
                // 解析参数：格式为 "filename [deviceId]"
                std::string filename;
                std::string deviceId = "Device1"; // 默认值
                
                size_t space_pos = params.find_first_of(" \t");
                if (space_pos != std::string::npos) {
                    // 有两个参数
                    filename = params.substr(0, space_pos);
                    std::string deviceIdPart = params.substr(space_pos + 1);
                    // 去除前导空格
                    size_t deviceStart = deviceIdPart.find_first_not_of(" \t");
                    if (deviceStart != std::string::npos) {
                        deviceId = deviceIdPart.substr(deviceStart);
                    }
                } else {
                    // 只有文件名，使用默认 deviceId
                    filename = params;
                }
                
                // 定义基础路径
                const std::string basePath = getConfigBasePath();
                std::string fullPath = joinPath(basePath, filename);
                
                std::cout << "[rosMonitor] Loading config file: " << fullPath << " for device: " << deviceId << std::endl;
                
                // 调用 pConfig 加载文件
                if (pConfig) {
                    pConfig->loadConfigFile(fullPath, deviceId);
                    std::cout << "[rosMonitor] Config file loaded. Updating GUI command list..." << std::endl;
                    fetchAndUpdateGuiCommands();
                    return "{\"status\":\"success\", \"message\":\"Config file '" + filename + "' loaded for device '" + deviceId + "'.\"}";
                } else {
                    return "{\"status\":\"error\", \"message\":\"configManager is not initialized.\"}";
                }
            } else {
                return "{\"status\":\"error\", \"message\":\"Invalid config command. Expected: config=loadConfig <filename> [deviceId]\"}";
            }
        }
        case CommandKey::W_PARAM: {
            std::cout << "[rosMonitor] Write parameter command: " << value << std::endl;
            
            // RBCP 写：write 为自动判断，writeReg/writeTPX4Reg/writeClockReg 为显式类型
            if (pRbcp && value.rfind("write", 0) == 0) {
                std::istringstream iss(value);
                std::string cmd, regName, regValue, deviceId = "Device1";
                if (!(iss >> cmd >> regName >> regValue)) {
                    return "{\"status\":\"error\", \"message\":\"Invalid write format. Expected: write <REG> <VAL> [Device]\"}";
                }
                iss >> deviceId;

                int result = -1;
                if (cmd == "writeReg") {
                    result = pRbcp->writeRegisterByName(deviceId, regName, regValue);
                } else if (cmd == "writeTPX4Reg") {
                    result = pRbcp->writeTPX4RegisterByName(deviceId, regName, regValue);
                } else if (cmd == "writeClockReg") {
                    try {
                        unsigned long addr = std::stoul(regName, nullptr, 0);
                        unsigned long data = std::stoul(regValue, nullptr, 0);
                        if (addr > 0xFFFF || data > 0xFF) {
                            return "{\"status\":\"error\", \"message\":\"Clock register address/data out of range.\"}";
                        }
                        result = pRbcp->writeClockRegisterDirect(
                            static_cast<uint16_t>(addr),
                            static_cast<uint8_t>(data)
                        );
                    } catch (const std::exception& e) {
                        return "{\"status\":\"error\", \"message\":\"Invalid clock register address/value.\"}";
                    }
                } else {
                    result = pRbcp->writeRegisterAuto(deviceId, regName, regValue);
                }
                return (result == 0)
                    ? "{\"status\":\"success\", \"message\":\"Write command sent.\"}"
                    : "{\"status\":\"error\", \"message\":\"Failed to send write command.\"}";
            }
            
            // 检查是否为 variable 命令（写 configManager 参数）
            if (value.find("variable ") == 0) {
                std::string params = value.substr(9); // "variable " 长度为9
                
                // 解析参数：格式为 "paramPath value"
                std::istringstream iss(params);
                std::string paramPath, paramValue;
                
                if (!(iss >> paramPath)) {
                    return "{\"status\":\"error\", \"message\":\"Invalid variable format. Expected: variable <paramPath> <value>\"}";
                }
                
                // 读取剩余部分作为值（可能包含空格）
                std::getline(iss >> std::ws, paramValue);
                
                if (paramValue.empty()) {
                    return "{\"status\":\"error\", \"message\":\"Invalid variable format. Value is required.\"}";
                }
                
                std::cout << "[rosMonitor] Writing variable: " << paramPath 
                          << " = " << paramValue << std::endl;
                
                if (!pConfig) {
                    return "{\"status\":\"error\", \"message\":\"configManager is not initialized.\"}";
                }
                
                try {
                    pConfig->setConfigValue(paramPath, paramValue);
                    auto updated_value = pConfig->getConfigValue(paramPath);
                    if (updated_value) {
                        return "{\"status\":\"success\", \"path\":\"" + paramPath + "\", \"value\":" + *updated_value + "}";
                    }
                    return "{\"status\":\"success\", \"message\":\"Variable updated, but readback is unavailable.\", \"path\":\"" + paramPath + "\"}";
                } catch (const std::exception& e) {
                    return "{\"status\":\"error\", \"message\":\"Failed to set variable: " + std::string(e.what()) + "\"}";
                }
            }
            
            // 写寄存器旧格式分支已移除，统一走上面的 writeRegisterAuto
            // 其他写参数走原有路径
            {
                std::string rbcp_command = "w " + value;
                void* params[] = { &rbcp_command };
                int rc = configure(nullptr, params);
                return (rc >= 0)
                    ? "{\"status\":\"success\", \"message\":\"Write command confirmed.\"}"
                    : "{\"status\":\"error\", \"message\":\"Write command failed or timed out.\"}";
            }
        }
        case CommandKey::R_PARAM: {
            std::cout << "[rosMonitor] Read parameter command: " << value << std::endl;
            
            // RBCP 读：read 为自动判断，readReg/readTPX4Reg 为显式类型
            if (pRbcp && value.rfind("read", 0) == 0) {
                std::istringstream iss(value);
                std::string cmd, regName, deviceId = "Device1";
                if (!(iss >> cmd >> regName)) {
                    return "{\"status\":\"error\", \"message\":\"Invalid read format. Expected: read <REG> [Device]\"}";
                }
                iss >> deviceId;

                if (cmd == "readClockReg") {
                    return "{\"status\":\"error\", \"message\":\"Clock register direct read is not supported.\"}";
                }

                int result = -1;
                if (cmd == "readReg") {
                    result = pRbcp->readRegisterByName(deviceId, regName);
                } else if (cmd == "readTPX4Reg") {
                    result = pRbcp->readTPX4RegisterByName(deviceId, regName);
                } else {
                    result = pRbcp->readRegisterAuto(deviceId, regName);
                }
                return (result == 0)
                    ? "{\"status\":\"success\", \"message\":\"Read command sent. Check UDP response.\"}"
                    : "{\"status\":\"error\", \"message\":\"Failed to send read command.\"}";
            }
            
            // 检查是否为 variable 命令（读 configManager 参数）
            if (value.find("variable ") == 0) {
                std::string paramPath = value.substr(9); // "variable " 长度为9
                
                // 去除可能的前导/尾随空格
                size_t start = paramPath.find_first_not_of(" \t");
                if (start != std::string::npos) {
                    paramPath = paramPath.substr(start);
                }
                size_t end = paramPath.find_last_not_of(" \t");
                if (end != std::string::npos) {
                    paramPath = paramPath.substr(0, end + 1);
                }
                
                if (paramPath.empty()) {
                    return "{\"status\":\"error\", \"message\":\"Invalid variable format. Expected: variable <paramPath>\"}";
                }
                
                std::cout << "[rosMonitor] Reading variable: " << paramPath << std::endl;
                
                if (!pConfig) {
                    return "{\"status\":\"error\", \"message\":\"configManager is not initialized.\"}";
                }
                
                auto value_opt = pConfig->getConfigValue(paramPath);
                if (value_opt) {
                    return "{\"status\":\"success\", \"path\":\"" + paramPath + "\", \"value\":" + *value_opt + "}";
                }

                return "{\"status\":\"error\", \"message\":\"Parameter not found in configManager tree: " + paramPath + "\"}";
            }
            
            // 原有的读配置逻辑
            if (pConfig) {
                auto value_opt = pConfig->getConfigValue(value);
                if (value_opt) {
                    return "{\"status\":\"success\", \"path\":\"" + value + "\", \"value\":" + *value_opt + "}";
                } else {
                    return "{\"status\":\"error\", \"message\":\"Parameter not found in configManager: " + value + "\"}";
                }
            } else {
                return "{\"status\":\"error\", \"message\":\"configManager is not initialized.\"}";
            }
        }
        case CommandKey::SIM_CTRL: {
            std::cout << "[rosMonitor] Simulation control command: " << value << std::endl;

            if (!pDma) {
                return "{\"status\":\"error\", \"message\":\"DMAClient is not initialized.\"}";
            }

            // 解析命令: enable, disable, status, interval <value>
            std::istringstream iss(value);
            std::string subcmd;
            iss >> subcmd;

            if (subcmd == "enable") {
                pDma->setSimulationEnabled(true);
                if (pRawProducer) {
                    pRawProducer->setKafkaEnabled(false);
                }
                std::cout << "[rosMonitor] Simulation mode enabled." << std::endl;
                return "{\"status\":\"success\", \"message\":\"Simulation mode enabled.\", \"simEnabled\":true}";

            } else if (subcmd == "disable") {
                pDma->setSimulationEnabled(false);
                if (pRawProducer) {
                    pRawProducer->setKafkaEnabled(true);
                }
                std::cout << "[rosMonitor] Simulation mode disabled." << std::endl;
                return "{\"status\":\"success\", \"message\":\"Simulation mode disabled.\", \"simEnabled\":false}";

            } else if (subcmd == "status") {
                bool isEnabled = pDma->isSimulationEnabled();
                std::cout << "[rosMonitor] Simulation status: " << (isEnabled ? "enabled" : "disabled") << std::endl;
                return "{\"status\":\"success\", \"message\":\"Simulation status queried.\", \"simEnabled\":"
                       + std::string(isEnabled ? "true" : "false") + "}";

            } else if (subcmd == "interval") {
                uint64_t intervalUs;
                if (!(iss >> intervalUs)) {
                    return "{\"status\":\"error\", \"message\":\"Invalid interval format. Expected: simctrl=interval <value_us>\"}";
                }
                pDma->setSimulationPacketIntervalUs(intervalUs);
                std::cout << "[rosMonitor] Simulation interval set to " << intervalUs << " us." << std::endl;
                return "{\"status\":\"success\", \"message\":\"Simulation interval set to " + std::to_string(intervalUs) + " us.\", \"intervalUs\":"
                       + std::to_string(intervalUs) + "}";

            } else if (subcmd == "packetsize") {
                uint32_t sizeKB;
                if (!(iss >> sizeKB)) {
                    return "{\"status\":\"error\", \"message\":\"Invalid packetsize format. Expected: simctrl=packetsize <value_KB>\"}";
                }
                pDma->setSimulationPacketSizeKB(sizeKB);
                uint32_t actualSize = pDma->getSimulationPacketSizeKB();
                std::cout << "[rosMonitor] Simulation packet size set to " << actualSize << " KB." << std::endl;
                return "{\"status\":\"success\", \"message\":\"Simulation packet size set to " + std::to_string(actualSize) + " KB.\", \"packetSizeKB\":"
                       + std::to_string(actualSize) + "}";

            } else {
                return "{\"status\":\"error\", \"message\":\"Unknown simulation command. Use: enable/disable/status/interval/packetsize <value>\"}";
            }
        }
        case CommandKey::UNKNOWN:
        default: {
            return "{\"status\":\"error\", \"message\":\"Unknown command key: " + key + "\"}";
        }
    }
}

// 支持回调的 deviceCtrl 重载版本
std::string rosMonitor::deviceCtrl(const std::string& request, 
                                  void (*callback)(const std::string&, const std::string&, void*),
                                  void* user_data)
{
    std::cout << "[rosMonitor] Executing deviceCtrl with callback for command: \"" << request << "\"" << std::endl;

    std::string key, value;
    size_t eq_pos = request.find('=');
    if (eq_pos == std::string::npos) {
        return "{\"status\":\"error\", \"message\":\"Invalid command format. Expected key=value.\"}";
    }
    
    key = request.substr(0, eq_pos);
    value = request.substr(eq_pos + 1);

    CommandKey cmd_key = stringToCommandKey(key);

    // 对于读取命令，使用回调机制
    if (cmd_key == CommandKey::R_PARAM) {
        std::cout << "[rosMonitor] Read parameter command with callback: " << value << std::endl;
        // 通用读取：从 value 中提取寄存器名（第二个 token），仅用于回调标记
        {
            std::istringstream iss(value);
            std::string cmd, reg, dev;
            if (iss >> cmd && iss >> reg) {
                m_pending_read_callback.registerName = reg;
                // 可选 device
                if (iss >> dev) m_pending_read_callback.deviceId = dev; else m_pending_read_callback.deviceId.clear();
                m_pending_read_callback.callback = callback;
                m_pending_read_callback.user_data = user_data;
            }
        }
        if (pRbcp) {
            // 统一解析 read 命令；read 为自动判断，readReg/readTPX4Reg 为显式类型
            std::istringstream iss(value);
            std::string cmd, regName, deviceId = "Device1";
            if (!(iss >> cmd >> regName)) {
                m_pending_read_callback.callback = nullptr;
                return "{\"status\":\"error\", \"message\":\"Invalid read format. Expected: read <REG> [Device]\"}";
            }
            iss >> deviceId;

            int result = -1;
            if (cmd == "readClockReg") {
                m_pending_read_callback.callback = nullptr;
                return "{\"status\":\"error\", \"message\":\"Clock register direct read is not supported.\"}";
            } else if (cmd == "readReg") {
                result = pRbcp->readRegisterByName(deviceId, regName);
            } else if (cmd == "readTPX4Reg") {
                result = pRbcp->readTPX4RegisterByName(deviceId, regName);
            } else {
                result = pRbcp->readRegisterAuto(deviceId, regName);
            }

            if (result == 0) {
                return "{\"status\":\"success\", \"message\":\"Read command submitted, result via callback.\"}";
            } else {
                m_pending_read_callback.callback = nullptr;
                return "{\"status\":\"error\", \"message\":\"Failed to submit read command.\"}";
            }
        } else {
            m_pending_read_callback.callback = nullptr;
            return "{\"status\":\"error\", \"message\":\"rbcpConfig is not initialized.\"}";
        }
        if (pConfig) {
            auto value_opt = pConfig->getConfigValue(value);
            if (value_opt) {
                // 调用回调函数，传递参数名和值
                if (callback) {
                    std::cout << "[rosMonitor] Invoking callback for param: " << value << std::endl;
                    callback(value, *value_opt, user_data);
                }
                return "{\"status\":\"success\", \"message\":\"Read request processed, result sent via callback.\"}";
            } else {
                return "{\"status\":\"error\", \"message\":\"Parameter not found in configManager: " + value + "\"}";
            }
        } else {
            return "{\"status\":\"error\", \"message\":\"configManager is not initialized.\"}";
        }
    }
    
    // 对于其他命令，调用原始版本
    return deviceCtrl(request);
}
void rosMonitor::onUdpDataReceived(const std::vector<uint8_t>& data, const std::string& ip, int port) {
    // 1. 将收到的原始二进制数据格式化为十六进制字符串
    std::stringstream ss;
    ss << "From " << ip << ":" << port << " (" << data.size() << " bytes): 0x";
    ss << std::hex << std::setfill('0');
    for (const auto& byte : data) {
        ss << std::setw(2) << static_cast<int>(byte);
    }
    std::string response_str = ss.str();

    appendUdpResponseLog(response_str);
    if (shouldPrintUdpResponseToStdout()) {
        std::cout << "[rosMonitor] UDP Response: " << response_str << std::endl;
    }
    
    // 2. 检查是否有待处理的读取回调
    if (m_pending_read_callback.callback != nullptr) {
        std::cout << "[rosMonitor] Processing read callback for register: " 
                  << m_pending_read_callback.registerName << std::endl;

        rbcpConfig::RegisterReadback readback;
        std::string callback_payload;
        if (pRbcp && pRbcp->decodeRegisterReadback(data, readback)) {
            callback_payload = formatRegisterReadbackJson(
                m_pending_read_callback.deviceId,
                m_pending_read_callback.registerName,
                readback
            );
        } else {
            callback_payload = formatRegisterReadbackErrorJson(
                m_pending_read_callback.deviceId,
                m_pending_read_callback.registerName,
                readback.raw_hex.empty() ? response_str : readback.raw_hex,
                readback.message.empty() ? "failed to decode register readback" : readback.message
            );
        }

        // 调用回调函数，将结构化读回结果传递给ConfigParser
        m_pending_read_callback.callback(
            m_pending_read_callback.registerName,
            callback_payload,
            m_pending_read_callback.user_data
        );
        
        std::cout << "[rosMonitor] Callback invoked with readback: " << callback_payload << std::endl;
        
        // 清除回调信息
        m_pending_read_callback.callback = nullptr;
        m_pending_read_callback.registerName.clear();
        m_pending_read_callback.deviceId.clear();
        m_pending_read_callback.user_data = nullptr;
    }
    
    // 3. GUI stripped: skip forwarding to GUI
}
int rosMonitor::init(void* ret, void* param[]) {
    rosDevice::init();
    cout << "monitor init" << endl;
   // pConfig->loadConfig("daq", conf);
    loadSequencesFromManifest();
    if(param == NULL || param[0] == NULL) {
        cout << "monitor init param is NULL, return." << endl;
        
    }
    if(param != NULL && param[0] != NULL) {
    std::string paramStr = *static_cast<std::string*>(param[0]);
    cout<< "monitor init paramStr: " << paramStr << endl;
        
    }
    if (pRawProducer) { pRawProducer->init(); pRawProducer->configure(); }
    if (pEventProducer) { pEventProducer->init(); pEventProducer->configure(); }
    if (pEpicsServer) { pEpicsServer->start(); }

    //pDraw->initializePlot();
    std::cout<< "draw initialized." << std::endl;
    if (dataSource == "udp") {
        std::cout << "[rosMonitor::init] UDP 模式：跳过 InitDma/configDma" << std::endl;
    } else {
        pDma->InitDma();
        pDma->configDma();
    }
    pRbcp->init("192.168.0.3");
    using namespace std::placeholders; // for _1, _2, _3
    pRbcp->registerDataCallback(std::bind(&rosMonitor::onUdpDataReceived, this, _1, _2, _3));

    if (dataSource == "udp") {
        std::cout << "[rosMonitor::init] UDP 模式：先启动 rbcp 回包监听；start() 后由 UDPClient 接管 recv" << std::endl;
    } else {
        std::cout << "[rosMonitor::init] DMA 模式：启动 rbcp 回包监听" << std::endl;
    }
    pRbcp->startListening();

    // 直接给一个默认状态
    // GUI stripped: skip GUI status update
    pBuild->init();

    if(isRing) {
        for(int i=0; i<ringNum; i++) {
            (*pRing)[i]->init(ringSize[i]);
            if(ROSDEBUG) cout << "ring " << i << " size " << (*pRing)[i]->getRingSize() << endl;
        }
    }

    //pTCP->init();

    //create Threshold parameter
    pConfig->addParamInt32(0, "Threshold");
    pConfig->setOTF(0, "Threshold", 3);
    pConfig->setParamInt32(0, "Threshold", 100);
    

    stId=STID_INITIALIZED;
    return stId;
}

int rosMonitor::release(void* ret, void* param[]) {

    //pTCP->release();
    
    if(isRing) {
        for(int i=0; i<ringNum; i++) {
            (*pRing)[i]->release();
        }
    }

    pConfig->unloadConfig();
    cout << "monitor release" << endl;

    rosDevice::release();

    stId=STID_WAITING;
    return stId;
}
void rosMonitor::fetchAndUpdateGuiCommands() {
    // 检查 pGui 是否有效
    if (!pGui) {
        return;
    }

    // GUI stripped: skip command list update
}
// 按序列清单(manifest.json)加载参考数据与序列文件，并做启动自校验。
// 校验为内联集合比对：清单声明的命令路径 vs 内存中真实存在的命令；
// 失配仅告警，不阻塞启动，避免单个文件问题导致 IOC 无法拉起。
void rosMonitor::loadSequencesFromManifest() {
    const std::string device = "Device1";
    const std::string manifestPath = getConfigFilePath("manifest.json");

    std::ifstream in(manifestPath);
    if (!in.is_open()) {
        std::cerr << "[manifest][ERROR] 无法打开序列清单: " << manifestPath << std::endl;
        return;
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    in.close();

    rapidjson::Document doc;
    doc.Parse(text.c_str());
    if (doc.HasParseError() || !doc.IsObject()) {
        std::cerr << "[manifest][ERROR] 清单解析失败: " << manifestPath << std::endl;
        return;
    }

    // 1) 参考数据：加载进内存但不进下拉
    if (doc.HasMember("reference_files") && doc["reference_files"].IsArray()) {
        for (auto& v : doc["reference_files"].GetArray()) {
            if (!v.IsString()) continue;
            const std::string fname = v.GetString();
            try {
                pConfig->loadConfigFile(getConfigFilePath(fname), device);
            } catch (const std::exception& e) {
                std::cerr << "[manifest][ERROR] 参考文件加载失败 " << fname
                          << ": " << e.what() << std::endl;
            }
        }
    }

    // 2) 序列文件：逐个加载，收集声明的命令路径
    std::vector<std::string> declared;
    if (doc.HasMember("sequences") && doc["sequences"].IsArray()) {
        for (auto& item : doc["sequences"].GetArray()) {
            if (!item.IsObject()) continue;
            if (!item.HasMember("file") || !item["file"].IsString()) continue;
            const std::string fname = item["file"].GetString();
            try {
                pConfig->loadConfigFile(getConfigFilePath(fname), device);
            } catch (const std::exception& e) {
                std::cerr << "[manifest][ERROR] 序列文件加载失败 " << fname
                          << ": " << e.what() << std::endl;
                continue;
            }
            if (item.HasMember("path") && item["path"].IsString()) {
                declared.push_back(item["path"].GetString());
            }
        }
    }

    // 3) 启动自校验：清单声明 vs 内存真实命令（内联比对）
    std::vector<std::string> actual = pConfig->getCommandList(device);
    std::set<std::string> actualSet(actual.begin(), actual.end());
    std::set<std::string> declaredSet(declared.begin(), declared.end());

    int validCnt = 0, missingCnt = 0, orphanCnt = 0;
    for (const auto& d : declared) {
        if (actualSet.count(d)) {
            ++validCnt;
        } else {
            ++missingCnt;
            std::cerr << "[manifest][ERROR] 声明但未加载成功(失配): " << d << std::endl;
        }
    }
    for (const auto& a : actual) {
        if (!declaredSet.count(a)) {
            ++orphanCnt;
            std::cout << "[manifest][INFO] 内存有但清单未声明(孤儿): " << a << std::endl;
        }
    }
    std::cout << "[manifest] 清单 " << declared.size()
              << " 条，有效 " << validCnt
              << " 条，失配 " << missingCnt
              << " 条，孤儿 " << orphanCnt << " 条" << std::endl;
}
int rosMonitor::configure(void* ret, void* param[]) {
    cout << "monitor configure" << endl;

    // 检查参数是否为空
    if (param == nullptr || param[0] == nullptr) {
        cout << "configure: no config parameter, applying default DAQ configuration." << endl;
        if(isConfigured == false) {
            rosDevice::configure();
        }
        isConfigured = true;
        stId=STID_READY;
        return stId;
    }

    std::string paramStr = *static_cast<std::string*>(param[0]);
    size_t firstNonSpace = paramStr.find_first_not_of(" \t");
    if (firstNonSpace != std::string::npos) {
        paramStr = paramStr.substr(firstNonSpace);
    }
    size_t lastNonSpace = paramStr.find_last_not_of(" \t");
    if (lastNonSpace != std::string::npos) {
        paramStr = paramStr.substr(0, lastNonSpace + 1);
    }

    if (paramStr.empty() || paramStr == "a" || paramStr == "default") {
        cout << "configure: applying default DAQ configuration." << endl;
        if(isConfigured == false) {
            rosDevice::configure();
        }
        isConfigured = true;
        stId=STID_READY;
        return stId;
    }
    
    // 查找等号 '=' 分隔符的位置
    size_t delimiterPos = paramStr.find('=');

    // 如果找到了分隔符，则按键值对处理
    if (delimiterPos != std::string::npos) {
        // 提取键和值
        std::string key = paramStr.substr(0, delimiterPos);
        std::string value = paramStr.substr(delimiterPos + 1);

        // 检查键是否为 "File"
        if (key == "File") {
            // 定义基础路径
            const std::string basePath = getConfigBasePath();
            
            // 值就是文件名
            std::string filename = value;
            
            // 拼接成完整路径
            std::string fullPath = joinPath(basePath, filename);
            
            cout << "Command recognized: Load config file." << endl;
            cout << "Loading: " << fullPath << endl;
            
            // 调用 pConfig 加载文件
            pConfig->loadConfigFile(fullPath, "Device1");
            cout << "Config file loaded. Updating GUI command list..." << endl;
            fetchAndUpdateGuiCommands();
            // 文件加载成功，设置状态并返回
            stId = STID_READY;
            return stId;
        }
    }

    // 如果参数不是 "File=..." 格式，则执行原有的配置逻辑
    cout << "Not a file load command. Calling rbcp configure with param: " << paramStr << endl;   
    int rbcp_rc = pRbcp->configure(paramStr);
    if (rbcp_rc < 0) {
        std::cerr << "monitor configure: rbcp configure failed." << std::endl;
        return -1;
    }

    if(isConfigured == false) {
        rosDevice::configure();

        //pTCP->configure();
        // pDma->configDma();

        tmpInt = 0;
        // pConfig->getParamInt32(0, "MetaOn", tmpInt);
        // if(MONITORDEBUG) cout << "rosMonitor param MetaOn: " << tmpInt << endl;
        // if(tmpInt != 0)
        //     isMetaOn = 1;
        // else
        //     isMetaOn = 0;

        // isMetaOn = 0;
        // topicSelect = "event";

        // if(topicSelect=="event" || topicSelect=="both") {
        //     //pPacker->configure();
        //     if(isMetaOn == 1)
        //         //pMetaKafka->configure();
        // }
        // if(topicSelect=="raw" || topicSelect=="both") { 
        //    // pRawKafka->configure(); 
        // }
    }

    isConfigured = true;
    stId=STID_READY;
    return stId;
}

// int rosMonitor::configure(void* ret, void* param[]) {
//     cout << "monitor configure" << endl;

//     std::string paramStr = *static_cast<std::string*>(param[0]);
//     cout << "call rbcp configure" << endl;   
//     pRbcp->configure(paramStr);
//     if(isConfigured == false) {
//         rosDevice::configure();

//         //pTCP->configure();
//         pDma->configDma();

//         tmpInt = 0;
//         pConfig->getParamInt32(0, "MetaOn", tmpInt);
//         if(MONITORDEBUG) cout << "rosMonitor param MetaOn: " << tmpInt << endl;
//         if(tmpInt != 0)
//             isMetaOn = 1;
//         else
//             isMetaOn = 0;

//         /*
//         tmpString = "";
//         pConfig->getParamString(0, "TopicSet", tmpString);
//         if(ROSDEBUG) cout << "rosDevice param TopicSet: " << tmpString << endl;
//         if(tmpString != "")
//             topicSelect = tmpString;
//         else
//             topicSelect = TOPICSET;
//         */
//         isMetaOn = 0;
//         topicSelect = "event";

//         if(topicSelect=="event" || topicSelect=="both") {
//             pPacker->configure();
//            // pBuilder->configure();
//           //  pEventKafka->configure();
//             if(isMetaOn == 1)
//                 pMetaKafka->configure();
//         }
//         if(topicSelect=="raw" || topicSelect=="both") { 
//            // pRawKafka->configure(); 
//         }
//     }


//     isConfigured = true;

//     stId=STID_READY;
//     return stId;
// }

int rosMonitor::exit(void* ret, void* param[]) {
    cout << "monitor exit" << endl;

    // if(topicSelect=="raw" || topicSelect=="both") {
    //     pRawKafka->exit();
    // }
    // if(topicSelect=="event" || topicSelect=="both") {
    //     pEventKafka->exit();
    //     if(isMetaOn == 1)
    //         pMetaKafka->exit();
    // }

    if(topicSelect=="raw" || topicSelect=="both") {
        if (pRawProducer) pRawProducer->exit();
    }
    if(topicSelect=="event" || topicSelect=="both") {
        if (pEventProducer) pEventProducer->exit();
        if(isMetaOn == 1 && pMetaProducer) {
            pMetaProducer->exit();
        }
    }

    if(isRing) {
        for(int i=0; i<ringNum; i++) {
            (*pRing)[i]->clear();
        }
    }
    rosDevice::exit();

    stId=STID_INITIALIZED;
    return stId;
}

int rosMonitor::start(void* ret, void* param[]) {
    cout << "monitor start" << endl;
    if(topicSelect=="event" || topicSelect=="both") {
       // pEventKafka->start();
        //if(isMetaOn == 1)
           // pMetaKafka->start();
       // pBuild->start();
       // pPacker->start();
    }
    if(topicSelect=="raw" || topicSelect=="both") {
       // pRawKafka->start();
    }
    if (dataSource == "udp") {
        if (pRbcp) {
            pRbcp->stopListening();
        }
        pUdp->start();
        if (pRbcp) {
            pRbcp->setExternalReceiverActive(true);
        }
    } else {
        pDma->start();
    }
    //pTCP->start();
    pPacker->start();
    pRbcp->start();
   // pDma->start();
    pBuild->start();
    if (pDispatcher) {
        pDispatcher->start();
    }
    if (pHeatmapController) {
        pHeatmapController->startAcquisition();
    }
    std::cout<<"finsh start"<<std::endl;
    stId=STID_RUNNING;
    return stId;
}

int rosMonitor::stop(void* ret, void* param[]) {
    cout << "monitor stop" << endl;
    if (dataSource == "udp") {
        pUdp->stop();
        if (pRbcp) {
            pRbcp->setExternalReceiverActive(false);
            pRbcp->startListening();
        }
    } else {
        pDma->stop();
    }
    if (pDispatcher) {
        pDispatcher->stop();
    }
    if (pHeatmapController) {
        pHeatmapController->stopAcquisition();
    }
    pRbcp->stop();
    pBuild->stop();
    //pTCP->stop();
    pPacker->stop();

    // "stop=丢弃 in-flight"：所有线程已退出，清掉跨 cycle 携带的累积统计（直方图）。
    // 注意：dataRing/cudaRing 这类 ring buffer 的内部读写指针**不要**在这里强清——
    // 各组件 start() 时的队列 reset + DataDispatcher 计数器归零已经让流水线"逻辑上"
    // 从 0 重新开始，ring 内的旧字节会被下一轮新数据自然覆盖。强清 ring 反而会与
    // dataPacker 内部缓存的 packet.ptr（指向 ring 内）产生悬挂指针，触发崩溃。
    if (pHeatmapController) {
        pHeatmapController->reset();
    }
    // if(topicSelect=="event" || topicSelect=="both") {
    //     pPacker->stop();
    //     //pBuilder->stop();
    //     //pEventKafka->stop();
    //     if(isMetaOn == 1)
    //        // pMetaKafka->stop();
    // }
    // if(topicSelect=="raw" || topicSelect=="both") {
    //     //pRawKafka->stop();
    // }

    stId=STID_READY;
    return stId;
}
