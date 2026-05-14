#include "udpDataPacker.h"
#include "dataRing.h"
#include <iostream>
#include <chrono>
#include <cstring>
#include <thread>
#include <stdexcept>

udpDataPacker::udpDataPacker(std::vector<dataRing*>* pRings, cudaRing1D* pR1)
    : dataPackerBase(pRings, pR1)
{
    if (!pRings || pRings->size() != 1) {
        throw std::invalid_argument("udpDataPacker requires exactly 1 dataRing");
    }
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
    std::cout << "[udpDataPacker] initialized (1 ring, single pipeline)" << std::endl;
    return 0;
}

int udpDataPacker::release()   { return 0; }
int udpDataPacker::configure() { isConfigured = true; return 0; }
int udpDataPacker::exit()      { if (runCtrl) stop(); return 0; }

int udpDataPacker::start() {
    if (runCtrl) return 1;
    runCtrl = true;
    pipelineThread = std::thread(&udpDataPacker::runSinglePipeline, this);
    std::cout << "[udpDataPacker] started" << std::endl;
    return 0;
}

int udpDataPacker::stop() {
    if (!runCtrl) return 1;
    runCtrl = false;
    if (pipelineThread.joinable()) pipelineThread.join();
    std::cout << "[udpDataPacker] stopped" << std::endl;
    return 0;
}

void udpDataPacker::runSinglePipeline() {
    auto* ring = (*pRings)[0];
    uint64_t readSnap = 0;

    void**   writeBar          = nullptr;
    int*     auxPtr            = nullptr;
    uint64_t bytesWrittenToBar = 0;
    int      packetCountInBar  = 0;
    const uint64_t BAR_LENGTH   = pPointer->getBarLength();
    const uint64_t AUX_CAPACITY = pPointer->getAuxSize();

    auto acquireBar = [&]() -> bool {
        while (runCtrl && (writeBar = pPointer->getWriteBar()) == nullptr) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!writeBar) return false;
        auxPtr            = pPointer->getAux(writeBar);
        bytesWrittenToBar = 0;
        packetCountInBar  = 0;
        return true;
    };

    auto commitBar = [&]() {
        auxPtr[0] = packetCountInBar;
        auxPtr[1] = LOGICAL_HEADER_SIZE;   // 32
        auxPtr[2] = END_SIZE;              // 24
        pPointer->afterWrite();
        writeBar = nullptr;
    };

    if (!acquireBar()) return;

    while (runCtrl) {
        uint64_t ringSnap = ring->setSnap();
        if (ringSnap <= readSnap) {
            ring->popSnap(0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        uint64_t consumedThisRound = 0;

        while (readSnap + HEADER_PARSE_SIZE <= ringSnap && runCtrl) {
            // 1) 读 40B 头
            uint8_t headerBuf[HEADER_PARSE_SIZE];
            ring->snapRead(headerBuf, readSnap, HEADER_PARSE_SIZE);
            uint64_t head;
            std::memcpy(&head, headerBuf, sizeof(head));

            // 2) 寻头：magic 不匹配则前进 8B 重找
            if (head != TPX4_DATA_HEADER && head != TPX4_LASTROUND_HEADER) {
                readSnap          += 8;
                consumedThisRound += 8;
                continue;
            }

            // 3) packetSize = 56 + sizeField*8（与 dataPacker.cpp:257 同公式）
            uint64_t sizeField;
            std::memcpy(&sizeField, headerBuf + 32, sizeof(sizeField));
            uint32_t packetSize = 56 + static_cast<uint32_t>(sizeField) * 8;

            // 4) 整包尚未到齐 → 等下一轮快照
            if (readSnap + packetSize > ringSnap) break;

            // 5) 验尾：末 8B 应为 PACKET_END_MAGIC
            uint64_t tailMagic = 0;
            ring->snapRead(&tailMagic,
                           readSnap + packetSize - sizeof(uint64_t),
                           sizeof(uint64_t));
            if (tailMagic != PACKET_END_MAGIC) {
                // 与 dataPacker.cpp:447 一致：回退 8B 重寻头
                readSnap          += 8;
                consumedThisRound += 8;
                continue;
            }

            // 6) 写 bar；空间不够则 commit + acquire 下一个 bar
            if (bytesWrittenToBar + packetSize > BAR_LENGTH ||
                static_cast<uint64_t>(3 + packetCountInBar + 1) > AUX_CAPACITY) {
                commitBar();
                if (!acquireBar()) goto out;
            }

            {
                char* writeBuffer = static_cast<char*>(*writeBar);
                unsigned ptrOff = 8;
                void* packetPtr = ring->getSnapPtr(readSnap, ptrOff);
                ring->dmaRead2(writeBuffer + bytesWrittenToBar,
                               packetSize,
                               packetPtr,
                               /*isafterRead=*/false);
                auxPtr[3 + packetCountInBar] = packetSize;
                bytesWrittenToBar += packetSize;
                packetCountInBar++;
            }

            readSnap          += packetSize;
            consumedThisRound += packetSize;
        }

        // 7) 同步释放本轮已消费字节，并按 dataPacker 的基底回退方式校正 readSnap
        if (consumedThisRound > 0) {
            ring->popSnap(consumedThisRound);
            readSnap -= consumedThisRound;
        } else {
            ring->popSnap(0);
        }
    }

out:
    if (packetCountInBar > 0) commitBar();
}
