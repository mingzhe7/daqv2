#ifndef UDPDATAPACKER_H
#define UDPDATAPACKER_H

#include "dataPackerBase.h"
#include "cudaRing1D.h"
#include "ThreadSafeQueue.h"
#include <atomic>
#include <thread>
#include <vector>
#include <memory>
#include <cstdint>

/**
 * udpDataPacker：UDP 模式下的数据打包器。
 *
 * 架构与 dataPacker 完全对齐（两线程异步释放），只删 grouping 那一层：
 *   - 1 个 ringProcessingThread：解析 40B 头/验 16B 尾 → push 到 packet_queue
 *   - 1 个 aggregateThread：从 packet_queue 取包 → 写 cudaRing1D bar →
 *                          commit 时通过 return_queue 反馈 pushSize 给解析线程
 *   - 解析线程外层从 return_queue pop 出累积消费字节数 → popSnap → readSnap 回退
 *
 * 删掉的部分（相对 dataPacker）：
 *   - groupingThreadFunc（按 PID 跨 ring 聚合 T0Group——单 ring 无需聚合）
 *   - channel_queue / completed_group_queue / T0Group / LocalChannelGroupState
 *   - has_end_marker_packet / group_cv（grouping 的同步原语）
 *
 * 保留的部分：dataRing API 的"解析读+aggregate 异步释放"使用模式，
 * dmaRead2(ptr, size, packet.ptr, false) 在 popSnap 之后的安全期内拷贝。
 */
class udpDataPacker : public dataPackerBase {
public:
    udpDataPacker(std::vector<dataRing*>* pRings, cudaRing1D* pR1);
    ~udpDataPacker();

    int init() override;
    int release() override;
    int configure() override;
    int exit() override;
    int start() override;
    int stop() override;

protected:
    // 包元数据，字段语义与 dataPacker::PacketInfo 一致
    struct PacketInfo {
        uint64_t head;
        char*    ptr;        // ring 原地指针，aggregate 拷贝完后才能 popSnap
        uint64_t pid;
        uint16_t sid;
        uint32_t size;       // 整包字节数（含 40B 头 + payload + 16B 尾）
        size_t   ringIndex;  // UDP 模式恒为 0，保留字段对齐 dataPacker 语义
        size_t   pushSize;   // 自上次"成功推完一个 packet"以来 ring 上消费的字节数
    };
    struct returnData {
        uint64_t size;       // aggregate 写完一个 bar 后累计的 pushSize 之和
    };

    void parseTpx4Header(const uint8_t* header, uint64_t& pid, uint16_t& sid);

    // 解析线程：单 ring，照搬 dataPacker::runRingProcessing 但去掉 grouping 路径
    void runRingProcessing();

    // aggregate 线程：消费 packet_queue 写 bar，commit 后反馈 return_queue
    void aggregateDataThreadFunc();
    void aggregateAndPackNextBar();

private:
    std::thread       ringProcessingThread;
    std::thread       aggregateThread;
    std::atomic<bool> runCtrl{false};
    bool              isConfigured = false;

    ThreadSafeQueue<PacketInfo>                  packet_queue;
    std::unique_ptr<ThreadSafeQueue<returnData>> return_queue;

    // UDP 帧格式: head(8)+T0(8)+T0_sync(8)+PID/SID/FEB/TPX4(8)+size(8)
    //           + TPX4 data + checksum(8)+end(8)
    static constexpr uint64_t TPX4_DATA_HEADER      = 0xa0a0a0a0b0b0b0b0ULL;
    static constexpr uint64_t TPX4_LASTROUND_HEADER = 0xc0c0c0c0d0d0d0d0ULL;
    static constexpr uint64_t PACKET_END_MAGIC      = 0xe0e0e0e0ccddeeffULL;
    static constexpr int      HEADER_PARSE_SIZE     = 40;
    static constexpr int      LOGICAL_HEADER_SIZE   = 40;
    static constexpr int      END_SIZE              = 16;
};

#endif // UDPDATAPACKER_H
