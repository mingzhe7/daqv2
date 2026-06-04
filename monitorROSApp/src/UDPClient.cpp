#include "UDPClient.h"
#include "UdpSocket.h"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <sys/socket.h>

namespace {

constexpr uint64_t kTpx4DataHeader = 0xa0a0a0a0b0b0b0b0ULL;
constexpr uint64_t kTpx4LastRoundHeader = 0xc0c0c0c0d0d0d0d0ULL;

uint32_t readU32Be(const uint8_t* data) {
    return (static_cast<uint32_t>(data[0]) << 24) |
           (static_cast<uint32_t>(data[1]) << 16) |
           (static_cast<uint32_t>(data[2]) << 8) |
           static_cast<uint32_t>(data[3]);
}

void appendU64Host(std::vector<uint8_t>& out, uint64_t value) {
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}

bool isTpx4EventPacket(const std::vector<uint8_t>& packet, bool& isLast) {
    isLast = false;
    if (packet.size() < 56 || (packet.size() % 4) != 0) {
        return false;
    }

    const uint32_t head0 = readU32Be(packet.data());
    const uint32_t head1 = readU32Be(packet.data() + 4);
    if (head0 == 0xa0a0a0a0 && head1 == 0xb0b0b0b0) {
        return true;
    }
    if (head0 == 0xc0c0c0c0 && head1 == 0xd0d0d0d0) {
        isLast = true;
        return true;
    }
    return false;
}

bool convertQtEventPacketToIocPacket(const std::vector<uint8_t>& in,
                                     std::vector<uint8_t>& out,
                                     bool& isEmptyPayload) {
    bool isLast = false;
    if (!isTpx4EventPacket(in, isLast)) {
        return false;
    }
    if (in.size() < 56) {
        return false;
    }

    const size_t wordCount = in.size() / 4;
    const uint32_t tail0 = readU32Be(in.data() + in.size() - 8);
    const uint32_t tail1 = readU32Be(in.data() + in.size() - 4);
    if (tail0 != 0xe0e0e0e0 || tail1 != 0xccddeeff) {
        return false;
    }

    const uint32_t sizeWord = readU32Be(in.data() + 36);
    const size_t dataWordCount32 = static_cast<size_t>(sizeWord) * 2;
    const size_t expectedWords32 = 2 + 8 + dataWordCount32 + 2 + 2;
    if (expectedWords32 > wordCount) {
        return false;
    }

    isEmptyPayload = (sizeWord == 0);
    out.clear();
    out.reserve(expectedWords32 * 4);

    const uint64_t header = isLast ? kTpx4LastRoundHeader : kTpx4DataHeader;
    appendU64Host(out, header);

    for (size_t wordIndex = 2; wordIndex < expectedWords32; wordIndex += 2) {
        const uint64_t high = readU32Be(in.data() + wordIndex * 4);
        const uint64_t low = readU32Be(in.data() + (wordIndex + 1) * 4);
        appendU64Host(out, (high << 32) | low);
    }

    return true;
}

} // namespace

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
    std::cout << "[UDPClient] started, recv local port " << cfg.localListenPort
              << ", control target " << cfg.targetIp << ":" << cfg.targetPort
              << std::endl;
}

void UDPClient::stop() {
    if (!runCtrl) return;
    runCtrl = false;
    if (recvThread.joinable()) recvThread.join();
    std::cout << "[UDPClient] stopped. bytes=" << m_bytes
              << " datagrams=" << m_datagrams
              << " ringFails=" << m_ringFails
              << " rbcpResponses=" << m_rbcp
              << " emptyEvents=" << m_emptyEvents
              << " badEvents=" << m_badEvents << std::endl;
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

        bool isEmptyPayload = false;
        std::vector<uint8_t> iocPacket;
        if (convertQtEventPacketToIocPacket(buf, iocPacket, isEmptyPayload)) {
            if (isEmptyPayload) {
                m_emptyEvents += 1;
                if (m_emptyEvents.load() <= 10) {
                    std::cout << "[UDPClient] received empty TPX4 event datagram, bytes="
                              << n << std::endl;
                }
                continue;
            }
            void* wp = ring->getWrite(static_cast<unsigned>(iocPacket.size()));
            if (wp) {
                std::memcpy(wp, iocPacket.data(), iocPacket.size());
                ring->afterWrite(static_cast<unsigned>(iocPacket.size()));
                m_bytes      += iocPacket.size();
                m_datagrams  += 1;
                static uint64_t eventWriteCount = 0;
                const uint32_t sizeWord = (buf.size() >= 40) ? readU32Be(buf.data() + 36) : 0;
                if (++eventWriteCount <= 50 || eventWriteCount % 100 == 0) {
                    std::cout << "[UDPClient] event packet written #" << eventWriteCount
                              << " src=" << srcIp << ":" << srcPort
                              << " udpBytes=" << n
                              << " ringBytes=" << iocPacket.size()
                              << " sizeWord=" << sizeWord
                              << std::endl;
                }
            } else {
                m_ringFails += 1;
                if (m_ringFails.load() <= 10) {
                    std::cerr << "[UDPClient] dataRing write failed for event packet, bytes="
                              << iocPacket.size() << std::endl;
                }
            }
            continue;
        }

        bool looksLikeEvent = false;
        if (n >= 8) {
            bool isLast = false;
            looksLikeEvent = isTpx4EventPacket(buf, isLast);
            if (!looksLikeEvent) {
                uint64_t head;
                std::memcpy(&head, buf.data(), sizeof(head));
                if (head == TPX4_DATA_HEADER || head == TPX4_LASTROUND_HEADER) {
                    looksLikeEvent = true;
                }
            }
            if (looksLikeEvent) {
                m_badEvents += 1;
                if (m_badEvents.load() <= 10) {
                    const uint32_t head0 = (buf.size() >= 4) ? readU32Be(buf.data()) : 0;
                    const uint32_t head1 = (buf.size() >= 8) ? readU32Be(buf.data() + 4) : 0;
                    const uint32_t tail0 = (buf.size() >= 8) ? readU32Be(buf.data() + buf.size() - 8) : 0;
                    const uint32_t tail1 = (buf.size() >= 4) ? readU32Be(buf.data() + buf.size() - 4) : 0;
                    std::cerr << "[UDPClient] dropped malformed TPX4 event datagram, bytes="
                              << n
                              << " head=0x" << std::hex << std::setw(8) << std::setfill('0') << head0
                              << "_0x" << std::setw(8) << head1
                              << " tail=0x" << std::setw(8) << tail0
                              << "_0x" << std::setw(8) << tail1
                              << std::dec << std::setfill(' ')
                              << std::endl;
                }
                continue;
            }

            uint64_t head;
            std::memcpy(&head, buf.data(), sizeof(head));
            if (head == TPX4_DATA_HEADER || head == TPX4_LASTROUND_HEADER) {
                void* wp = ring->getWrite(static_cast<unsigned>(buf.size()));
                if (wp) {
                    std::memcpy(wp, buf.data(), buf.size());
                    ring->afterWrite(static_cast<unsigned>(buf.size()));
                    m_bytes      += buf.size();
                    m_datagrams  += 1;
                    static uint64_t rawEventWriteCount = 0;
                    if (++rawEventWriteCount <= 50 || rawEventWriteCount % 100 == 0) {
                        std::cout << "[UDPClient] raw IOC event packet written #"
                                  << rawEventWriteCount
                                  << " src=" << srcIp << ":" << srcPort
                                  << " ringBytes=" << buf.size()
                                  << std::endl;
                    }
                } else {
                    m_ringFails += 1;
                    if (m_ringFails.load() <= 10) {
                        std::cerr << "[UDPClient] dataRing write failed for raw IOC packet, bytes="
                                  << buf.size() << std::endl;
                    }
                }
                continue;
            }
        }

        // 非数据帧 → 当 RBCP 响应转回 rbcpConfig
        pRbcp->onPacketReceived(buf, srcIp, srcPort);
        m_rbcp += 1;
    }
}
