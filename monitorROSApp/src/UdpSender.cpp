#include "UdpSender.h"
#include <iostream>
#include <cstring> // For memset

UdpSender::UdpSender(const std::string& ip, int port) : 
    sockfd_(-1), 
    initialized_(false),
    dest_ip_str_(ip),
    dest_port_val_(port) {

    // 1. 创建UDP套接字
    sockfd_ = socket(AF_INET, SOCK_DGRAM, 0);
    if (sockfd_ < 0) {
        std::cerr << "UdpSender 错误: 无法创建套接字 (socket error: " << strerror(errno) << ")\n";
        return; // 保持 initialized_ 为 false
    }

    // 2. 设置目标地址结构
    memset(&dest_addr_, 0, sizeof(dest_addr_)); // 清零结构体
    dest_addr_.sin_family = AF_INET;           // IPv4
    dest_addr_.sin_port = htons(port);         // 设置端口号 (网络字节序)

    // 将IP地址字符串转换为网络格式
    if (inet_pton(AF_INET, ip.c_str(), &dest_addr_.sin_addr) <= 0) {
        std::cerr << "UdpSender 错误: 无效的IP地址或地址转换失败 (inet_pton error: " << strerror(errno) << ")\n";
        close(sockfd_); // 关闭已创建的套接字
        sockfd_ = -1;
        return; // 保持 initialized_ 为 false
    }

    initialized_ = true;
    std::cout << "UdpSender 初始化成功，目标: " << ip << ":" << port << std::endl;
}

UdpSender::~UdpSender() {
    if (sockfd_ >= 0) {
        std::cout << "UdpSender: 关闭套接字 " << sockfd_ << std::endl;
        close(sockfd_);
        sockfd_ = -1;
    }
    initialized_ = false;
}

bool UdpSender::isInitialized() const {
    return initialized_;
}

bool UdpSender::sendPacket(const CommandPackets& packet) {
    if (!initialized_) {
        std::cerr << "UdpSender 错误: 未初始化，无法发送数据包。\n";
        return false;
    }

    // 使用 std::visit 处理 variant
    return std::visit([this](auto&& arg) -> bool {
        using T = std::decay_t<decltype(arg)>;

        if constexpr (std::is_same_v<T, std::vector<unsigned char>>) {
            // 处理 vector 类型（原始数据包）
            if (arg.empty()) {
                std::cerr << "UdpSender 警告: 尝试发送空数据包。\n";
                return true; // 或根据需求返回 false
            }

            ssize_t bytes_sent = sendto(sockfd_, 
                                      arg.data(),    // 指向数据的指针
                                      arg.size(),    // 数据长度
                                      0,            // 标志位
                                      (struct sockaddr*)&dest_addr_,
                                      sizeof(dest_addr_));

            if (bytes_sent < 0) {
                std::cerr << "UdpSender 错误: 发送数据包失败 (error: " << strerror(errno) << ")\n";
                return false;
            }
            if (static_cast<size_t>(bytes_sent) != arg.size()) {
                std::cerr << "UdpSender 警告: 未能发送完整数据包\n";
                return false;
            }
            return true;
        }
        else if constexpr (std::is_same_v<T, DelayCommand>) {
            // 如果是DelayCommand，不应在此处处理
            std::cerr << "UdpSender 错误: 意外的DelayCommand类型\n";
            return false;
        }
        else {
            // 处理其他未预期的类型
            std::cerr << "UdpSender 错误: 未知的数据包类型\n";
            return false;
        }
    }, packet);
}


// 函数签名需要修改，接收新的 CommandList 类型
bool UdpSender::sendPackets(const CommandList& commands) {
    if (!initialized_) {
        std::cerr << "UdpSender 错误: 未初始化，无法发送。\n";
        return false;
    }
    if (commands.empty()) {
        std::cout << "UdpSender: 命令列表为空，无需执行。\n";
        return true;
    }

    std::cout << "UdpSender: 开始执行 " << commands.size() << " 条命令到 " << dest_ip_str_ << ":" << dest_port_val_ << std::endl;
    size_t success_count = 0;
    
    // 遍历新的命令列表
    for (const auto& command : commands) {
        // 使用 std::visit 来自动匹配 variant 中的类型
        bool result = std::visit(
            [this](auto&& arg) -> bool {
                using T = std::decay_t<decltype(arg)>;

                // 如果 variant 中的类型是 CommandPacket
                if constexpr (std::is_same_v<T, CommandPacket>) {
                    return this->sendPacket(arg); // 调用发送函数
                }
                // 如果 variant 中的类型是 DelayCommand
                else if constexpr (std::is_same_v<T, DelayCommand>) {
                    std::cout << "UdpSender: 执行延时 " << arg.microseconds << " 微秒...\n";
                    usleep(arg.microseconds); // 执行延时
                    return true; // 延时操作本身总是“成功”的
                }
                return false; // 
            },
            command
        );

        if (result) {
            success_count++;
        } else {
            std::cerr << "UdpSender: 执行列表中某条命令失败，可能中止执行。\n";
            
        }
    }

    if (success_count == commands.size()) {
        std::cout << "UdpSender: 所有 " << success_count << " 条命令均已成功执行。\n";
        return true;
    } else {
        std::cout << "UdpSender: " << success_count << " / " << commands.size() << " 条命令执行成功。\n";
        return false;
    }
}