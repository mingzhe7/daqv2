#ifndef UDPSOCKET_H
#define UDPSOCKET_H

#include <string>
#include <vector>
#include <cstdint>
#include <variant>
#include <mutex>

// POSIX Socket Headers
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h> // For close(), usleep()
#include <variant>  
// --- 原有的类型定义保持不变 ---
using CommandPacket = std::vector<uint8_t>;

struct DelayCommand {
    unsigned int microseconds;
};

using CommandPackets = std::variant<CommandPacket, DelayCommand>;
using CommandList = std::vector<CommandPackets>;


/**
 * @class UdpSocket
 * @brief 一个既能发送也能接收UDP数据包的通用UDP套接字类。
 *
 * 这个类封装了UDP套接字的创建、绑定、发送和接收操作。
 */
class UdpSocket {
public:
    /**
     * @brief 构造函数
     * @param dest_ip 目标IP地址。
     * @param dest_port 目标端口号。
     * @param local_port 可选的本地端口号。如果提供一个大于0的端口，套接字将被绑定到此端口以用于接收数据。
     */
    UdpSocket(const std::string& dest_ip, int dest_port, int local_port = -1);

    ~UdpSocket();

    // --- 发送功能  ---
    bool sendPackets(const CommandList& packets);
    bool sendPacket(const CommandPackets& packet);
    bool sendRawPacket(const std::vector<uint8_t>& raw_packet);
    bool sendRawPacket(const std::vector<uint8_t>& raw_packet, const std::string& dest_ip, int dest_port);
    bool sendPacket(const CommandPackets& packet, const std::string& dest_ip, int dest_port);
    // --- 接收功能 ---

    /**
     * @brief 设置接收超时。
     * @param seconds 秒。
     * @param microseconds 微秒。
     * @return 成功返回true，失败返回false。
     */
    bool setReceiveTimeout(int seconds, int microseconds);

    /**
     * @brief 接收一个UDP数据包。
     * @param buffer 用于存放接收到数据的缓冲区。函数会自动调整其大小。
     * @param source_ip [输出参数] 用于存储发送方IP地址的字符串。
     * @param source_port [输出参数] 用于存储发送方端口号的变量。
     * @return 返回接收到的字节数。如果超时，返回0。如果发生其他错误，返回-1。
     */
    ssize_t receivePacket(std::vector<uint8_t>& buffer, std::string& source_ip, int& source_port);

    bool isInitialized() const;

    /**
     * @brief 重建底层 socket（用于网络中断后自动重连）
     * 流程：关旧 fd → socket() → 可选 bind() → 恢复上次 setReceiveTimeout 的值。
     * 整个过程持有 sock_mutex_，可被任意线程安全调用；并发调用会被串行化。
     * @return 重建成功返回 true；socket()/bind() 失败返回 false，由调用方决定重试节奏。
     */
    bool reconnect();

private:
    // 内部使用：拿到锁后执行 socket+bind+恢复 timeout。供构造和 reconnect 共用。
    bool openSocketLocked();

    mutable std::mutex sock_mutex_;  // 保护 sockfd_ 生命周期：close/open 与并发 send/recv 之间的串行化
    int sockfd_;                     // 套接字文件描述符
    struct sockaddr_in dest_addr_;   // 目标地址结构
    bool initialized_;               // 初始化状态标志
    std::string dest_ip_str_;        // 存储目标IP字符串
    int dest_port_val_;              // 存储目标端口
    int local_port_val_;             // 存储本地绑定端口

    // 上次 setReceiveTimeout() 的值，reconnect 后用它重新 setsockopt(SO_RCVTIMEO)。
    // -1 表示从未设置过，不必恢复。
    int rcvtimeo_sec_  = -1;
    int rcvtimeo_usec_ = -1;
};

#endif // UDPSOCKET_H