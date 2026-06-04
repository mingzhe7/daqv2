#include <unistd.h>

#include "rbcpConfig.h"
#include "monitorCommon.h"
#include <iomanip>
#include <chrono>
#include <sstream>
#include <cctype>
#include <optional>

namespace {

uint32_t readUint32Be(const std::vector<uint8_t>& data, size_t offset) {
    return (static_cast<uint32_t>(data[offset]) << 24) |
           (static_cast<uint32_t>(data[offset + 1]) << 16) |
           (static_cast<uint32_t>(data[offset + 2]) << 8) |
           static_cast<uint32_t>(data[offset + 3]);
}

std::string bytesToHex(const std::vector<uint8_t>& data) {
    std::ostringstream os;
    os << std::hex << std::setfill('0');
    for (uint8_t byte : data) {
        os << std::setw(2) << static_cast<int>(byte);
    }
    return os.str();
}

const char* ackTypeName(rbcpConfig::AckType type) {
    switch (type) {
        case rbcpConfig::AckType::TPX4: return "TPX4";
        case rbcpConfig::AckType::REGISTER: return "APB/REGISTER";
        case rbcpConfig::AckType::CLOCK: return "CLOCK";
        default: return "UNKNOWN";
    }
}

bool isAckFrameHeader(uint32_t header) {
    return header == 0xaabbccdd ||
           header == 0x11223344 ||
           header == 0xb0b0b0b0;
}

std::string wordsToHexValue(const std::vector<uint32_t>& words) {
    if (words.empty()) {
        return "0x0";
    }

    std::ostringstream os;
    os << "0x" << std::hex << std::setfill('0');
    for (uint32_t word : words) {
        os << std::setw(8) << word;
    }
    return os.str();
}

std::string formatMask16(uint16_t mask) {
    std::ostringstream os;
    os << "0x" << std::hex << std::setw(4) << std::setfill('0') << mask;
    return os.str();
}

std::string trimCopy(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch);
    });
    if (first == value.end()) {
        return "";
    }
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return std::isspace(ch);
    }).base();
    return std::string(first, last);
}

bool isHexAddressLiteral(const std::string& value) {
    std::string text = trimCopy(value);
    if (text.empty()) {
        return false;
    }
    if (text.rfind("0x", 0) == 0 || text.rfind("0X", 0) == 0) {
        if (text.size() <= 2) {
            return false;
        }
        return std::all_of(text.begin() + 2, text.end(), [](unsigned char ch) {
            return std::isxdigit(ch);
        });
    }
    return std::all_of(text.begin(), text.end(), [](unsigned char ch) {
        return std::isxdigit(ch);
    });
}

std::optional<uint16_t> parseHexAddressLiteral(const std::string& value) {
    if (!isHexAddressLiteral(value)) {
        return std::nullopt;
    }

    std::string text = trimCopy(value);
    if (text.rfind("0x", 0) == 0 || text.rfind("0X", 0) == 0) {
        text = text.substr(2);
    }

    try {
        unsigned long address = std::stoul(text, nullptr, 16);
        if (address > 0xffff) {
            return std::nullopt;
        }
        return static_cast<uint16_t>(address);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<size_t> findTpx4PayloadBytesByAddress(const std::shared_ptr<config::configNode>& registersMapNode,
                                                    uint16_t address) {
    if (!registersMapNode) {
        return std::nullopt;
    }

    for (const auto& childPair : registersMapNode->getChildren()) {
        const auto& registerDefNode = childPair.second;
        if (!registerDefNode) {
            continue;
        }

        auto addrNode = registerDefNode->getChild("address");
        auto sizeNode = registerDefNode->getChild("size_bits");
        if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString() ||
            !sizeNode || !sizeNode->getValue() || !sizeNode->getValue()->IsNumber()) {
            continue;
        }

        try {
            uint16_t reg_addr = static_cast<uint16_t>(
                std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
            if (reg_addr != address) {
                continue;
            }

            int size_bits = sizeNode->getValue()->GetInt();
            if (size_bits <= 0) {
                return std::nullopt;
            }
            return static_cast<size_t>((size_bits + 7) / 8);
        } catch (const std::exception&) {
            continue;
        }
    }

    return std::nullopt;
}

} // namespace


CommandType stringToCommandType(const std::string& cataName) {
    if (cataName.length() < 3) {
        return CommandType::UNKNOWN;
    }
    std::string prefix = cataName.substr(0, 3);
    if (prefix == "Reg") return CommandType::REGISTER_CONFIG;
    if (prefix == "TPX") return CommandType::TPX4_CONFIG;
    if (prefix == "CLK") return CommandType::CLOCK_CONFIG;
    return CommandType::UNKNOWN;
}


using namespace std;

rbcpConfig::rbcpConfig() : rbcpConfigBase() {
    // pConfig 在基类构造函数中已经通过 getInstance() 初始化

    // 初始化 TPX4 命令的默认参数
    this->tpx4_id = 0x0001;      // 默认的 tpx4 设备ID
    this->sync_header = 0xAA;    // 默认的同步头
    this->chip_id = 0;           // 默认的芯片ID
    this->rw_flag = false;       // 默认操作为写 (false)
}

rbcpConfig::~rbcpConfig() {
    stopListening();
}
// rbcpConfig.cpp
int rbcpConfig::set(uint16_t tpx4ID, uint8_t syncHeader, uint16_t chipID, bool rwFlagIsRead) {
    this->tpx4_id = tpx4ID;
    this->sync_header = syncHeader;
    this->chip_id = chipID;
    this->rw_flag = rwFlagIsRead; // 注意这里参数名是 rwFlagIsRead，赋值给 this->rw_flag
    std::cout << "rbcpConfig::set() -> TPX4 参数已更新: ID=" << tpx4ID
              << ", SyncHeader=0x" << std::hex << static_cast<int>(syncHeader) << std::dec
              << ", ChipID=" << chipID
              << ", RWFlagIsRead=" << rwFlagIsRead << std::endl;
    return 0;
}
int rbcpConfig::init(const std::string& /*param*/) {
    if (pUdpSocket_ && pUdpSocket_->isInitialized()) {
        std::cout << "rbcpConfig::init(): UDP 套接字已初始化，跳过重复初始化。" << std::endl;
        return 0;
    }

    // 网络参数取自成员变量：默认值（192.168.0.3:6666 / 本地 8080）保留向后兼容，
    // 由 rosMonitor 在构造时通过 setNetworkParams(...) 从 config.json 的 udp 段覆盖。
    const std::string& target_ip       = net_target_ip_;
    int                target_port     = net_target_port_;
    int                local_listen_port = net_local_listen_port_;

    try {
        pUdpSocket_ = std::make_unique<UdpSocket>(target_ip, target_port, local_listen_port);
        if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
            std::cerr << "错误：UDP 套接字初始化失败。\n";
            pUdpSocket_.reset();
            return -1;
        }
        std::cout << "UdpSocket 成功初始化。\n"
                  << "  -> 默认发送目标: " << target_ip << ":" << target_port << "\n"
                  << "  -> 本地监听端口: " << local_listen_port << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "创建 UdpSocket 时发生异常: " << e.what() << std::endl;
        return -1;
    }
    return 0;
}


int rbcpConfig::start() {
    std::cout << "rbcpConfig::start() called - no specific action implemented." << std::endl;
    return 0;
}

int rbcpConfig::stop() {
    stopListening();
    std::cout << "rbcpConfig::stop() called - listening stopped." << std::endl;
    return 0;
}

int rbcpConfig::configure(const std::string& param) {
    std::cout << "\nrbcpConfig::configure() called with parameter: \"" << param << "\"" << std::endl;
    auto setFailureSummary = [this](const std::string& message) {
        last_command_ack_summary_ = CommandAckSummary{};
        last_command_ack_summary_.success = false;
        last_command_ack_summary_.message = message;
    };

    last_command_ack_summary_ = CommandAckSummary{};
    last_command_ack_summary_.message = "sequence not executed";

    std::string commandPath = param;
    size_t first_non_space = commandPath.find_first_not_of(" \t");
    if (first_non_space != std::string::npos) {
        commandPath = commandPath.substr(first_non_space);
    }
    // Backward compatibility with the older rosMonitor command style:
    // "x Device1.TPX-0001.Init" -> "Device1.TPX-0001.Init".
    if (commandPath.size() > 2 &&
        (commandPath[0] == 'x' || commandPath[0] == 'w' || commandPath[0] == 'r') &&
        (commandPath[1] == ' ' || commandPath[1] == '\t')) {
        commandPath = commandPath.substr(2);
        first_non_space = commandPath.find_first_not_of(" \t");
        if (first_non_space != std::string::npos) {
            commandPath = commandPath.substr(first_non_space);
        }
    }

    // 1. 解析 'deviceName.TYPE.action' 格式的字符串
    size_t first_dot_pos = commandPath.find('.');
    if (first_dot_pos == std::string::npos) {
        setFailureSummary("invalid sequence format: expected Device.Type.Action");
        return -1;
    }
    std::string deviceName = commandPath.substr(0, first_dot_pos);

    size_t second_dot_pos = commandPath.find('.', first_dot_pos + 1);
    if (second_dot_pos == std::string::npos) {
        setFailureSummary("invalid sequence format: expected Device.Type.Action");
        return -1;
    }
    
    std::string commandCataName = commandPath.substr(first_dot_pos + 1, second_dot_pos - (first_dot_pos + 1));
    std::string actionName = commandPath.substr(second_dot_pos + 1);

    if (deviceName.empty() || commandCataName.empty() || actionName.empty()) {
        setFailureSummary("invalid sequence format: device, command type, or action is empty");
        return -1;
    }
    
    std::cout << "解析结果 -> 设备名: " << deviceName 
              << ", 命令类型前缀: " << commandCataName 
              << ", 执行动作: " << actionName << std::endl;

    if (pConfig == nullptr) {
        std::cerr << "错误：pConfig 未初始化。\n";
        setFailureSummary("config manager is not initialized");
        return -1;
    }
    
    CommandList generatedPackets = buildAndPackageCommands(deviceName, commandCataName, actionName);

    if (generatedPackets.empty() && !(typeid(commandCataName) == typeid(std::string) && commandCataName == "TPX" && actionName == "SomeActionWithoutPackets")) { // 示例：允许某些特定TPX动作不生成包
        std::cout << "未生成任何命令包，或在处理过程中发生错误（也可能是该动作无需生成包）。\n";
        // 根据业务逻辑决定是返回0还是-1
    }

    std::cout << "\n>>>>>> configure 函数收到的最终命令包列表 <<<<<<\n";
    int packet_num = 1;
    for (const auto& command : generatedPackets) {
        std::visit(
            [&packet_num](auto&& arg) {
                using T = std::decay_t<decltype(arg)>;
                if constexpr (std::is_same_v<T, CommandPacket>) {
                    std::cout << "包 #" << packet_num++ << " (大小: " << arg.size() << " 字节) -> 数据 (大端序): 0x";
                    for (const auto& byte : arg) {
                        std::cout << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
                    }
                    std::cout << std::dec << std::endl;
                } else if constexpr (std::is_same_v<T, DelayCommand>) {
                    std::cout << "延时命令 #" << packet_num++ << " -> " << arg.microseconds << " 微秒" << std::endl;
                }
            },
            command
        );
    }

    if (generatedPackets.empty()) {
        std::cout << "未生成任何命令包，或在处理过程中发生错误。\n";
        setFailureSummary("no command packets generated");
        return -1;
    }

     if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP 发送器未初始化或初始化失败，无法发送命令。\n";
        setFailureSummary("UDP sender is not initialized");
        return -1;
    }

    std::cout << "\n>>>>>> configure 函数准备按 Qt 风格逐包发送命令 <<<<<<\n";
    if (!sendCommandsWithAck(generatedPackets)) {
        std::cout << "UDP发送过程中存在问题。\n";
        return -1;
    }
    if (last_command_ack_summary_.success) {
        std::cout << "所有命令包均已发送，TPX4 命令已确认。\n";
    } else {
        std::cout << "命令序列已发送完成，但存在 TPX4 ACK 超时或错误。详情见序列结果。\n";
    }
    std::cout << ">>>>>> UDP发送/Qt风格确认处理完毕 <<<<<<\n";
    
    return 0;
}
void rbcpConfig::updateTpx4IdFrom(const std::string& commandCataName) {
    size_t hyphen_pos = commandCataName.find('-');
    
    // 如果没有找到'-'，说明是旧格式或无需解析，直接返回
    if (hyphen_pos == std::string::npos) {
        return;
    }

    std::string id_str = commandCataName.substr(hyphen_pos + 1);
    if (id_str.empty()) {
        std::cerr << "警告：'" << commandCataName << "' 中的 '-' 后面没有ID。将使用当前ID。\n";
        return;
    }

    try {
        // 使用 stoul 将16进制字符串转换为 uint16_t
        uint16_t parsed_id = static_cast<uint16_t>(std::stoul(id_str, nullptr, 2));
        this->tpx4_id = parsed_id; // 更新成员变量 tpx4_id
        std::cout << "  > 从 '" << commandCataName << "' 中成功解析并设置 TPX4 ID: 0x" << std::hex << this->tpx4_id << std::dec << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "警告：无法将 '" << id_str << "' 解析为有效的 TPX4 ID。将使用当前ID (0x"
                  << std::hex << this->tpx4_id << std::dec << ")。错误: " << e.what() << std::endl;
    }
}
std::vector<std::pair<std::string, std::shared_ptr<config::configNode>>> 
getSortedChildrenByIndex(const std::shared_ptr<config::configNode>& parentNode) 
{
    if (!parentNode) {
        return {}; // 如果父节点为空，返回空列表
    }

    const auto& childrenMap = parentNode->getChildren();
    std::vector<std::pair<std::string, std::shared_ptr<config::configNode>>> sortedChildren(childrenMap.begin(), childrenMap.end());

    // 假设键名固定为 "index<数字>" 格式进行排序
    std::sort(sortedChildren.begin(), sortedChildren.end(),
        [](const auto& a, const auto& b) {
            try {
                // "index" 字符串长度为5
                return std::stoi(a.first.substr(5)) < std::stoi(b.first.substr(5));
            } catch (const std::exception&) {
                // 如果格式不符或解析失败，则按原始字符串顺序比较
                return a.first < b.first;
            }
        });

    return sortedChildren;
}
std::vector<uint8_t> hexStringToBytes(const std::string& hex) {
    std::vector<uint8_t> bytes;
    std::string hexStr = hex;

    // 如果有 "0x" 或 "0X" 前缀，则移除
    if (hexStr.rfind("0x", 0) == 0 || hexStr.rfind("0X", 0) == 0) {
        hexStr = hexStr.substr(2);
    }

    // 如果长度为奇数，在前面补一个'0'，以凑成偶数个字符
    if (hexStr.length() % 2 != 0) {
        hexStr = "0" + hexStr;
    }

    bytes.reserve(hexStr.length() / 2);
    for (size_t i = 0; i < hexStr.length(); i += 2) {
        try {
            std::string byteString = hexStr.substr(i, 2);
            // 将两个十六进制字符转换为一个字节
            uint8_t byte = static_cast<uint8_t>(std::stoul(byteString, nullptr, 16));
            bytes.push_back(byte);
        } catch (const std::exception& e) {
            throw std::runtime_error("无效的十六进制字符串: " + hex);
        }
    }
    return bytes;
}
CommandList rbcpConfig::buildAndPackageCommands(const std::string& deviceName,
                                          const std::string& commandCataName,
                                          const std::string& actionName) {

    std::cout << "======== 开始为设备 '" << deviceName << "' 构建命令包，类型：'" << commandCataName << "', 动作：'" << actionName << "' ========\n";

    CommandList packagedCommands;
    CommandType type = stringToCommandType(commandCataName);
    updateTpx4IdFrom(commandCataName);
    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return packagedCommands;
    }

    auto commandCataNode = deviceRoot->getChild(commandCataName);
    if (!commandCataNode) {
        std::cerr << "错误：找不到命令类别节点 '" << commandCataName << "'\n";
        return packagedCommands;
    }

    try {
        switch (type) {
            case CommandType::TPX4_CONFIG: {
                std::cout << "处理 TPX4 配置命令...\n";

                auto registersMapNode = deviceRoot->getChild("registersMap");
                if (!registersMapNode) {
                    std::cerr << "错误：TPX4配置命令需要一个 'registersMap' 节点用于查找寄存器定义。\n";
                    return packagedCommands;
                }

                auto actionNode = commandCataNode->getChild(actionName);
                if (!actionNode) {
                    std::cerr << "错误：在 '" << commandCataName << "'下找不到动作节点 '" << actionName << "'。\n";
                    return packagedCommands;
                }

                auto sortedChildren = getSortedChildrenByIndex(actionNode);

                for (const auto& indexPair : sortedChildren) {
                    const auto& commandNode = indexPair.second;
                    if (commandNode->getChildren().empty()) continue;

                    // --- Handle delay commands ---
                    auto delayNode = commandNode->getChild("delay");
                    if (delayNode && delayNode->getValue() && delayNode->getValue()->IsNumber()) {
                        unsigned int delay_us = delayNode->getValue()->GetUint();
                        packagedCommands.emplace_back(DelayCommand{delay_us});
                        std::cout << "  > (TPX4) 添加了延时命令: " << delay_us << " 微秒\n";
                        continue;
                    }
                    
                    // ---  Look for and process the "R/W" flag ---
                    auto rwNode = commandNode->getChild("R/W");
                    if (rwNode && rwNode->getValue() && rwNode->getValue()->IsString()) {
                        std::string rwValue = rwNode->getValue()->GetString();
                        if (rwValue == "Read") {
                            this->rw_flag = true;
                        } else if (rwValue == "Write") {
                            this->rw_flag = false;
                        } else {
                            std::cerr << "警告: 无效的 'R/W' 值 '" << rwValue << "'。将使用当前设置 ("
                                      << (this->rw_flag ? "Read" : "Write") << ").\n";
                        }
                        std::cout << "  > (TPX4) 根据配置文件设置 R/W 标志为: "
                                  << (this->rw_flag ? "Read (true)" : "Write (false)") << std::endl;
                    }

                    // Find the actual register command, excluding "R/W"
                    std::string registerName;
                    std::shared_ptr<config::configNode> fieldsToSetNode = nullptr;
                    for (const auto& childPair : commandNode->getChildren()) {
                        if (childPair.first != "R/W" && childPair.first != "delay") {
                             registerName = childPair.first;
                             fieldsToSetNode = childPair.second;
                             break;
                        }
                    }

                    if (registerName.empty() || !fieldsToSetNode) {
                         std::cerr << "警告：在 '" << indexPair.first << "' 中未找到有效的寄存器命令。\n";
                         continue;
                    }

                    auto registerDefNode = registersMapNode->getChild(registerName);
                    if (!registerDefNode) {
                        std::cerr << "警告：在 'registersMap' 中找不到寄存器 '" << registerName << "' 的定义。\n";
                        continue;
                    }

                    auto addrNode = registerDefNode->getChild("address");
                    auto sizeNode = registerDefNode->getChild("size_bits");
                    if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString() ||
                        !sizeNode || !sizeNode->getValue() || !sizeNode->getValue()->IsNumber()) {
                        std::cerr << "警告：寄存器 '" << registerName << "' 的定义不完整。\n";
                        continue;
                    }

                    int size_bits = sizeNode->getValue()->GetInt();
                    if (size_bits <= 0) {
                        std::cerr << "警告：寄存器 '" << registerName << "' 的 size_bits 无效。跳过。\n";
                        continue;
                    }

                    uint16_t reg_addr;
                    try {
                         reg_addr = static_cast<uint16_t>(std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
                    } catch (const std::exception&) {
                        std::cerr << "警告：转换寄存器 '" << registerName << "' 地址失败。跳过。\n";
                        continue;
                    }

                    size_t num_payload_bytes = (size_bits + 7) / 8;
                    std::vector<uint8_t> payload(num_payload_bytes, 0);

                    auto allFieldNode = fieldsToSetNode->getChild("ALL");
                    if (allFieldNode && allFieldNode->getValue() && allFieldNode->getValue()->IsString()) {
                        std::string hexValueStr = allFieldNode->getValue()->GetString();
                        std::vector<uint8_t> parsed_bytes = hexStringToBytes(hexValueStr);

                        if (parsed_bytes.size() > num_payload_bytes) {
                            throw std::runtime_error("寄存器 '" + registerName + "' 的 'ALL' 字段值长度 ("
                                                     + std::to_string(parsed_bytes.size()) + "字节) 超出其定义大小 ("
                                                     + std::to_string(num_payload_bytes) + "字节)。");
                        }
                        
                        std::copy(parsed_bytes.begin(), parsed_bytes.end(),
                                  payload.begin() + (num_payload_bytes - parsed_bytes.size()));

                    } else {
                        auto fieldsDefNodeInMap = deviceRoot->getChild("registersMap")->getChild(registerName)->getChild("fields");
                        if (!fieldsDefNodeInMap) {
                            std::cerr << "警告：找不到寄存器 '" << registerName << "' 的字段定义。跳过。\n";
                            continue;
                        }

                        for (const auto& fieldPair : fieldsToSetNode->getChildren()) {
                            const std::string& fieldName = fieldPair.first;
                            if (fieldName == "ALL") continue;

                            const auto& fieldValueNode = fieldPair.second;
                            

                            uint64_t fieldValue;
                            if (!fieldValueNode || !fieldValueNode->getValue()) {
                                std::cerr << "警告：字段 '" << fieldName << "' 值节点无效。跳过。\n";
                                continue;
                            }

                            if (fieldValueNode->getValue()->IsNumber()) {
                                // 如果是数字，直接获取
                                fieldValue = fieldValueNode->getValue()->GetUint64();
                            } else if (fieldValueNode->getValue()->IsString()) {
                                // 如果是字符串，尝试按十六进制解析
                                std::string strValue = fieldValueNode->getValue()->GetString();
                                try {
                                    // 使用 stoull 解析，基数0可以自动处理 "0x" 前缀
                                    fieldValue = std::stoull(strValue, nullptr, 0);
                                } catch (const std::exception& e) {
                                    std::cerr << "警告：无法将字段 '" << fieldName << "' 的字符串值 '" << strValue << "' 解析为数字。错误: " << e.what() << "。跳过。\n";
                                    continue;
                                }
                            } else {
                                // 如果既不是数字也不是字符串，则为无效类型
                                std::cerr << "警告：字段 '" << fieldName << "' 的值既不是数字也不是字符串。跳过。\n";
                                continue;
                            }


                            auto fieldDefNode = fieldsDefNodeInMap->getChild(fieldName);
                            if (!fieldDefNode || !fieldDefNode->getValue() || !fieldDefNode->getValue()->IsString()) {
                                std::cerr << "警告：找不到字段 '" << fieldName << "' 的定义。跳过。\n";
                                continue;
                            }

                            std::string bit_range_str = fieldDefNode->getValue()->GetString();
                            std::pair<int, int> bit_info = parse_bits(bit_range_str);

                            if (bit_info.first + bit_info.second > 64) {
                                uint64_t max_field_value = (bit_info.second >= 64) ? UINT64_MAX : ((1ULL << bit_info.second) - 1);
                                fieldValue &= max_field_value;

                                int start_bit = bit_info.first;
                                for (int bit_idx = 0; bit_idx < bit_info.second && bit_idx < 64; ++bit_idx) {
                                    if ((fieldValue & (1ULL << bit_idx)) != 0) {
                                        int target_bit = start_bit + bit_idx;
                                        int byte_pos = num_payload_bytes - 1 - (target_bit / 8);
                                        int bit_pos = target_bit % 8;

                                        if (byte_pos >= 0 && static_cast<size_t>(byte_pos) < payload.size()) {
                                            payload[byte_pos] |= (1 << bit_pos);
                                        }
                                    }
                                }
                            } else {
                                uint64_t mask = (bit_info.second >= 64) ? UINT64_MAX : (1ULL << bit_info.second) - 1;
                                uint64_t value_to_place = (fieldValue & mask) << bit_info.first;

                                for (size_t i = 0; i < 8 && (i * 8 < static_cast<size_t>(size_bits)); ++i) {
                                    int current_byte_pos = num_payload_bytes - 1 - i;
                                    if (current_byte_pos >= 0 && static_cast<size_t>(current_byte_pos) < payload.size()) {
                                        payload[current_byte_pos] |= static_cast<uint8_t>(value_to_place >> (i * 8));
                                    }
                                }
                            }
                        }
                    }
                    // This `update` call already uses `this->rw_flag`, so it automatically picks up the new setting
                    TPX4ConfigCommand cmd;
                    cmd.update(reg_addr, payload, tpx4_id, sync_header, chip_id, rw_flag);
                    packagedCommands.emplace_back(cmd.pack());
                }
                break;
            }

            case CommandType::REGISTER_CONFIG:
            case CommandType::CLOCK_CONFIG: {
                std::string typeStr = (type == CommandType::REGISTER_CONFIG) ? "Register" : "Clock";
                std::cout << "处理 " << typeStr << " 配置命令...\n";

                auto actionObjectNode = commandCataNode->getChild(actionName);
                if (!actionObjectNode) {
                    std::cerr << "错误：在类别 '" << commandCataName << "' 下找不到动作对象节点 '" << actionName << "'。\n";
                    return packagedCommands;
                }
                
                auto sortedChildren = getSortedChildrenByIndex(actionObjectNode);

                for (const auto& entryPair : sortedChildren) {
                    const std::string& commandKey = entryPair.first;
                    const auto& commandDetailsNode = entryPair.second;

                    if (!commandDetailsNode) {
                        std::cerr << "警告：命令条目 '" << commandKey << "' 的节点无效。跳过。\n";
                        continue;
                    }
                    auto delayNode = commandDetailsNode->getChild("delay");            
                    if (delayNode && delayNode->getValue() && delayNode->getValue()->IsNumber()) {
                        unsigned int delay_us = delayNode->getValue()->GetUint();
                        packagedCommands.emplace_back(DelayCommand{delay_us});
                        std::cout << "  > (" << typeStr << ") 添加了延时命令: " << delay_us << " 微秒\n";
                        continue; // Skip to next item in the loop
                    }
                    
                    // --- NEW: Look for and process the "R/W" flag ---
                    auto rwNode = commandDetailsNode->getChild("R/W");
                    if (rwNode && rwNode->getValue() && rwNode->getValue()->IsString()) {
                        std::string rwValue = rwNode->getValue()->GetString();
                         if (rwValue == "Read") {
                            this->rw_flag = true;
                        } else if (rwValue == "Write") {
                            this->rw_flag = false;
                        } else {
                            std::cerr << "警告: 无效的 'R/W' 值 '" << rwValue << "'。将使用当前设置 ("
                                      << (this->rw_flag ? "Read" : "Write") << ").\n";
                        }
                        std::cout << "  > (" << typeStr << ") 根据配置文件设置 R/W 标志为: "
                                  << (this->rw_flag ? "Read (true)" : "Write (false)") << std::endl;
                    }

                    auto addressChildNode = commandDetailsNode->getChild("address");
                    auto dataChildNode = commandDetailsNode->getChild("data");

                    if (!addressChildNode || !addressChildNode->getValue() || !addressChildNode->getValue()->IsString() ||
                        !dataChildNode || !dataChildNode->getValue() || !dataChildNode->getValue()->IsString()) {
                        std::cerr << "警告：命令条目 '" << commandKey << "' 在 '" << commandCataName << "." << actionName
                                  << "' 中缺少 'address' 或 'data' 字段。跳过。\n";
                        continue;
                    }

                    std::string address_str = addressChildNode->getValue()->GetString();
                    std::cout<<""<<"address_str: "<<address_str<<std::endl;
                    std::string data_str = dataChildNode->getValue()->GetString();
                    std::cout<<""<<"data_str: "<<data_str<<std::endl;
                    uint16_t address_val;

                    try {
                        address_val = static_cast<uint16_t>(std::stoul(address_str, nullptr, 16));
                    } catch (const std::exception& e) {
                        std::cerr << "警告：转换命令条目 '" << commandKey << "' 的地址 ('" << address_str << "') 失败: " << e.what() << "。跳过。\n";
                        continue;
                    }

                    if (type == CommandType::REGISTER_CONFIG) {
                        RegisterConfigCommand cmd;
                        uint32_t data_val;
                        try {
                            data_val = static_cast<uint32_t>(std::stoul(data_str, nullptr, 16));
                        } catch (const std::exception& e) {
                            std::cerr << "警告：转换命令条目 '" << commandKey << "' 的数据 ('" << data_str << "') 失败: " << e.what() << "。跳过。\n";
                            continue;
                        }
                        // --- MODIFIED: Use rw_flag to determine the operation type (1 for read, 0 for write) ---
                        uint16_t op_type = (this->rw_flag ? 1 : 0);
                        std::cout<<"address_val: 0x"<<std::hex<<address_val<<std::dec
                                 <<", data_val: 0x"<<std::hex<<data_val<<std::dec
                                 <<", op_type: "<<op_type<<std::endl;
                        cmd.update(address_val, data_val, op_type);
                        packagedCommands.emplace_back(cmd.pack());
                    } else { // CLOCK_CONFIG
                        ClockChipConfigCommand cmd;
                        uint8_t data_val;
                        try {
                            data_val = static_cast<uint8_t>(std::stoul(data_str, nullptr, 0));
                        } catch (const std::exception& e) {
                            std::cerr << "警告：转换命令条目 '" << commandKey << "' 的数据 ('" << data_str << "') 失败: " << e.what() << "。跳过。\n";
                            continue;
                        }
                        // Note: ClockChipConfigCommand does not have an R/W parameter in update, so no change here.
                        cmd.update(address_val, data_val);
                        packagedCommands.emplace_back(cmd.pack());
                    }
                }
                break;
            }

            case CommandType::UNKNOWN:
            default:
                std::cerr << "错误：未知的命令类别 '" << commandCataName << "'\n";
                break;
        }
    } catch (const std::exception& e) {
        std::cerr << "在构建命令包时捕获到异常: " << e.what() << std::endl;
        packagedCommands.clear();
    }

    std::cout << "======== 命令包构建完成，共生成 " << packagedCommands.size() << " 个数据包/延时命令 ========\n";
    return packagedCommands;
}


std::pair<int, int> rbcpConfig::parse_bits(const std::string& bit_str) {
    if (bit_str.empty() || bit_str.front() != '[' || bit_str.back() != ']') { throw std::runtime_error("格式错误：位字符串必须由[]包裹，例如 '[7:4]'"); }
    std::string inner = bit_str.substr(1, bit_str.length() - 2);
    size_t colon_pos = inner.find(':');
    if (colon_pos == std::string::npos) { return {std::stoi(inner), 1}; } 
    else {
        int high = std::stoi(inner.substr(0, colon_pos));
        int low = std::stoi(inner.substr(colon_pos + 1));
        if (high < low) throw std::runtime_error("格式错误：位定义中高位不能小于低位");
        return {low, high - low + 1};
    }
}

void rbcpConfig::startListening() {
    // 如果线程已在运行，则直接返回
    if (listening_active_) {
        std::cout << "监听线程已在运行中。\n";
        return;
    }
    
    // 检查 UdpSocket 是否已准备好
    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误: UdpSocket 未初始化，无法启动监听线程。\n";
        return;
    }

    // 启动线程
    listening_active_ = true;
    listener_thread_ = std::thread(&rbcpConfig::receiveLoop, this);
    std::cout << "UDP 监听线程已启动。\n";
}

void rbcpConfig::stopListening() {
    listening_active_ = false;
    if (listener_thread_.joinable()) {
        listener_thread_.join();
    }
}

// 实现注册回调的函数
void rbcpConfig::registerDataCallback(DataReceivedCallback callback) {
    this->data_callback_ = callback;
    std::cout << "Data received callback has been registered." << std::endl;
}

rbcpConfig::AckType rbcpConfig::getExpectedAckType(const CommandPacket& packet) const {
    if (packet.size() < 4) {
        return AckType::NONE;
    }

    uint32_t header = readUint32Be(packet, 0);
    if (header == 0xaabbccdd) {
        return AckType::TPX4;
    }
    if (header == 0x11223344) {
        return AckType::REGISTER;
    }
    if (header == 0xa0a0a0a0) {
        return AckType::CLOCK;
    }
    return AckType::NONE;
}

uint16_t rbcpConfig::getExpectedTpx4Mask(const CommandPacket& packet) const {
    if (packet.size() < 6) {
        return 0;
    }
    return static_cast<uint16_t>((static_cast<uint16_t>(packet[4]) << 8) |
                                 static_cast<uint16_t>(packet[5]));
}

void rbcpConfig::clearPendingAckLocked() {
    pending_ack_ = PendingAck{};
}

bool rbcpConfig::decodeRegisterReadback(const std::vector<uint8_t>& data,
                                        RegisterReadback& result) const {
    result = RegisterReadback{};
    result.raw_hex = "0x" + bytesToHex(data);

    if (data.size() < 16 || (data.size() % 4) != 0) {
        result.message = "packet length is invalid";
        return false;
    }

    const uint32_t header = readUint32Be(data, 0);
    const uint32_t len_word = readUint32Be(data, 4);
    const uint16_t data_num = static_cast<uint16_t>(len_word & 0xffff);
    const size_t expected_words = static_cast<size_t>(data_num) + 4;
    const size_t actual_words = data.size() / 4;

    if (actual_words < expected_words) {
        result.message = "packet is shorter than its length field";
        return false;
    }

    const uint32_t bcc_read = readUint32Be(data, (2 + data_num) * 4);
    const uint32_t tail = readUint32Be(data, (3 + data_num) * 4);
    if (tail != 0xccddeeff) {
        result.message = "packet tail is not 0xccddeeff";
        return false;
    }

    uint32_t bcc_calc = 0;
    for (uint16_t i = 0; i < data_num; ++i) {
        bcc_calc += readUint32Be(data, (2 + i) * 4);
    }
    result.bcc_ok = (bcc_calc == bcc_read);

    if (header == 0x11223344) {
        result.type = AckType::REGISTER;
        if (data_num < 2) {
            result.message = "APB readback payload is too short";
            return false;
        }

        const uint32_t op_addr = readUint32Be(data, 8);
        result.operation = static_cast<uint16_t>((op_addr >> 16) & 0xffff);
        result.address = static_cast<uint16_t>(op_addr & 0xffff);
        result.is_read = (result.operation == 0x0001);
        for (uint16_t i = 1; i < data_num; ++i) {
            result.data_words.push_back(readUint32Be(data, (2 + i) * 4));
        }
        result.value_hex = wordsToHexValue(result.data_words);
        result.valid = true;
        result.message = result.bcc_ok ? "APB readback decoded" : "APB readback decoded with BCC mismatch";
        return true;
    }

    if (header == 0xaabbccdd) {
        result.type = AckType::TPX4;
        if (data_num < 2) {
            result.message = "TPX4 readback payload is too short";
            return false;
        }

        result.tpx4_id = static_cast<uint16_t>((len_word >> 16) & 0xffff);
        const uint32_t word0 = readUint32Be(data, 8);
        const uint32_t word1 = readUint32Be(data, 12);
        const uint8_t response_head = static_cast<uint8_t>((word0 >> 24) & 0xff);
        if (response_head == 0xe2) {
            result.message = "TPX4 reports invalid command code";
            return false;
        }
        if (response_head != 0xaa) {
            result.message = "TPX4 response header is invalid";
            return false;
        }

        result.is_read = (((word0 >> 8) & 0x1) != 0);
        result.address = static_cast<uint16_t>(((word0 & 0xff) << 8) |
                                               ((word1 >> 24) & 0xff));
        result.status = static_cast<uint8_t>((word1 >> 16) & 0xff);
        for (uint16_t i = 2; i < data_num; ++i) {
            result.data_words.push_back(readUint32Be(data, (2 + i) * 4));
        }
        result.value_hex = wordsToHexValue(result.data_words);
        result.valid = true;
        result.message = result.bcc_ok ? "TPX4 readback decoded" : "TPX4 readback decoded with BCC mismatch";
        return true;
    }

    result.message = "packet is not an APB or TPX4 readback";
    return false;
}

void rbcpConfig::onPacketReceived(const std::vector<uint8_t>& data,
                                  const std::string& ip, int port) {
    dispatchReceivedPacket(data, ip, port);
}

void rbcpConfig::dispatchReceivedPacket(const std::vector<uint8_t>& data,
                                        const std::string& ip, int port) {
    handleAckFrames(data);
    if (data_callback_) {
        data_callback_(data, ip, port);
    }
}

void rbcpConfig::handleAckFrames(const std::vector<uint8_t>& data) {
    if (data.size() < 16 || (data.size() % 4) != 0) {
        return;
    }

    size_t offset = 0;
    bool parsed_any = false;
    while (offset + 16 <= data.size()) {
        const uint32_t header = readUint32Be(data, offset);
        if (!isAckFrameHeader(header)) {
            if (!parsed_any && offset == 0) {
                handleAckPacket(data);
            }
            return;
        }

        const uint32_t len_word = readUint32Be(data, offset + 4);
        const uint16_t data_num = static_cast<uint16_t>(len_word & 0xffff);
        const size_t frame_bytes = (static_cast<size_t>(data_num) + 4) * 4;
        if (frame_bytes < 16 || offset + frame_bytes > data.size()) {
            if (!parsed_any && offset == 0) {
                handleAckPacket(data);
            }
            return;
        }

        const uint32_t tail = readUint32Be(data, offset + frame_bytes - 4);
        if (tail != 0xccddeeff) {
            if (!parsed_any && offset == 0) {
                handleAckPacket(data);
            }
            return;
        }

        std::vector<uint8_t> frame(data.begin() + offset,
                                   data.begin() + offset + frame_bytes);
        handleAckPacket(frame);
        parsed_any = true;
        offset += frame_bytes;
    }
}

void rbcpConfig::handleAckPacket(const std::vector<uint8_t>& data) {
    if (data.size() < 16 || (data.size() % 4) != 0) {
        return;
    }

    const uint32_t header = readUint32Be(data, 0);

    std::unique_lock<std::mutex> lock(ack_mutex_);
    if (!pending_ack_.active || pending_ack_.complete) {
        return;
    }

    bool header_matches = false;
    if (pending_ack_.type == AckType::TPX4) {
        header_matches = (header == 0xaabbccdd);
    } else if (pending_ack_.type == AckType::REGISTER) {
        header_matches = (header == 0x11223344);
    } else if (pending_ack_.type == AckType::CLOCK) {
        header_matches = (header == 0xb0b0b0b0);
    }
    if (!header_matches) {
        return;
    }

    const uint32_t len_word = readUint32Be(data, 4);
    const uint16_t data_num = static_cast<uint16_t>(len_word & 0xffff);
    const size_t expected_words = static_cast<size_t>(data_num) + 4; // header + len + payload + bcc + tail
    const size_t actual_words = data.size() / 4;

    auto makeAckDetail = [this, &data](AckType type, bool success, const std::string& message) {
        CommandAckDetail detail;
        detail.ack_type = type;
        detail.success = success;
        detail.raw_hex = "0x" + bytesToHex(data);
        detail.message = message;

        if (type == AckType::REGISTER || type == AckType::TPX4) {
            RegisterReadback readback;
            if (decodeRegisterReadback(data, readback)) {
                detail.ack_type = readback.type;
                detail.bcc_ok = readback.bcc_ok;
                detail.is_read = readback.is_read;
                detail.tpx4_id = readback.tpx4_id;
                detail.address = readback.address;
                detail.operation = readback.operation;
                detail.status = readback.status;
                detail.value_hex = readback.value_hex;
                if (detail.message.empty()) {
                    detail.message = readback.message;
                }
            } else {
                detail.bcc_ok = readback.bcc_ok;
                if (!readback.message.empty()) {
                    if (!detail.message.empty()) {
                        detail.message += ": ";
                    }
                    detail.message += readback.message;
                }
            }
        }
        return detail;
    };

    auto appendAckDetail = [this, &makeAckDetail](bool success, const std::string& message) {
        pending_ack_.details.push_back(makeAckDetail(pending_ack_.type, success, message));
    };

    auto markComplete = [this](bool success, const std::string& message) {
        pending_ack_.complete = true;
        pending_ack_.success = success;
        pending_ack_.message = message;
        ack_cv_.notify_all();
    };

    auto completePending = [&appendAckDetail, &markComplete](bool success, const std::string& message) {
        appendAckDetail(success, message);
        markComplete(success, message);
    };

    if (actual_words < expected_words) {
        completePending(false, "ACK packet is shorter than its length field");
        return;
    }

    const uint32_t bcc_read = readUint32Be(data, (2 + data_num) * 4);
    const uint32_t tail = readUint32Be(data, (3 + data_num) * 4);
    if (tail != 0xccddeeff) {
        completePending(false, "ACK packet tail is not 0xccddeeff");
        return;
    }

    uint32_t bcc_calc = 0;
    for (uint16_t i = 0; i < data_num; ++i) {
        bcc_calc += readUint32Be(data, (2 + i) * 4);
    }
    std::string bcc_note;
    if (bcc_calc != bcc_read) {
        std::ostringstream os;
        os << " (BCC mismatch: calc=0x" << std::hex << bcc_calc
           << ", read=0x" << bcc_read << ")";
        bcc_note = os.str();
    }

    if (pending_ack_.type == AckType::TPX4) {
        if (data_num < 2) {
            completePending(false, "TPX4 ACK payload is too short");
            return;
        }

        const uint16_t raw_tpx4_id = static_cast<uint16_t>((len_word >> 16) & 0xffff);
        const uint16_t tpx4_id = static_cast<uint16_t>(raw_tpx4_id & 0x3);

        const uint32_t first_payload_word = readUint32Be(data, 8);
        const uint8_t response_head = static_cast<uint8_t>((first_payload_word >> 24) & 0xff);
        if (response_head == 0xe2) {
            completePending(false, "TPX4 ACK reports invalid command code" + bcc_note);
            return;
        }
        if (response_head != 0xaa) {
            completePending(false, "TPX4 ACK has invalid response header" + bcc_note);
            return;
        }

        const uint16_t bit = static_cast<uint16_t>(1u << tpx4_id);
        if ((pending_ack_.remaining_tpx4_mask & bit) == 0) {
            std::cout << "[rbcpConfig] TPX4 ACK ignored: id=" << tpx4_id
                      << " raw_id=0x" << std::hex << raw_tpx4_id << std::dec
                      << " not in pending mask "
                      << formatMask16(pending_ack_.remaining_tpx4_mask) << std::endl;
            return;
        }
        pending_ack_.remaining_tpx4_mask &= static_cast<uint16_t>(~bit);
        const std::string message = "TPX4 ACK received" + bcc_note;
        std::cout << "[rbcpConfig] TPX4 ACK received: id=" << tpx4_id
                  << " raw_id=0x" << std::hex << raw_tpx4_id << std::dec
                  << ", remaining_tpx4_mask="
                  << formatMask16(pending_ack_.remaining_tpx4_mask) << std::endl;
        appendAckDetail(true, message);
        if (pending_ack_.remaining_tpx4_mask == 0) {
            markComplete(true, message);
        }
        return;
    }

    completePending(true, std::string(ackTypeName(pending_ack_.type)) + " ACK received" + bcc_note);
}

bool rbcpConfig::waitForPendingAck(bool allowDirectReceive) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(ack_timeout_ms_);

    if (!allowDirectReceive) {
        std::unique_lock<std::mutex> lock(ack_mutex_);
        ack_cv_.wait_until(lock, deadline, [this] {
            return pending_ack_.complete;
        });
        bool success = pending_ack_.complete && pending_ack_.success;
        std::string message = pending_ack_.complete ? pending_ack_.message : "time out";
        if (!pending_ack_.complete && pending_ack_.type == AckType::TPX4) {
            message += "; remaining_tpx4_mask=" +
                       formatMask16(pending_ack_.remaining_tpx4_mask);
        }
        std::cout << "[rbcpConfig] " << message << std::endl;
        last_ack_message_ = message;
        last_ack_details_ = pending_ack_.details;
        if (!pending_ack_.complete) {
            CommandAckDetail detail;
            detail.ack_type = pending_ack_.type;
            detail.success = false;
            detail.message = message;
            last_ack_details_.push_back(detail);
        }
        clearPendingAckLocked();
        return success;
    }

    if (pUdpSocket_) {
        pUdpSocket_->setReceiveTimeout(0, 100000);
    }

    while (std::chrono::steady_clock::now() < deadline) {
        {
            std::lock_guard<std::mutex> lock(ack_mutex_);
            if (pending_ack_.complete) {
                bool success = pending_ack_.success;
                std::cout << "[rbcpConfig] " << pending_ack_.message << std::endl;
                last_ack_message_ = pending_ack_.message;
                last_ack_details_ = pending_ack_.details;
                clearPendingAckLocked();
                return success;
            }
        }

        std::vector<uint8_t> buffer;
        std::string source_ip;
        int source_port = 0;
        ssize_t bytes_received = pUdpSocket_->receivePacket(buffer, source_ip, source_port);
        if (bytes_received > 0) {
            dispatchReceivedPacket(buffer, source_ip, source_port);
        } else if (bytes_received < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    std::lock_guard<std::mutex> lock(ack_mutex_);
    if (pending_ack_.complete) {
        bool success = pending_ack_.success;
        std::cout << "[rbcpConfig] " << pending_ack_.message << std::endl;
        last_ack_message_ = pending_ack_.message;
        last_ack_details_ = pending_ack_.details;
        clearPendingAckLocked();
        return success;
    }
    last_ack_message_ = "time out";
    if (pending_ack_.type == AckType::TPX4) {
        last_ack_message_ += "; remaining_tpx4_mask=" +
                             formatMask16(pending_ack_.remaining_tpx4_mask);
    }
    std::cout << "[rbcpConfig] " << last_ack_message_ << std::endl;
    last_ack_details_.clear();
    CommandAckDetail detail;
    detail.ack_type = pending_ack_.type;
    detail.success = false;
    detail.message = last_ack_message_;
    last_ack_details_.push_back(detail);
    clearPendingAckLocked();
    return false;
}

bool rbcpConfig::sendCommandPacketWithAck(const CommandPacket& packet) {
    AckType expected_type = getExpectedAckType(packet);
    last_ack_type_ = expected_type;
    last_ack_details_.clear();

    const bool wait_for_tpx4_ack = (expected_type == AckType::TPX4);
    if (expected_type == AckType::NONE) {
        std::cerr << "[rbcpConfig] Unknown command packet header, sending without ACK wait: 0x"
                  << bytesToHex(packet) << std::endl;
    } else if (wait_for_tpx4_ack) {
        std::cout << "[rbcpConfig] Sending TPX4 command and waiting for ACK, timeout="
                  << ack_timeout_ms_ << " ms..." << std::endl;
    } else {
        std::cout << "[rbcpConfig] Sending " << ackTypeName(expected_type)
                  << " command without ACK wait (Qt-compatible behavior)..." << std::endl;
    }

    uint16_t expected_tpx4_mask = 0;
    {
        std::lock_guard<std::mutex> lock(ack_mutex_);
        if (pending_ack_.active) {
            std::cout << "[rbcpConfig] Clearing stale pending ACK before send." << std::endl;
        }
        clearPendingAckLocked();

        if (wait_for_tpx4_ack) {
            expected_tpx4_mask = static_cast<uint16_t>(getExpectedTpx4Mask(packet) & 0x000f);
            if (expected_tpx4_mask == 0) {
                expected_tpx4_mask = 0x0001;
            }
            pending_ack_.active = true;
            pending_ack_.type = AckType::TPX4;
            pending_ack_.remaining_tpx4_mask = expected_tpx4_mask;
        }
    }

    bool sent = pUdpSocket_->sendRawPacket(packet);
    if (!sent) {
        std::lock_guard<std::mutex> lock(ack_mutex_);
        clearPendingAckLocked();
        last_ack_message_ = "sendRawPacket failed";
        CommandAckDetail detail;
        detail.ack_type = expected_type;
        detail.success = false;
        detail.message = last_ack_message_;
        last_ack_details_.push_back(detail);
        return false;
    }

    if (!wait_for_tpx4_ack) {
        last_ack_message_ = "command sent without ACK wait";
        CommandAckDetail detail;
        detail.ack_type = expected_type;
        detail.success = true;
        detail.message = last_ack_message_;
        last_ack_details_.push_back(detail);
        return true;
    }

    const bool allow_direct_receive =
        !listening_active_.load() && !external_receiver_active_.load();
    bool ack_ok = waitForPendingAck(allow_direct_receive);
    if (!ack_ok) {
        std::cout << "[rbcpConfig] TPX4 ACK not confirmed; aborting current command sequence."
                  << std::endl;
        return false;
    }
    return true;
}

bool rbcpConfig::sendCommandsWithAck(const CommandList& commands) {
    last_command_ack_summary_ = CommandAckSummary{};
    last_ack_message_.clear();
    last_ack_type_ = AckType::NONE;

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化或初始化失败，无法发送命令。\n";
        last_command_ack_summary_.message = "UDP sender is not initialized";
        return false;
    }
    if (commands.empty()) {
        std::cout << "rbcpConfig: 命令列表为空，无需执行。\n";
        last_command_ack_summary_.success = true;
        last_command_ack_summary_.message = "no command packets generated";
        return true;
    }

    for (const auto& command : commands) {
        if (std::holds_alternative<CommandPacket>(command)) {
            last_command_ack_summary_.total_packets++;
        }
    }

    std::cout << "rbcpConfig: 开始逐包发送 " << commands.size()
              << " 条命令；TPX4 等 ACK，APB/CLK 不等待 ACK（Qt 风格）。" << std::endl;

    size_t command_index = 0;
    size_t packet_index = 0;
    for (const auto& command : commands) {
        command_index++;
        bool ok = false;
        if (std::holds_alternative<CommandPacket>(command)) {
            packet_index++;
            ok = sendCommandPacketWithAck(std::get<CommandPacket>(command));
            bool packet_confirmed = ok;
            bool packet_timed_out = false;
            bool packet_has_ack_error = false;
            for (auto detail : last_ack_details_) {
                detail.packet_index = packet_index;
                if (!detail.success) {
                    packet_confirmed = false;
                    packet_has_ack_error = true;
                    if (detail.message.find("time out") != std::string::npos) {
                        packet_timed_out = true;
                    }
                }
                last_command_ack_summary_.details.push_back(detail);
            }
            if (packet_confirmed) {
                last_command_ack_summary_.confirmed_packets++;
            }
            if (packet_timed_out) {
                last_command_ack_summary_.timed_out_packets++;
            }
            if (ok && packet_has_ack_error && last_command_ack_summary_.failed_packet_index == 0) {
                last_command_ack_summary_.failed_packet_index = packet_index;
                last_command_ack_summary_.failed_ack_type = last_ack_type_;
                last_command_ack_summary_.message = last_ack_message_.empty()
                    ? "TPX4 ACK failed"
                    : last_ack_message_;
            }
        } else if (std::holds_alternative<DelayCommand>(command)) {
            const auto& delay = std::get<DelayCommand>(command);
            std::cout << "rbcpConfig: 执行延时 " << delay.microseconds << " 微秒...\n";
            usleep(delay.microseconds);
            ok = true;
        }

        if (!ok) {
            last_command_ack_summary_.success = false;
            last_command_ack_summary_.failed_packet_index = packet_index;
            last_command_ack_summary_.failed_ack_type = last_ack_type_;
            last_command_ack_summary_.message = last_ack_message_.empty()
                ? "command failed without ACK detail"
                : last_ack_message_;
            std::cerr << "rbcpConfig: 命令 #" << command_index
                      << " 发送失败，停止后续发送。" << std::endl;
            return false;
        }
    }

    last_command_ack_summary_.success = true;
    for (const auto& detail : last_command_ack_summary_.details) {
        if (!detail.success) {
            last_command_ack_summary_.success = false;
            break;
        }
    }
    if (last_command_ack_summary_.success) {
        last_command_ack_summary_.message = "all command packets sent; TPX4 packets confirmed";
    } else if (last_command_ack_summary_.message.empty()) {
        last_command_ack_summary_.message = "sequence sent with TPX4 ACK timeout or error";
    }
    std::cout << "rbcpConfig: 已处理 " << last_command_ack_summary_.total_packets
              << " 个命令包，确认/发送成功 " << last_command_ack_summary_.confirmed_packets
              << " 个，超时 " << last_command_ack_summary_.timed_out_packets
              << " 个。" << std::endl;
    return true;
}

void rbcpConfig::receiveLoop() {
    pUdpSocket_->setReceiveTimeout(1, 0);

    std::cout << "接收循环已进入工作状态，等待数据...\n";

    while (listening_active_) {
        std::vector<uint8_t> buffer;
        std::string source_ip;
        int source_port;

        ssize_t bytes_received = pUdpSocket_->receivePacket(buffer, source_ip, source_port);

        if (bytes_received > 0) {
            dispatchReceivedPacket(buffer, source_ip, source_port);
        } else if (bytes_received == 0) {
            // 1 秒超时是正常的（没人发命令就没有响应），继续监听
            continue;
        } else {
            // recvfrom 返回 -1：socket 出问题（典型 EBADF/网络断开）→ 进入重连循环
            // 设计：1s 间隔无限重试，直到重连成功 或 listening_active_ 被 stopListening 置 false。
            // 重连后 setReceiveTimeout 已由 UdpSocket 内部自动恢复，不需要在这里再设。
            std::cerr << "[rbcpConfig::receiveLoop] 接收数据时发生错误，开始自动重连...\n";
            while (listening_active_) {
                if (pUdpSocket_->reconnect()) {
                    std::cout << "[rbcpConfig::receiveLoop] UDP 控制链路已自动重连。\n";
                    break;
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
    }

    std::cout << "接收循环已结束。\n";
}

// 直接写寄存器（通过地址和数据）
int rbcpConfig::writeRegisterDirect(uint16_t address, uint32_t data, bool isRead) {
    std::cout << "[rbcpConfig] 直接写寄存器 - 地址: 0x" << std::hex << address 
              << ", 数据: 0x" << data << std::dec 
              << ", 操作: " << (isRead ? "Read" : "Write") << std::endl;

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化。\n";
        return -1;
    }

    RegisterConfigCommand cmd;
    uint16_t op_type = (isRead ? 1 : 0);
    cmd.update(address, data, op_type);
    
    CommandList commands;
    commands.emplace_back(cmd.pack());

    if (sendCommandsWithAck(commands)) {
        std::cout << "寄存器命令已确认。\n";
        return 0;
    } else {
        std::cerr << "寄存器命令发送或确认失败。\n";
        return -1;
    }
}

// 直接写时钟芯片寄存器
int rbcpConfig::writeClockRegisterDirect(uint16_t address, uint8_t data) {
    std::cout << "[rbcpConfig] 直接写时钟寄存器 - 地址: 0x" << std::hex << address
              << ", 数据: 0x" << static_cast<int>(data) << std::dec << std::endl;

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化。\n";
        return -1;
    }

    ClockChipConfigCommand cmd;
    cmd.update(address, data);

    CommandList commands;
    commands.emplace_back(cmd.pack());

    if (sendCommandsWithAck(commands)) {
        std::cout << "时钟寄存器写入命令已发送（不等待确认）。\n";
        return 0;
    } else {
        std::cerr << "时钟寄存器写入命令发送失败。\n";
        return -1;
    }
}

// 通过寄存器名称写寄存器（普通寄存器）
int rbcpConfig::writeRegisterByName(const std::string& deviceName, const std::string& registerName, const std::string& value) {
    std::cout << "[rbcpConfig] 通过名称写寄存器 - 设备: " << deviceName 
              << ", 寄存器: " << registerName 
              << ", 值: " << value << std::endl;

    auto directAddress = parseHexAddressLiteral(registerName);
    if (directAddress) {
        uint32_t reg_value;
        try {
            reg_value = static_cast<uint32_t>(std::stoul(value, nullptr, 0));
        } catch (const std::exception& e) {
            std::cerr << "错误：转换寄存器值失败: " << e.what() << "\n";
            return -1;
        }
        return writeRegisterDirect(*directAddress, reg_value, false);
    }

    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }

    // 从配置中获取寄存器的地址
    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }

    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }

    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }

    auto addrNode = registerDefNode->getChild("address");
    if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString()) {
        std::cerr << "错误：寄存器 '" << registerName << "' 缺少有效的地址定义。\n";
        return -1;
    }

    uint16_t reg_addr;
    try {
        reg_addr = static_cast<uint16_t>(std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器地址失败: " << e.what() << "\n";
        return -1;
    }

    uint32_t reg_value;
    try {
        reg_value = static_cast<uint32_t>(std::stoul(value, nullptr, 0));
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器值失败: " << e.what() << "\n";
        return -1;
    }

    // 固定为写操作
    return writeRegisterDirect(reg_addr, reg_value, false);
}

int rbcpConfig::writeTPX4RegisterDirect(uint16_t address, const std::string& value, bool isRead, size_t payloadBytes) {
    std::cout << "[rbcpConfig] 直接" << (isRead ? "读" : "写") << "TPX4寄存器 - 地址: 0x"
              << std::hex << address << std::dec
              << ", payloadBytes: " << payloadBytes
              << ", 值: " << value << std::endl;

    if (payloadBytes != 2 && payloadBytes != 4 &&
        payloadBytes != 32 && payloadBytes != 48 && payloadBytes != 512) {
        std::cerr << "错误：TPX4 裸地址操作的 payloadBytes 无效: " << payloadBytes
                  << "。支持 2/4/32/48/512 字节。\n";
        return -1;
    }

    std::vector<uint8_t> payload(payloadBytes, 0);
    if (!isRead) {
        try {
            std::vector<uint8_t> parsed = hexStringToBytes(value);
            if (parsed.size() > payloadBytes) {
                std::cerr << "警告：TPX4 写入值长度 (" << parsed.size()
                          << ") 超过 payload 大小 (" << payloadBytes << ")，保留低位字节。\n";
                parsed.erase(parsed.begin(), parsed.end() - payloadBytes);
            }
            std::copy(parsed.begin(), parsed.end(), payload.begin() + (payloadBytes - parsed.size()));
        } catch (const std::exception& e) {
            std::cerr << "错误：转换 TPX4 写入值失败: " << e.what() << "\n";
            return -1;
        }
    }

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化。\n";
        return -1;
    }

    TPX4ConfigCommand cmd;
    cmd.update(address, payload, tpx4_id, sync_header, chip_id, isRead);

    CommandList commands;
    commands.emplace_back(cmd.pack());

    if (sendCommandsWithAck(commands)) {
        std::cout << "TPX4寄存器" << (isRead ? "读取" : "写入") << "命令已确认。\n";
        return 0;
    } else {
        std::cerr << "TPX4寄存器" << (isRead ? "读取" : "写入") << "命令发送或确认失败。\n";
        return -1;
    }
}

// 通过寄存器名称写TPX4寄存器
int rbcpConfig::writeTPX4RegisterByName(const std::string& deviceName, const std::string& registerName, const std::string& value) {
    std::cout << "[rbcpConfig] 通过名称写TPX4寄存器 - 设备: " << deviceName 
              << ", 寄存器: " << registerName 
              << ", 值: " << value << std::endl;

    auto directAddress = parseHexAddressLiteral(registerName);
    if (directAddress) {
        size_t payloadBytes = 4;
        if (pConfig) {
            auto deviceRoot = (*pConfig)[deviceName];
            if (deviceRoot) {
                auto registersMapNode = deviceRoot->getChild("registersMap");
                auto regmapBytes = findTpx4PayloadBytesByAddress(registersMapNode, *directAddress);
                if (regmapBytes) {
                    payloadBytes = *regmapBytes;
                }
            }
        }
        return writeTPX4RegisterDirect(*directAddress, value, false, payloadBytes);
    }

    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }

    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }

    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }

    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }

    auto addrNode = registerDefNode->getChild("address");
    auto sizeNode = registerDefNode->getChild("size_bits");
    if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString() ||
        !sizeNode || !sizeNode->getValue() || !sizeNode->getValue()->IsNumber()) {
        std::cerr << "错误：寄存器 '" << registerName << "' 的定义不完整。\n";
        return -1;
    }

    uint16_t reg_addr;
    try {
        reg_addr = static_cast<uint16_t>(std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器地址失败: " << e.what() << "\n";
        return -1;
    }

    int size_bits = sizeNode->getValue()->GetInt();
    size_t num_payload_bytes = (size_bits + 7) / 8;

    // 将值转换为字节数组
    std::vector<uint8_t> payload;
    try {
        payload = hexStringToBytes(value);
        if (payload.size() > num_payload_bytes) {
            std::cerr << "警告：值的字节长度 (" << payload.size() 
                      << ") 超过寄存器大小 (" << num_payload_bytes << ")，将被截断。\n";
            payload.resize(num_payload_bytes);
        } else if (payload.size() < num_payload_bytes) {
            // 在前面补0
            payload.insert(payload.begin(), num_payload_bytes - payload.size(), 0);
        }
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器值失败: " << e.what() << "\n";
        return -1;
    }

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化。\n";
        return -1;
    }

    TPX4ConfigCommand cmd;
    // 固定为写操作 (rw_flag = false)
    cmd.update(reg_addr, payload, tpx4_id, sync_header, chip_id, false);
    
    CommandList commands;
    commands.emplace_back(cmd.pack());

    if (sendCommandsWithAck(commands)) {
        std::cout << "TPX4寄存器写入命令已确认。\n";
        return 0;
    } else {
        std::cerr << "TPX4寄存器写入命令发送或确认失败。\n";
        return -1;
    }
}

// 通过寄存器名称读寄存器（普通寄存器）
int rbcpConfig::readRegisterByName(const std::string& deviceName, const std::string& registerName) {
    std::cout << "[rbcpConfig] 通过名称读寄存器 - 设备: " << deviceName 
              << ", 寄存器: " << registerName << std::endl;

    auto directAddress = parseHexAddressLiteral(registerName);
    if (directAddress) {
        return writeRegisterDirect(*directAddress, 0, true);
    }

    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }

    // 从配置中获取寄存器的地址
    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }

    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }

    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }

    auto addrNode = registerDefNode->getChild("address");
    if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString()) {
        std::cerr << "错误：寄存器 '" << registerName << "' 缺少有效的地址定义。\n";
        return -1;
    }

    uint16_t reg_addr;
    try {
        reg_addr = static_cast<uint16_t>(std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器地址失败: " << e.what() << "\n";
        return -1;
    }

    // 固定为读操作，数据字段对读操作无意义，传0
    return writeRegisterDirect(reg_addr, 0, true);
}

// 通过寄存器名称读TPX4寄存器
int rbcpConfig::readTPX4RegisterByName(const std::string& deviceName, const std::string& registerName) {
    std::cout << "[rbcpConfig] 通过名称读TPX4寄存器 - 设备: " << deviceName 
              << ", 寄存器: " << registerName << std::endl;

    auto directAddress = parseHexAddressLiteral(registerName);
    if (directAddress) {
        size_t payloadBytes = 4;
        if (pConfig) {
            auto deviceRoot = (*pConfig)[deviceName];
            if (deviceRoot) {
                auto registersMapNode = deviceRoot->getChild("registersMap");
                auto regmapBytes = findTpx4PayloadBytesByAddress(registersMapNode, *directAddress);
                if (regmapBytes) {
                    payloadBytes = *regmapBytes;
                }
            }
        }
        return writeTPX4RegisterDirect(*directAddress, "0", true, payloadBytes);
    }

    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }

    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }

    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }

    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }

    auto addrNode = registerDefNode->getChild("address");
    auto sizeNode = registerDefNode->getChild("size_bits");
    if (!addrNode || !addrNode->getValue() || !addrNode->getValue()->IsString() ||
        !sizeNode || !sizeNode->getValue() || !sizeNode->getValue()->IsNumber()) {
        std::cerr << "错误：寄存器 '" << registerName << "' 的定义不完整。\n";
        return -1;
    }

    uint16_t reg_addr;
    try {
        reg_addr = static_cast<uint16_t>(std::stoul(addrNode->getValue()->GetString(), nullptr, 0));
    } catch (const std::exception& e) {
        std::cerr << "错误：转换寄存器地址失败: " << e.what() << "\n";
        return -1;
    }

    int size_bits = sizeNode->getValue()->GetInt();
    size_t num_payload_bytes = (size_bits + 7) / 8;

    // 读操作：payload 填充为0
    std::vector<uint8_t> payload(num_payload_bytes, 0);

    if (!pUdpSocket_ || !pUdpSocket_->isInitialized()) {
        std::cerr << "错误：UDP发送器未初始化。\n";
        return -1;
    }

    TPX4ConfigCommand cmd;
    // 固定为读操作 (rw_flag = true)
    cmd.update(reg_addr, payload, tpx4_id, sync_header, chip_id, true);
    
    CommandList commands;
    commands.emplace_back(cmd.pack());

    if (sendCommandsWithAck(commands)) {
        std::cout << "TPX4寄存器读取命令已确认。\n";
        return 0;
    } else {
        std::cerr << "TPX4寄存器读取命令发送或确认失败。\n";
        return -1;
    }
}

// 自动选择寄存器类型并读取
int rbcpConfig::readRegisterAuto(const std::string& deviceName, const std::string& registerName) {
    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }

    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }

    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }

    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }

    // 若定义中存在 size_bits，则按 TPX4 方式处理；否则按普通寄存器处理
    auto sizeNode = registerDefNode->getChild("size_bits");
    if (sizeNode && sizeNode->getValue() && sizeNode->getValue()->IsNumber()) {
        return readTPX4RegisterByName(deviceName, registerName);
    }
    return readRegisterByName(deviceName, registerName);
}

// 基于 registersMap 自动判断寄存器类型并写入
int rbcpConfig::writeRegisterAuto(const std::string& deviceName, const std::string& registerName, const std::string& value) {
    if (!pConfig) {
        std::cerr << "错误：pConfig 未初始化。\n";
        return -1;
    }
    auto deviceRoot = (*pConfig)[deviceName];
    if (!deviceRoot) {
        std::cerr << "错误：找不到设备节点 '" << deviceName << "'\n";
        return -1;
    }
    auto registersMapNode = deviceRoot->getChild("registersMap");
    if (!registersMapNode) {
        std::cerr << "错误：找不到 'registersMap' 节点。\n";
        return -1;
    }
    auto registerDefNode = registersMapNode->getChild(registerName);
    if (!registerDefNode) {
        std::cerr << "错误：在 'registersMap' 中找不到寄存器 '" << registerName << "'。\n";
        return -1;
    }
    auto sizeNode = registerDefNode->getChild("size_bits");
    if (sizeNode && sizeNode->getValue() && sizeNode->getValue()->IsNumber()) {
        return writeTPX4RegisterByName(deviceName, registerName, value);
    }
    return writeRegisterByName(deviceName, registerName, value);
}
