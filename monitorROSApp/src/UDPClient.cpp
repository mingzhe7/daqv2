#include "UDPClient.h"
#include "UdpSocket.h"
#include <iostream>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <sys/socket.h>

UDPClient::UDPClient(std::vector<dataRing*>* pRings,
                     rbcpConfig*             pRbcp_,
                     const UDPClientConfig&  cfg_)
    : pRs(pRings), pRbcp(pRbcp_), cfg(cfg_)
{
    if (!pRs || pRs->size() != 1) {
        throw std::invalid_argument("UDPClient requires exactly 1 dataRing");
    }
    if (!pRbcp) {
        throw std::invalid_argument("UDPClient requires rbcpConfig pointer");
    }
    std::cout << "[UDPClient] created" << std::endl;
}

UDPClient::~UDPClient() {
    if (runCtrl) stop();
}

void UDPClient::start() {
    if (runCtrl) return;

    auto* sock = pRbcp->getSocket();
    if (!sock || !sock->isInitialized()) {
        std::cerr << "[UDPClient] cannot start: rbcpConfig socket not initialized" << std::endl;
        return;
    }
    // 注意：cfg.recvBufBytes 暂未生效——UdpSocket 没暴露 fd 也没 setsockopt 入口。
    // 联调发现丢包再升级 UdpSocket 加 setRecvBuf() 或在此处直接 setsockopt(getFd, ...)。
    sock->setReceiveTimeout(cfg.timeoutMs / 1000,
                            (cfg.timeoutMs % 1000) * 1000);

    runCtrl = true;
    recvThread = std::thread(&UDPClient::runRecvLoop, this);
    std::cout << "[UDPClient] started" << std::endl;
}

void UDPClient::stop() {
    if (!runCtrl) return;
    runCtrl = false;
    if (recvThread.joinable()) recvThread.join();
    std::cout << "[UDPClient] stopped. bytes=" << m_bytes
              << " datagrams=" << m_datagrams
              << " ringFails=" << m_ringFails
              << " rbcpResponses=" << m_rbcp << std::endl;
}

void UDPClient::runRecvLoop() {
    auto* sock = pRbcp->getSocket();
    auto* ring = (*pRs)[0];

    std::vector<uint8_t> buf;
    std::string srcIp;
    int srcPort = 0;

    while (runCtrl) {
        ssize_t n = sock->receivePacket(buf, srcIp, srcPort);
        if (n == 0) continue;                     // 超时
        if (n  < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        // magic 分流（基于报文前 8 字节）
        if (n >= 8) {
            uint64_t head;
            std::memcpy(&head, buf.data(), sizeof(head));
            if (head == TPX4_DATA_HEADER || head == TPX4_LASTROUND_HEADER) {
                void* wp = ring->getWrite(static_cast<unsigned>(n));
                if (wp) {
                    std::memcpy(wp, buf.data(), n);
                    ring->afterWrite(static_cast<unsigned>(n));
                    m_bytes      += n;
                    m_datagrams  += 1;
                } else {
                    m_ringFails += 1;
                }
                continue;
            }
        }

        // 非数据帧 → 当 RBCP 响应转回 rbcpConfig
        pRbcp->onPacketReceived(buf, srcIp, srcPort);
        m_rbcp += 1;
    }
}
