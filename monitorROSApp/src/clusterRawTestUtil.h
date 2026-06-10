/**
 * @file clusterRawTestUtil.h
 * @brief 测试专用：合成 TPX4 raw 包（parse64bit 的逆函数 + bar/BatchInfo 构建）
 *
 * 仅供对拍测试使用，不进生产路径。编码布局严格对应 tpx4Parse.cuh 的
 * parse64bit / decodePidSidFeb / RawPacketHeader，由 roundtrip 自检守护。
 */
#ifndef CLUSTER_RAW_TEST_UTIL_H
#define CLUSTER_RAW_TEST_UTIL_H

#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

#include "tpx4Parse.cuh"

/**
 * @brief 由期望的芯片内坐标/时间/能量编码 64 位事例字（parse64bit 的逆）
 * @param col [0,447]，row [0,511]
 *
 * 注意：col=0,row=0,toa=0,tot=0,pileup=0 会编出全零字（被 L1 判为填充无效），
 * 测试数据应保证 tot 非零规避。
 */
inline uint64_t encode64bit(int col, int row, uint16_t toa, uint16_t tot, bool pileup) {
    assert(col >= 0 && col <= 447 && row >= 0 && row <= 511);
    const int top = row >= 256 ? 1 : 0;
    const int r = row - top * 256;   // [0,256)
    int sp  = r / 16;                // SPGroup [0,16)
    int pix = (r % 4) + 4 * (col & 1) + 8 * ((r % 16) / 4); // Pixel [0,32)
    int eoc = col >> 1;              // EoC [0,224)
    if (top) { // parse64bit 在 Top=1 时做 223-/15-/31- 反演，编码侧预先正变换
        eoc = 223 - eoc;
        sp  = 15 - sp;
        pix = 31 - pix;
    }
    uint64_t w = 0;
    w |= (uint64_t)top << 63;
    w |= (uint64_t)(eoc & 0xFF) << 55;
    w |= (uint64_t)(sp & 0xF) << 51;
    w |= (uint64_t)(pix & 0x1F) << 46; // SPixel(50..49) 即 Pixel 高 2 位，隐含一致
    w |= (uint64_t)(toa & 0xFFFF) << 30;
    w |= (uint64_t)(tot & 0x7FF) << 1;
    w |= pileup ? 1ULL : 0ULL;
    return w;
}

/// 一个合成 raw 包：包头字段 + 64 位事例字序列
struct RawTestPacket {
    uint64_t t0      = 0;
    uint64_t t0_sync = 0;
    uint64_t pid     = 0;  // 48 bit 有效
    uint16_t sid     = 0;  // 9 bit 有效
    uint8_t  feb_id  = 0;  // 5 bit 有效
    uint8_t  tpx4_id = 0;  // 2 bit 有效
    std::vector<uint64_t> words;
};

/**
 * @brief 把包序列编码成 bar 字节流 + BatchInfo（一包一批，与生产预处理语义一致）
 * @return 事例字总数 totalDataBlocks
 */
inline unsigned int buildRawBar(const std::vector<RawTestPacket>& packets,
                                std::vector<char>& bar,
                                std::vector<BatchInfo>& batches) {
    bar.clear();
    batches.clear();
    unsigned int cumulative = 0;
    for (const auto& p : packets) {
        assert(p.sid <= 0x1FF && p.feb_id <= 0x1F && p.tpx4_id <= 0x3);
        BatchInfo bi;
        bi.cumulativeDataBlocks = cumulative;
        bi.batchStartOffset = static_cast<unsigned int>(bar.size());
        batches.push_back(bi);

        RawPacketHeader h;
        h.magic_word = 0xa0a0a0a0b0b0b0b0ULL;
        h.t0 = p.t0;
        h.t0_sync = p.t0_sync;
        h.pid_sid_feb_word = (p.pid << 16) | ((uint64_t)p.sid << 7) |
                             ((uint64_t)p.feb_id << 2) | p.tpx4_id;
        h.size_field = p.words.size() * 8;

        const size_t headPos = bar.size();
        bar.resize(bar.size() + sizeof(RawPacketHeader) + p.words.size() * 8);
        std::memcpy(bar.data() + headPos, &h, sizeof(RawPacketHeader));
        std::memcpy(bar.data() + headPos + sizeof(RawPacketHeader), p.words.data(),
                    p.words.size() * 8);
        cumulative += static_cast<unsigned int>(p.words.size());
    }
    return cumulative;
}

#endif // CLUSTER_RAW_TEST_UTIL_H
