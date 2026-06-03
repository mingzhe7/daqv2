#ifndef rbcpConfig_h
#define rbcpConfig_h

#include "rbcpConfigBase.h"
#include <string>
#include <vector>
#include <cstdint>
#include <map>
#include <iostream>
#include <utility> // for std::pair
#include <stdexcept> // for std::runtime_error
#include <algorithm> // for std::copy
#include <memory> // for std::shared_ptr
#include "cmdPacker.h"
//#include "UdpSender.h"
#include "UdpSocket.h"
#include <variant>  
#include <thread>   
#include <atomic>
#include <condition_variable>
#include <mutex>
// 定义命令类型
enum class CommandType {
    TPX4_CONFIG,
    REGISTER_CONFIG,
    CLOCK_CONFIG,
    UNKNOWN
};

// // 为返回的命令包和命令包列表定义清晰的类型别名

// using CommandPacket = std::vector<uint8_t>;


// //  定义一个新的“命令”类型，它可以是一个数据包，也可以是一个延时命令
// using CommandPackets = std::variant<CommandPacket, DelayCommand>;

// // 定义新的命令列表类型，以替代旧的 CommandPacketList
// using CommandList = std::vector<CommandPackets>;
using DataReceivedCallback = std::function<void(const std::vector<uint8_t>&, const std::string&, int)>;
class rbcpConfig : public rbcpConfigBase {
public:
    enum class AckType {
        NONE,
        TPX4,
        REGISTER,
        CLOCK
    };

    struct RegisterReadback {
        AckType type = AckType::NONE;
        bool valid = false;
        bool bcc_ok = true;
        bool is_read = false;
        uint16_t tpx4_id = 0;
        uint16_t address = 0;
        uint16_t operation = 0;
        uint8_t status = 0;
        std::vector<uint32_t> data_words;
        std::string value_hex;
        std::string raw_hex;
        std::string message;
    };

    struct CommandAckDetail {
        size_t packet_index = 0;
        AckType ack_type = AckType::NONE;
        bool success = false;
        bool bcc_ok = true;
        bool is_read = false;
        uint16_t tpx4_id = 0;
        uint16_t address = 0;
        uint16_t operation = 0;
        uint8_t status = 0;
        std::string value_hex;
        std::string raw_hex;
        std::string message;
    };

    struct CommandAckSummary {
        bool success = false;
        size_t total_packets = 0;
        size_t confirmed_packets = 0;
        size_t timed_out_packets = 0;
        size_t failed_packet_index = 0;
        AckType failed_ack_type = AckType::NONE;
        std::string message;
        std::vector<CommandAckDetail> details;
    };

    rbcpConfig();
    ~rbcpConfig();

    // 继承的虚函数
    int init(const std::string& param) ;
    int start() override;
    int stop() override;
    int set(uint16_t tpx4ID, uint8_t syncHeader,uint16_t chipID, bool rwFLag);

    int configure(const std::string& param);
    void startListening();//启动监听
    void stopListening();//停止监听
    void registerDataCallback(DataReceivedCallback callback);
    
    // 直接写寄存器的接口
    int writeRegisterByName(const std::string& deviceName, const std::string& registerName, const std::string& value);
    int writeRegisterDirect(uint16_t address, uint32_t data, bool isRead = false);
    int writeClockRegisterDirect(uint16_t address, uint8_t data);
    int writeTPX4RegisterByName(const std::string& deviceName, const std::string& registerName, const std::string& value);
    int writeTPX4RegisterDirect(uint16_t address, const std::string& value, bool isRead = false, size_t payloadBytes = 4);
    
    // 读寄存器的接口
    int readRegisterByName(const std::string& deviceName, const std::string& registerName);
    int readTPX4RegisterByName(const std::string& deviceName, const std::string& registerName);
    // 兼容旧 read/write 命令的自动选择接口；GUI 当前改为显式类型，不再调用这里。
    int readRegisterAuto(const std::string& deviceName, const std::string& registerName);
    int writeRegisterAuto(const std::string& deviceName, const std::string& registerName, const std::string& value);

    // 暴露 socket 给 UDPClient 借用（同一物理 socket，UDP 模式下用于接收 TPX4 数据流）
    UdpSocket* getSocket() const { return pUdpSocket_.get(); }

    // 网络参数（IP/端口）外部配置：必须在 init() 之前调用，否则用默认值
    void setNetworkParams(const std::string& targetIp, uint16_t targetPort, uint16_t localListenPort) {
        net_target_ip_         = targetIp;
        net_target_port_       = targetPort;
        net_local_listen_port_ = localListenPort;
    }

    // 让 UDPClient 把非 TPX4 数据帧的 UDP 报文转回 rbcpConfig 的原有回调链路。
    // 保持 rosMonitor::onUdpDataReceived 处理 RBCP 响应的逻辑不变。
    void onPacketReceived(const std::vector<uint8_t>& data,
                          const std::string& ip, int port);

    // UDP 模式下由 UDPClient 接管 recv；用于避免确认等待逻辑再主动 recv 抢事件数据。
    void setExternalReceiverActive(bool active) { external_receiver_active_ = active; }

    bool decodeRegisterReadback(const std::vector<uint8_t>& data,
                                RegisterReadback& result) const;
    const CommandAckSummary& getLastCommandAckSummary() const {
        return last_command_ack_summary_;
    }

private:
    // 将这些函数作为类的私有成员，以实现更好的封装
    CommandList buildAndPackageCommands(const std::string& deviceName, 
                                                      const std::string& commandCataName,
                                                      const std::string& actionName);
    std::pair<int, int> parse_bits(const std::string& bit_str);
    
    void receiveLoop();//接收函数
    bool sendCommandsWithAck(const CommandList& commands);
    bool sendCommandPacketWithAck(const CommandPacket& packet);
    void dispatchReceivedPacket(const std::vector<uint8_t>& data,
                                const std::string& ip, int port);
    void handleAckFrames(const std::vector<uint8_t>& data);
    void handleAckPacket(const std::vector<uint8_t>& data);
    bool waitForPendingAck(bool allowDirectReceive);

    struct PendingAck {
        bool active = false;
        AckType type = AckType::NONE;
        uint16_t remaining_tpx4_mask = 0;
        bool complete = false;
        bool success = false;
        std::string message;
        std::vector<CommandAckDetail> details;
    };

    AckType getExpectedAckType(const CommandPacket& packet) const;
    uint16_t getExpectedTpx4Mask(const CommandPacket& packet) const;
    void clearPendingAckLocked();

    uint16_t tpx4_id; 
    uint8_t sync_header;
    uint16_t chip_id;
    bool rw_flag;
    void updateTpx4IdFrom(const std::string& commandCataName); 
   // std::unique_ptr<UdpSender> pUdpSender_;
    std::unique_ptr<UdpSocket> pUdpSocket_;
    std::thread listener_thread_;
    std::atomic<bool> listening_active_{false}; // 初始化为 false
    std::atomic<bool> external_receiver_active_{false};
    DataReceivedCallback data_callback_;
    std::mutex ack_mutex_;
    std::condition_variable ack_cv_;
    PendingAck pending_ack_;
    CommandAckSummary last_command_ack_summary_;
    std::string last_ack_message_;
    std::vector<CommandAckDetail> last_ack_details_;
    AckType last_ack_type_ = AckType::NONE;
    uint32_t ack_timeout_ms_ = 1500;

    // 网络参数（来自 config.json 的 udp 段，默认值保留向后兼容）
    std::string net_target_ip_         = "192.168.0.3";
    uint16_t    net_target_port_       = 6666;
    uint16_t    net_local_listen_port_ = 8080;
};

#endif
