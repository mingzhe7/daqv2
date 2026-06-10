/**
 * @file tpx4Parse.cuh
 * @brief TPX4 原始数据解析的共享定义（eventBuilder 与 pixelCluster 共用）
 *
 * 单一事实来源：raw 包头布局、批次元数据、64 位事例字解析。
 * 解析函数为 __host__ __device__ inline，CPU 参考实现与 GPU kernel 行为
 * 严格一致，供各模块对拍验证。
 */
#ifndef TPX4_PARSE_CUH
#define TPX4_PARSE_CUH

#include <cstdint>
#include <cuda_runtime.h>

#include "ParsedData.h"

/// bar 中的包头布局（40字节，包含 UDP/DAQ 帧头 magic word）
struct __attribute__((packed)) RawPacketHeader {
    uint64_t magic_word;        // 数据段标记: a0...b0 或 c0...d0
    uint64_t t0;                // 时间戳T0
    uint64_t t0_sync;           // 同步时间戳
    uint64_t pid_sid_feb_word;  // PID/SID/FEB_ID复合字段
    uint64_t size_field;        // 数据大小字段（不参与解析，仅占位）
};

/// 批次元数据（CPU 预处理产出，GPU 二分查找用）
struct BatchInfo {
    unsigned int cumulativeDataBlocks;  // 累积数据块数
    unsigned int batchStartOffset;      // 批次起始偏移
};

/**
 * @brief TPX4 64位数据解析函数
 *
 * 解析TPX4像素数据的各个位字段，并计算二维坐标
 */
__host__ __device__ inline ParsedData parse64bit(uint64_t data) {
    ParsedData pd;

    // 位字段提取
    pd.Top          = (data >> 63) & 0x1;
    pd.EoC          = (data >> 55) & 0xFF;
    pd.SPGroup      = (data >> 51) & 0xF;
    pd.SPixel       = (data >> 49) & 0x3;
    pd.Pixel        = (data >> 46) & 0x1F;
    pd.ToA          = (data >> 30) & 0xFFFF;
    pd.ufToA_start  = (data >> 26) & 0xF;
    pd.ufToA_stop   = (data >> 22) & 0xF;
    pd.fToA_rise    = (data >> 17) & 0x1F;
    pd.fToA_fall    = (data >> 12) & 0x1F;
    pd.ToT          = (data >> 1)  & 0x7FF;
    pd.Pileup       = data & 0x1;

    // 坐标转换（考虑Top位影响）
    int Eoc = pd.EoC;
    int Sp = pd.SPGroup;
    int Pix = pd.Pixel;

    if (pd.Top) {
        Eoc = 223 - pd.EoC;
        Sp  = 15  - pd.SPGroup;
        Pix = 31  - pd.Pixel;
    }

    pd.Col = 2 * Eoc + (int)((Pix % 8) / 4);
    pd.Row = Pix % 4 + (int)(Pix / 8) * 4 + Sp * 16 + pd.Top * 256;

    return pd;
}

/// 包头复合字段解码（与 parseTpx4EventDataKernel 中的位操作一致）
struct PacketHeaderFields {
    uint64_t pid;
    uint16_t sid;
    uint8_t  feb_id;
    uint8_t  tpx4_id;
};

__host__ __device__ inline PacketHeaderFields decodePidSidFeb(uint64_t pid_sid_word) {
    PacketHeaderFields f;
    f.pid     = pid_sid_word >> 16;
    f.sid     = (pid_sid_word & 0xFFFF) >> 7;
    f.feb_id  = (pid_sid_word & 0x7F) >> 2;
    f.tpx4_id = pid_sid_word & 0x3;
    return f;
}

/**
 * @brief 二分查找数据块所属批次
 *
 * 时间复杂度：O(log N)
 * 查找最后一个满足 cumulativeDataBlocks <= globalDataBlockIndex 的批次
 */
__host__ __device__ inline int find_batch_idx_binary_search(
    const BatchInfo* batchInfo,
    int batchCount,
    unsigned int globalDataBlockIndex)
{
    int low = 0;
    int high = batchCount - 1;
    int result = 0;

    while (low <= high) {
        int mid = low + (high - low) / 2;
        if (batchInfo[mid].cumulativeDataBlocks <= globalDataBlockIndex) {
            result = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return result;
}

#endif // TPX4_PARSE_CUH
