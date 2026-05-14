#ifndef UDPDATAPACKER_H
#define UDPDATAPACKER_H

#include "dataPackerBase.h"
#include "cudaRing1D.h"
#include <atomic>
#include <thread>

/**
 * udpDataPacker：UDP 模式下的单线程数据打包器。
 * 与 dataPacker 共用 dataRing API（setSnap/snapRead/getSnapPtr/dmaRead2/popSnap）
 * 和 cudaRing1D 写入约定（aux[0..2] + aux[3..] + bar 拷贝）。
 * 简化点：
 *   - 不做"四合一"按 PID 跨 ring 聚合（只有 1 个 ring）
 *   - 单线程顺序：寻头 → 验尾 → 立即写 bar → 同步 popSnap
 *   - 不需要 packet_queue / return_queues
 */
class udpDataPacker : public dataPackerBase {
public:
    udpDataPacker(std::vector<dataRing*>* pRings, cudaRing1D* pR1);
    ~udpDataPacker() override;

    int init() override;
    int release() override;
    int configure() override;
    int exit() override;
    int start() override;
    int stop() override;

private:
    void runSinglePipeline();

    std::thread       pipelineThread;
    std::atomic<bool> runCtrl{false};
    bool              isConfigured = false;

    // 与 dataPacker 严格一致的常量（不能改）
    static constexpr uint64_t TPX4_DATA_HEADER      = 0xa0a0a0a0b0b0b0b0ULL;
    static constexpr uint64_t TPX4_LASTROUND_HEADER = 0xc0c0c0c0d0d0d0d0ULL;
    static constexpr uint64_t PACKET_END_MAGIC      = 0xe0e0e0e0f0f0f0f0ULL;
    static constexpr int      HEADER_PARSE_SIZE     = 40;
    static constexpr int      LOGICAL_HEADER_SIZE   = 32;
    static constexpr int      END_SIZE              = 24;
};

#endif // UDPDATAPACKER_H
