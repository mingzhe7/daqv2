#include "UdpSocket.h"
#include <iostream>
#include <cstring> // For memset
#include <cerrno>  // For errno

UdpSocket::UdpSocket(const std::string& dest_ip, int dest_port, int local_port) : 
    sockfd_(-1), 
    initialized_(false),
    dest_ip_str_(dest_ip),
    dest_port_val_(dest_port),
    local_port_val_(local_port) {

    // 1. 创建UDP套接字
    sockfd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd_ < 0) {
        std::cerr << "UdpSocket 错误: 无法创建套接字 (socket error: " << strerror(errno) << ")\n";
        return;
    }

    // 2.  如果指定了本地端口，则进行绑定
    if (local_port_val_ > 0) {
        struct sockaddr_in local_addr;
        memset(&local_addr, 0, sizeof(local_addr));
        local_addr.sin_family = AF_INET;
        local_addr.sin_port = htons(local_port_val_);
        local_addr.sin_addr.s_addr = INADDR_ANY; // 监听所有网络接口

        if (bind(sockfd_, (struct sockaddr*)&local_addr, sizeof(local_addr)) < 0) {
            std::cerr << "UdpSocket 错误: 无法绑定到端口 " << local_port_val_ << " (bind error: " << strerror(errno) << ")\n";
            close(sockfd_);
            sockfd_ = -1;
            return;
        }
        std::cout << "UdpSocket: 已成功绑定到本地端口 " << local_port_val_ << std::endl;
    }

    // 3. 设置目标地址结构 (用于发送)
    memset(&dest_addr_, 0, sizeof(dest_addr_));
    dest_addr_.sin_family = AF_INET;
    dest_addr_.sin_port = htons(dest_port);

    if (inet_pton(AF_INET, dest_ip.c_str(), &dest_addr_.sin_addr) <= 0) {
        std::cerr << "UdpSocket 错误: 无效的目标IP地址 (inet_pton error: " << strerror(errno) << ")\n";
        close(sockfd_);
        sockfd_ = -1;
        return;
    }

    initialized_ = true;
    std::cout << "UdpSocket 初始化成功，默认目标: " << dest_ip << ":" << dest_port << std::endl;
}

UdpSocket::~UdpSocket() {
    if (sockfd_ >= 0) {
        std::cout << "UdpSocket: 关闭套接字 " << sockfd_ << std::endl;
        close(sockfd_);
        sockfd_ = -1;
    }
    initialized_ = false;
}

bool UdpSocket::isInitialized() const {
    return initialized_;
}

// 设置接收超时
bool UdpSocket::setReceiveTimeout(int seconds, int microseconds) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法设置超时。\n";
        return false;
    }
    struct timeval tv;
    tv.tv_sec = seconds;
    tv.tv_usec = microseconds;
    if (setsockopt(sockfd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
        std::cerr << "UdpSocket 错误: 设置接收超时失败 (setsockopt error: " << strerror(errno) << ")\n";
        return false;
    }
    return true;
}

// 接收数据包的核心方法
ssize_t UdpSocket::receivePacket(std::vector<uint8_t>& buffer, std::string& source_ip, int& source_port) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法接收数据。\n";
        return -1;
    }
    if (local_port_val_ <= 0) {
        std::cerr << "UdpSocket 错误: 未绑定到本地端口，无法接收数据。\n";
        return -1;
    }

    struct sockaddr_in src_addr;
    socklen_t src_len = sizeof(src_addr);
    
    // 预留足够大的空间来接收数据，1500是常见的MTU大小
    buffer.resize(1500); 

    ssize_t bytes_received = recvfrom(sockfd_, 
                                      buffer.data(), 
                                      buffer.size(), 
                                      0, 
                                      (struct sockaddr*)&src_addr, 
                                      &src_len);

    if (bytes_received < 0) {
        // 如果是超时错误，这不是一个致命错误，返回0表示超时
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return 0; // Timeout
        }
        // 其他错误则打印信息
        std::cerr << "UdpSocket 错误: 接收数据失败 (recvfrom error: " << strerror(errno) << ")\n";
        return -1; // Error
    }

    // 将缓冲区大小调整为实际接收到的数据大小
    buffer.resize(bytes_received);

    // 提取发送方的IP和端口
    char ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &src_addr.sin_addr, ip_str, INET_ADDRSTRLEN);
    source_ip = ip_str;
    source_port = ntohs(src_addr.sin_port);

    return bytes_received;
}

// 底层原始数据包发送函数
bool UdpSocket::sendRawPacket(const std::vector<unsigned char>& raw_packet) {
    if (raw_packet.empty()) {
        std::cerr << "UdpSocket 警告: 尝试发送空数据包。\n";
        return true; 
    }

    ssize_t bytes_sent = sendto(sockfd_, 
                              raw_packet.data(),
                              raw_packet.size(),
                              0,
                              (struct sockaddr*)&dest_addr_,
                              sizeof(dest_addr_));

    if (bytes_sent < 0) {
        std::cerr << "UdpSocket 错误: 发送数据包失败 (sendto error: " << strerror(errno) << ")\n";
        return false;
    }
    if (static_cast<size_t>(bytes_sent) != raw_packet.size()) {
        std::cerr << "UdpSocket 警告: 未能发送完整数据包。\n";
        return false;
    }
    return true;
}

// 处理 variant 的 sendPacket 函数
bool UdpSocket::sendPacket(const CommandPackets& packet) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法发送。\n";
        return false;
    }

    return std::visit([this](auto&& arg) -> bool {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, CommandPacket>) {
            return this->sendRawPacket(arg); // 调用底层发送函数
        } else {
            // DelayCommand 或其他类型不应直接通过此函数发送
            std::cerr << "UdpSocket 错误: sendPacket 仅用于发送 CommandPacket 类型。\n";
            return false;
        }
    }, packet);
}

// 发送指令列表的函数
bool UdpSocket::sendPackets(const CommandList& commands) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法发送。\n";
        return false;
    }
    if (commands.empty()) {
        std::cout << "UdpSocket: 命令列表为空，无需执行。\n";
        return true;
    }

    std::cout << "UdpSocket: 开始执行 " << commands.size() << " 条命令到 " << dest_ip_str_ << ":" << dest_port_val_ << std::endl;
    size_t success_count = 0;
    
    for (const auto& command : commands) {
        bool result = std::visit(
            [this](auto&& arg) -> bool {
                using T = std::decay_t<decltype(arg)>;
                if constexpr (std::is_same_v<T, CommandPacket>) {
                    return this->sendRawPacket(arg); // 直接调用原始发送函数
                } else if constexpr (std::is_same_v<T, DelayCommand>) {
                    std::cout << "UdpSocket: 执行延时 " << arg.microseconds << " 微秒...\n";
                    usleep(arg.microseconds);
                    return true;
                }
                return false;
            },
            command
        );

        if (result) {
            success_count++;
        } else {
            std::cerr << "UdpSocket: 执行列表中某条命令失败。\n";
        }
    }

    if (success_count == commands.size()) {
        std::cout << "UdpSocket: 所有 " << success_count << " 条命令均已成功执行。\n";
        return true;
    } else {
        std::cout << "UdpSocket: " << success_count << " / " << commands.size() << " 条命令执行成功。\n";
        return false;
    }
}

bool UdpSocket::sendRawPacket(const std::vector<uint8_t>& raw_packet, const std::string& dest_ip, int dest_port) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法发送。\n";
        return false;
    }
     if (raw_packet.empty()) {
        std::cerr << "UdpSocket 警告: 尝试发送空数据包。\n";
        return true; 
    }

    // 1. 为本次发送创建临时的目标地址结构
    struct sockaddr_in temp_dest_addr;
    memset(&temp_dest_addr, 0, sizeof(temp_dest_addr));
    temp_dest_addr.sin_family = AF_INET;
    temp_dest_addr.sin_port = htons(dest_port);

    if (inet_pton(AF_INET, dest_ip.c_str(), &temp_dest_addr.sin_addr) <= 0) {
        std::cerr << "UdpSocket 错误: 无效的目标IP地址 '" << dest_ip << "' (inet_pton error: " << strerror(errno) << ")\n";
        return false;
    }

    // 2. 使用这个临时地址结构来发送数据
    ssize_t bytes_sent = sendto(sockfd_, 
                              raw_packet.data(),
                              raw_packet.size(),
                              0,
                              (struct sockaddr*)&temp_dest_addr,
                              sizeof(temp_dest_addr));

    if (bytes_sent < 0) {
        std::cerr << "UdpSocket 错误: 发送数据包到 " << dest_ip << ":" << dest_port << " 失败 (sendto error: " << strerror(errno) << ")\n";
        return false;
    }
    if (static_cast<size_t>(bytes_sent) != raw_packet.size()) {
        std::cerr << "UdpSocket 警告: 未能发送完整数据包到 " << dest_ip << ":" << dest_port << "。\n";
        return false;
    }
    return true;
}


// 处理 variant 的 sendPacket 函数
bool UdpSocket::sendPacket(const CommandPackets& packet, const std::string& dest_ip, int dest_port) {
    if (!initialized_) {
        std::cerr << "UdpSocket 错误: 未初始化，无法发送。\n";
        return false;
    }

    return std::visit([this, &dest_ip, dest_port](auto&& arg) -> bool {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, CommandPacket>) {
            // 调用新的、可以指定目标的底层发送函数
            return this->sendRawPacket(arg, dest_ip, dest_port); 
        } else {
            std::cerr << "UdpSocket 错误: sendPacket 仅用于发送 CommandPacket 类型。\n";
            return false;
        }
    }, packet);
}