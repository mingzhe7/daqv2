#include "udpDataPacker.h"
#include "dataRing.h"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <cstring>
#include <thread>
#include <stdexcept>

// 诊断计数器（与 dataPacker / DMAClient 同一组 extern，UDP 模式只用 index 0）
namespace {
constexpr size_t kDiagMaxRings = 16;
static inline uint64_t steadyNowNs() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}
}
extern std::atomic<uint64_t> monitor_daq_dataRing_bytes_out[kDiagMaxRings];
extern std::atomic<uint64_t> monitor_daq_dataRing_last_pop_ns[kDiagMaxRings];

udpDataPacker::udpDataPacker(std::vector<dataRing*>* pRings, cudaRing1D* pR1)
    : dataPackerBase(pRings, pR1)
{
    if (!pRings || pRings->size() != 1) {
        throw std::invalid_argument("udpDataPacker requires exactly 1 dataRing");
    }
    return_queue = std::make_unique<ThreadSafeQueue<returnData>>();
}

udpDataPacker::~udpDataPacker() {
    if (runCtrl) stop();
    release();
}

int udpDataPacker::init() {
    if (!pRings || !pPointer) {
        std::cerr << "[udpDataPacker] init failed: pRings or pPointer is NULL" << std::endl;
        return -1;
    }
    isConfigured = true;
    std::cout << "[udpDataPacker] initialized (1 ring, parse + aggregate threads)" << std::endl;
    return 0;
}

int udpDataPacker::release()   { return 0; }
int udpDataPacker::configure() { isConfigured = true; return 0; }
int udpDataPacker::exit()      { if (runCtrl) stop(); return 0; }

int udpDataPacker::start() {
    if (runCtrl) return 1;
    runCtrl = true;
    packet_queue.reset();
    if (return_queue) return_queue->reset();
    ringProcessingThread = std::thread(&udpDataPacker::runRingProcessing, this);
    aggregateThread      = std::thread(&udpDataPacker::aggregateDataThreadFunc, this);
    std::cout << "[udpDataPacker] started" << std::endl;
    return 0;
}

int udpDataPacker::stop() {
    if (!runCtrl) return 1;
    runCtrl = false;
    if (ringProcessingThread.joinable()) ringProcessingThread.join();
    if (aggregateThread.joinable())      aggregateThread.join();
    std::cout << "[udpDataPacker] stopped" << std::endl;
    return 0;
}

void udpDataPacker::parseTpx4Header(const uint8_t* headerBuffer, uint64_t& pid, uint16_t& sid) {
    // 与 dataPacker.cpp:532-541 完全一致
    pid = (*reinterpret_cast<const uint64_t*>(headerBuffer + 24)) / 65536;
    sid = (*reinterpret_cast<const uint64_t*>(headerBuffer + 24)) % 65536 / 128;
}

// ============================================================================
// 解析线程：照搬 dataPacker::runRingProcessing 的"读 ring → 解析 → push 到
// packet_queue → 外层从 return_queue pop 反馈 → popSnap"骨架，只有这些差异：
//   - 单 ring（ringIndex 恒为 0，不需要参数）
//   - 删除 LocalChannelGroupState / processLocalPacket / submitChannelData
//     （grouping 用的本地缓存）
//   - 删除 has_end_marker_packet.store + group_cv.notify_all（grouping 同步）
//   - 保留 packet_queue.push(packet)
// ============================================================================
void udpDataPacker::runRingProcessing() {
    const unsigned int HEADER_SIZE = HEADER_PARSE_SIZE; // 40

    enum ParseState { SEEKING_HEADER, VERIFY_TAIL };

    dataRing* currentRing = (*pRings)[0];
    if (!currentRing) {
        std::cerr << "[udpDataPacker::runRingProcessing] ring is NULL" << std::endl;
        return;
    }

    ParseState state        = SEEKING_HEADER;
	    uint32_t   packetSize   = 0;
	    uint64_t   pid          = 0;
	    uint16_t   sid          = 0;
	    uint64_t   t0           = 0;
	    uint64_t   t0Sync       = 0;
	    uint8_t    febId        = 0;
	    uint8_t    tpx4Id       = 0;
	    uint64_t   sizeField    = 0;
	    uint32_t   expect_nByte = HEADER_SIZE;
	    uint8_t    headerBuffer[HEADER_SIZE];
	    void*      packet_ptr   = nullptr;
    size_t     pushSize     = 0;
    bool       isFirstInvalid = true;

    uint64_t ringSnap = 0, readSnap = 0;

    while (runCtrl) {
        try {
            ringSnap = currentRing->setSnap();

            if (ringSnap <= readSnap) {
                currentRing->popSnap(0);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }

            bool isPackingReady = true;
            while (isPackingReady && runCtrl) {
                bool ready = (ringSnap >= (readSnap + expect_nByte));
                if (!ready) { isPackingReady = false; continue; }

                switch (state) {
                case SEEKING_HEADER: {
                    size_t readSize = currentRing->snapRead(headerBuffer, readSnap, HEADER_SIZE);
                    if (readSize < HEADER_SIZE) { isPackingReady = false; break; }

                    uint64_t header = *reinterpret_cast<uint64_t*>(headerBuffer);

                    if (header == TPX4_DATA_HEADER || header == TPX4_LASTROUND_HEADER) {
                        unsigned int ptr_offset = 8;
	                        packet_ptr = currentRing->getSnapPtr(readSnap, ptr_offset);

	                        parseTpx4Header(headerBuffer, pid, sid);

	                        t0        = *reinterpret_cast<uint64_t*>(headerBuffer + 8);
	                        t0Sync    = *reinterpret_cast<uint64_t*>(headerBuffer + 16);
	                        uint64_t pidSidWord = *reinterpret_cast<uint64_t*>(headerBuffer + 24);
	                        febId     = (pidSidWord & 0x7F) >> 2;
	                        tpx4Id    = pidSidWord & 0x3;
	                        sizeField = *reinterpret_cast<uint64_t*>(headerBuffer + 32);
	                        packetSize = 56 + sizeField * 8;

	                        static uint64_t valid_header_count = 0;
	                        if (++valid_header_count <= 50 || valid_header_count % 100 == 0) {
	                            std::cout << "[udpDataPacker] header #" << valid_header_count
	                                      << " magic=0x" << std::hex << header
	                                      << " T0=0x" << t0
	                                      << " T0_sync=0x" << t0Sync
	                                      << std::dec
	                                      << " PID=" << pid
	                                      << " SID=" << sid
	                                      << " FEB=" << static_cast<int>(febId)
	                                      << " TPX4=" << static_cast<int>(tpx4Id)
	                                      << " sizeField=" << sizeField
	                                      << " packetSize=" << packetSize
	                                      << std::endl;
	                        }

	                        state         = VERIFY_TAIL;
	                        expect_nByte  = packetSize - HEADER_SIZE;
                        readSnap     += HEADER_SIZE;
                        pushSize     += HEADER_SIZE;
                    } else {
                        readSnap     += 8;
                        pushSize     += 8;
                        expect_nByte  = HEADER_SIZE;
                        state         = SEEKING_HEADER;

                        if (isFirstInvalid) {
                            isFirstInvalid = false;
                            std::cout << "[udpDataPacker] 无效包头，继续寻找下一个包头: 0x"
                                      << std::hex << std::setw(16) << std::setfill('0')
                                      << header << std::dec << std::endl;
                        }
                    }
                    break;
                }

                case VERIFY_TAIL: {
                    uint64_t tailMagic = 0;
                    size_t tailReadSize = currentRing->snapRead(
                        &tailMagic,
                        readSnap + expect_nByte - sizeof(uint64_t),
                        sizeof(uint64_t));

                    if (tailReadSize < sizeof(uint64_t)) {
                        isPackingReady = false;
                        state          = VERIFY_TAIL;
                        break;
                    }

	                    if (tailMagic == PACKET_END_MAGIC) {
	                        pushSize += packetSize - HEADER_SIZE;
	                        readSnap += packetSize - HEADER_SIZE;
	                        isFirstInvalid = true;

	                        static uint64_t complete_packet_count = 0;
	                        if (++complete_packet_count <= 50 || complete_packet_count % 100 == 0) {
	                            std::cout << "[udpDataPacker] complete packet #" << complete_packet_count
	                                      << " PID=" << pid
	                                      << " SID=" << sid
	                                      << " TPX4=" << static_cast<int>(tpx4Id)
	                                      << " payloadEvents=" << sizeField
	                                      << " packetSize=" << packetSize
	                                      << " tail=0x" << std::hex << tailMagic << std::dec
	                                      << std::endl;
	                        }
	                        if (*reinterpret_cast<uint64_t*>(headerBuffer) == TPX4_LASTROUND_HEADER) {
	                            static uint64_t last_round_count = 0;
	                            std::cout << "[udpDataPacker] ★ T0/LASTROUND complete #"
	                                      << ++last_round_count
	                                      << " PID=" << pid
	                                      << " SID=" << sid
	                                      << " TPX4=" << static_cast<int>(tpx4Id)
	                                      << " payloadEvents=" << sizeField
	                                      << std::endl;
	                        }

	                        PacketInfo packet;
	                        packet.head      = *reinterpret_cast<uint64_t*>(headerBuffer);
                        packet.ptr       = static_cast<char*>(packet_ptr);
                        packet.pid       = pid;
                        packet.sid       = sid;
                        packet.size      = packetSize;
                        packet.ringIndex = 0;
                        packet.pushSize  = pushSize;

                        packet_queue.push(packet);
                        pushSize = 0;
		                    } else {
		                        static uint64_t bad_tail_count = 0;
		                        if (++bad_tail_count <= 50 || bad_tail_count % 100 == 0) {
		                            std::cout << "[udpDataPacker] tail mismatch #" << bad_tail_count
		                                      << " PID=" << pid
		                                      << " SID=" << sid
		                                      << " TPX4=" << static_cast<int>(tpx4Id)
		                                      << " payloadEvents=" << sizeField
		                                      << " packetSize=" << packetSize
		                                      << " expected=0x" << std::hex << PACKET_END_MAGIC
		                                      << " got=0x" << tailMagic
		                                      << std::dec
		                                      << std::endl;
		                        }
		                        // 与 dataPacker.cpp:447 一致：回退到 8B 边界重寻头
		                        readSnap = readSnap - HEADER_SIZE + 8;
		                        pushSize = pushSize - HEADER_SIZE + 8;
		                    }

                    state        = SEEKING_HEADER;
                    expect_nByte = HEADER_SIZE;
                    break;
                }
                } // switch
            }

            // 从 return_queue 取累积反馈，popSnap 并回退 readSnap（与 dataPacker
            // 外层完全一致）
            uint64_t totalReturnSize = 0;
            bool hasReturnData = false;
            returnData retData;
            while (return_queue->pop(retData)) {
                totalReturnSize += retData.size;
                hasReturnData = true;
            }

            if (hasReturnData) {
                currentRing->popSnap(totalReturnSize);
                if (totalReturnSize > 0) {
                    monitor_daq_dataRing_bytes_out[0].fetch_add(totalReturnSize,
                                                                std::memory_order_relaxed);
                    monitor_daq_dataRing_last_pop_ns[0].store(steadyNowNs(),
                                                              std::memory_order_relaxed);
                }
                readSnap -= totalReturnSize;
            } else {
                currentRing->popSnap(0);
            }
        } catch (const std::exception& e) {
            std::cerr << "[udpDataPacker::runRingProcessing] exception: " << e.what() << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        } catch (...) {
            std::cerr << "[udpDataPacker::runRingProcessing] unknown exception" << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

// ============================================================================
// aggregate 线程：照 dataPacker::aggregateDataThreadFunc 风格，但直接消费
// packet_queue（dataPacker 消费 completed_group_queue 的 T0Group，我们去掉
// 那一层）。aux[0..2] / aux[3..] 写入语义和 dataPacker 完全一致。
// ============================================================================
void udpDataPacker::aggregateDataThreadFunc() {
    while (runCtrl || !packet_queue.empty()) {
        try {
            aggregateAndPackNextBar();
        } catch (const std::exception& e) {
            std::cerr << "[udpDataPacker::aggregateDataThreadFunc] exception: "
                      << e.what() << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        } catch (...) {
            std::cerr << "[udpDataPacker::aggregateDataThreadFunc] unknown exception" << std::endl;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    std::cout << "[udpDataPacker] aggregate thread stopped." << std::endl;
}

void udpDataPacker::aggregateAndPackNextBar() {
    PacketInfo current_packet;
    if (!packet_queue.wait_and_pop(current_packet, std::chrono::milliseconds(10))) {
        return;  // 超时，外层循环再来
    }

    // 申请一个 bar
    void** writeBar = pPointer->getWriteBar();
    while (writeBar == nullptr && runCtrl) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        writeBar = pPointer->getWriteBar();
    }
    if (writeBar == nullptr) {
        // 程序关闭：把包放回队列头，下次启动可以继续（与 dataPacker push_front 同语义）
        packet_queue.push_front(std::move(current_packet));
        return;
    }

    char* writeBuffer = static_cast<char*>(*writeBar);
    int*  auxPtr      = pPointer->getAux(writeBar);
    const uint64_t BAR_LENGTH   = pPointer->getBarLength();
    const uint64_t AUX_CAPACITY = pPointer->getAuxSize();

    uint64_t bytesWrittenToBar = 0;
    int      packetCountInBar  = 0;
    uint64_t accumulatedPushSize = 0;

    auto writeOnePacketToBar = [&](const PacketInfo& pkt) -> bool {
        // 空间检查：bar 字节剩余 + aux 槽位（aux[0..2] 是元数据头）
        if (bytesWrittenToBar + pkt.size > BAR_LENGTH ||
            static_cast<uint64_t>(3 + packetCountInBar + 1) > AUX_CAPACITY) {
            return false;  // 装不下
        }
        // dmaRead2 在 snapSignal=0 时才能工作；本线程在外层 popSnap 之后跑（即
        // 解析线程的外层间隙），与 dataPacker 同样的"异步释放"安全期。
        (*pRings)[0]->dmaRead2(writeBuffer + bytesWrittenToBar,
                               pkt.size,
                               pkt.ptr,
                               /*isafterRead=*/false);
        auxPtr[3 + packetCountInBar] = pkt.size;
        bytesWrittenToBar  += pkt.size;
        packetCountInBar   += 1;
        accumulatedPushSize += pkt.pushSize;
        return true;
    };

    // 写入当前包；如果一上来就装不下，回退到队列头
    if (!writeOnePacketToBar(current_packet)) {
        packet_queue.push_front(std::move(current_packet));
    } else {
        // 当前包写入成功，继续攒包（与 dataPacker 一致，bar 越满越好）
        while (runCtrl) {
            PacketInfo next;
            if (!packet_queue.wait_and_pop(next, std::chrono::milliseconds(10))) break;
            if (!writeOnePacketToBar(next)) {
                packet_queue.push_front(std::move(next));
                break;
            }
        }
    }

	    if (packetCountInBar > 0) {
	        // aux 元数据与 dataPacker::aggregateAndPackNextBar 完全一致
	        auxPtr[0] = packetCountInBar;
	        auxPtr[1] = LOGICAL_HEADER_SIZE;   // 40
	        auxPtr[2] = END_SIZE;              // 16
	        pPointer->afterWrite();

	        static uint64_t udp_bar_count = 0;
	        if (++udp_bar_count <= 50 || udp_bar_count % 100 == 0) {
	            std::cout << "[udpDataPacker] bar committed #" << udp_bar_count
	                      << " packets=" << packetCountInBar
	                      << " bytes=" << bytesWrittenToBar
	                      << " auxHead=" << auxPtr[1]
	                      << " auxEnd=" << auxPtr[2]
	                      << std::endl;
	        }

	        // 反馈解析线程：可以 popSnap 这么多字节了
	        if (accumulatedPushSize > 0) {
            returnData rd;
            rd.size = accumulatedPushSize;
            return_queue->push(rd);
        }
    }
}
