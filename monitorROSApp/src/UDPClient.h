#ifndef UDPCLIENT_H
#define UDPCLIENT_H

#include "dataRing.h"
#include "rbcpConfig.h"
#include <vector>
#include <string>
#include <thread>
#include <atomic>
#include <cstdint>

struct UDPClientConfig {
    // 网络地址（DMA 模式下也用：rbcpConfig 内部通过 UdpSocket 跟电子学通命令）
    std::string targetIp        = "192.168.0.3";    // 发命令的目标 IP（电子学）
    uint16_t    targetPort      = 6666;             // 电子学命令端口
    uint16_t    localListenPort = 8080;             // 本机监听端口（收数据/命令响应）

    uint32_t recvBufBytes     = 16 * 1024 * 1024;   // SO_RCVBUF
    uint32_t maxDatagramBytes = 9000;               // 巨型帧上限（仅作为参数留位）
    uint32_t timeoutMs        = 1000;               // recv 超时
};

/**
 * UDPClient：UDP 模式下唯一的接收线程，借用 rbcpConfig 持有的 UdpSocket。
 * 按包头 magic 分流：
 *   - TPX4_DATA_HEADER / TPX4_LASTROUND_HEADER → 写 dataRing[0]
 *   - 其它 → 转交 rbcpConfig 走 RBCP 响应回调链路
 *
 * 与 DMAClient 在 rosMonitor 中是二选一关系，DMA 模式下不构造。
 */
class UDPClient {
public:
    UDPClient(std::vector<dataRing*>* pRings,        // 必须 size()==1
              rbcpConfig*             pRbcp,         // 借 socket + 转交 RBCP 响应
              const UDPClientConfig&  cfg);
    ~UDPClient();

    void start();
    void stop();

    // 诊断（仅日志/调试用，无 EPICS PV）
    uint64_t bytesReceived()     const { return m_bytes.load();    }
    uint64_t datagramsReceived() const { return m_datagrams.load();}
    uint64_t ringWriteFailures() const { return m_ringFails.load();}
    uint64_t rbcpResponses()     const { return m_rbcp.load();     }

private:
    void runRecvLoop();

    std::vector<dataRing*>* pRs;
    rbcpConfig*             pRbcp;
    UDPClientConfig         cfg;
    std::thread             recvThread;
    std::atomic<bool>       runCtrl{false};
    std::atomic<uint64_t>   m_bytes{0}, m_datagrams{0}, m_ringFails{0}, m_rbcp{0};
    std::atomic<uint64_t>   m_emptyEvents{0};
    std::atomic<uint64_t>   m_badEvents{0};

    // Internal IOC packet words are host-order uint64_t values. Hardware UDP
    // packets arrive as big-endian 32-bit words, matching the Qt decoder.
    static constexpr uint64_t TPX4_DATA_HEADER      = 0xa0a0a0a0b0b0b0b0ULL;
    static constexpr uint64_t TPX4_LASTROUND_HEADER = 0xc0c0c0c0d0d0d0d0ULL;
    static constexpr uint64_t PACKET_END_MAGIC      = 0xe0e0e0e0ccddeeffULL;
};

#endif // UDPCLIENT_H
