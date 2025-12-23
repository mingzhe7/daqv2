#ifndef UDPSENDER_H
#define UDPSENDER_H

#include <string>
#include <vector>
#include <cstdint>

// POSIX Socket Headers
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h> // For close()
#include <variant>  
using CommandPacket = std::vector<uint8_t>;

//表示延时命令
struct DelayCommand {
    unsigned int microseconds; // 延时时间，单位：微秒
};

//  定义一个新的“命令”类型，它可以是一个数据包，也可以是一个延时命令
using CommandPackets = std::variant<CommandPacket, DelayCommand>;

// 定义新的命令列表类型，以替代旧的 CommandPacketList
using CommandList = std::vector<CommandPackets>;


class UdpSender {
public:

    UdpSender(const std::string& ip, int port);

    ~UdpSender();

    bool sendPackets(const CommandList& packets);

    bool sendPacket(const CommandPackets& packet);


    bool isInitialized() const;

private:
    int sockfd_;                     // 套接字文件描述符
    struct sockaddr_in dest_addr_;   // 目标地址结构
    bool initialized_;               // 初始化状态标志
    std::string dest_ip_str_;        // 存储目标IP字符串
    int dest_port_val_;              // 存储目标端口
};

#endif // UDPSENDER_H