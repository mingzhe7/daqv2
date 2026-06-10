/**
 * @file pixelClusterCommon.cuh
 * @brief 聚类模块 host/device 共用的内联判定函数
 *
 * kernel 与 CPU 参考实现（对拍测试）共用这一份代码，杜绝两处逻辑漂移。
 */
#ifndef PIXEL_CLUSTER_COMMON_CUH
#define PIXEL_CLUSTER_COMMON_CUH

#include "tpx4Parse.cuh"

/**
 * @brief 时间桶号（slice）计算
 *
 * 占位实现：slice = SID。精确公式需在 Step 2 用真实包核定
 * （slice 应由包头 SID/PID 重建的全局时间得到，范围 ~8000、小且连续）。
 * 仅此一处定义，核定后只改这里。
 */
__host__ __device__ inline int32_t computeSlice(const PacketHeaderFields& hf,
                                                uint16_t /*toa*/) {
    return static_cast<int32_t>(hf.sid);
}

/**
 * @brief L1 有效性判据（与 heatmap filterDataKernel / eventBuilder 调试判据对齐）
 *
 * 全零判定用 raw 字而非 ParsedData 结构体：结构体填入包头字段后永不全零，
 * "全零"语义本就指空填充事例字。
 */
__host__ __device__ inline bool isValidHit(uint64_t raw_word, const ParsedData& pd,
                                           int drop_pileup) {
    if (raw_word == 0) return false;                       // 全零填充字
    if (pd.EoC > 223) return false;                        // EoC 越界
    if (pd.Col < 0 || pd.Col > 447) return false;          // 芯片内列界
    if (pd.Row < 0 || pd.Row > 511) return false;          // 芯片内行界
    if (drop_pileup && pd.Pileup) return false;            // 堆积命中
    return true;
}

#endif // PIXEL_CLUSTER_COMMON_CUH
