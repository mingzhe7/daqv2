/**
 * @file clusterGolden.h
 * @brief GPU 像素聚类的 CPU 串行参考实现（golden），用于对拍验证
 *
 * 语义定义（与《GPU聚类_整体方案与实现计划.md》§1 一致）：
 *  - 空间判据：两 hit 的全局坐标 Chebyshev 距离 ≤ d（d=1 即 8 邻接，预留 d≤2）
 *  - 时间判据：|Δt| ≤ s（t 为全局时间 tick；真实数据由包头重建，合成数据直接给出）
 *  - 簇 = 满足上述两判据的边构成的连通分量
 *  - 抗噪（minPts > 0 时启用，DBSCAN 核心点语义）：
 *      * 邻域内（不含自身）命中数 ≥ minPts 的 hit 为核心点
 *      * 仅核心点之间的边参与连通分量合并（非核心点不串联两个核团）
 *      * 非核心点若有核心邻居，并入其中一个核心的簇（边界点）；否则判为噪声
 *  - minPts = 0 退化为纯连通分量
 *
 * 本实现追求可读性与正确性，不追求性能；GPU 各步实现以此为正确性标尺。
 */
#ifndef CLUSTER_GOLDEN_H
#define CLUSTER_GOLDEN_H

#include <cstdint>
#include <vector>

/// 聚类输入的最小 hit 表示（由 ParsedData 解析/合成数据生成器产生）
struct ClusterHit {
    int     gx;      ///< 全局列坐标（Col + 芯片偏移）
    int     gy;      ///< 全局行坐标（Row + 芯片偏移）
    int64_t t;       ///< 全局时间（tick），不回绕
    int     src_idx; ///< 指回原始数据数组的下标
};

/// 聚类参数（全部可配置，含义见计划文档 §6）
struct ClusterParams {
    int     d      = 1; ///< 空间连通半径（Chebyshev 距离，像素）
    int64_t s      = 1; ///< 时间符合窗口（tick）
    int     minPts = 0; ///< 抗噪核心点阈值，0 = 关闭
};

/// 噪声点的簇标号
constexpr int CLUSTER_NOISE = -1;

/**
 * @brief CPU 串行参考聚类
 * @param hits   输入命中（顺序任意，允许时间乱序）
 * @param params 聚类参数
 * @return 与 hits 等长的簇标号数组；同簇 hit 标号相同，噪声为 CLUSTER_NOISE。
 *         标号已规范化：每簇标号 = 簇内最小的 hits 下标。
 */
std::vector<int> clusterGolden(const std::vector<ClusterHit>& hits,
                               const ClusterParams& params);

/**
 * @brief 比较两个分簇结果是否为同一划分（忽略标号具体数值，噪声须严格对应）
 * @return true 表示划分一致
 */
bool samePartition(const std::vector<int>& a, const std::vector<int>& b);

#endif // CLUSTER_GOLDEN_H
