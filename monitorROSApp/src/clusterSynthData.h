/**
 * @file clusterSynthData.h
 * @brief 聚类测试用合成数据生成器（可控簇数 / 簇大小 / 噪声率 / 乱序度）
 *
 * 用途：为 CPU golden 与后续各 GPU 步骤提供带真值标号的命中集。
 * 生成器保证构造出的真值在给定 (d, s, minPts) 下成立：
 *  - 簇内：以 ≤d 空间步长、≤s 时间步长的随机游走链生成，必然连通；
 *  - 簇间：空间上以"安全间距"(> 游走包络 + d) 摆放，或时间上间隔 > s，必然分离；
 *  - 噪声：与所有既有命中保持空间 > d 距离（拒绝采样），必然孤立。
 * 噪声桥 / 哑铃等定向拓扑场景真值依赖边界点归属细节，由测试用例手工构造并
 * 直接对 golden 输出断言结构性质，不放进生成器。
 * 所有随机性由显式种子驱动，结果可复现。
 */
#ifndef CLUSTER_SYNTH_DATA_H
#define CLUSTER_SYNTH_DATA_H

#include <cstdint>
#include <random>
#include <vector>

#include "clusterGolden.h"

/// 一份合成数据：命中 + 真值标号（标号语义与 clusterGolden 输出一致，已规范化）
struct SynthData {
    std::vector<ClusterHit> hits;
    std::vector<int>        truth;

    /// 规范化真值标号（每簇标号 = 簇内最小 hit 下标），打乱顺序后调用
    void canonicalizeTruth();
};

/**
 * @brief 合成数据生成器
 *
 * 用法：手工逐簇构造（addCluster / addIsolatedNoise / addBridge），
 * 或 makeRandomScene 一键生成随机大场景；最后可 shuffle 打乱（模拟乱序输入）。
 */
class ClusterSynthGen {
public:
    /**
     * @param params 目标聚类参数（生成器据此保证真值成立）
     * @param width  探测器全局宽（gx ∈ [0, width)）
     * @param height 探测器全局高（gy ∈ [0, height)）
     * @param seed   随机种子
     */
    ClusterSynthGen(const ClusterParams& params, int width, int height, uint32_t seed);

    /**
     * @brief 在 (seedX, seedY, t0) 附近随机游走生成一个簇
     * @param nHits   簇内命中数（≥1）
     * @param boxR    游走限制盒半径（命中坐标被钳制在 seed±boxR 内）
     * @param tSpread 簇内相邻命中的时间步长上限（≤ s，保证时间链连通）
     * @return 该簇的真值标号（= 簇首 hit 的下标）
     *
     * 注意：minPts > 0 时调用方需保证 nHits 与 boxR 使簇内各点邻居数 ≥ minPts
     * （紧凑小簇天然满足；本函数不强制检查）。
     */
    int addCluster(int seedX, int seedY, int64_t t0, int nHits, int boxR, int64_t tSpread);

    /**
     * @brief 添加 n 个孤立噪声点（与所有既有命中空间 > d 且无核心邻居）
     *
     * minPts > 0 时真值为 CLUSTER_NOISE；minPts = 0 时各自成簇（真值 = 自身下标）。
     */
    void addIsolatedNoise(int n);

    /**
     * @brief 一键生成随机场景：nClusters 个安全间距的簇 + nNoise 个孤立噪声
     * @param hitsPerClusterMin/Max 每簇命中数范围
     */
    void makeRandomScene(int nClusters, int hitsPerClusterMin, int hitsPerClusterMax,
                         int nNoise, int64_t tRange);

    /// 打乱命中顺序（模拟 T0 包内乱序），真值同步重排并重新规范化
    void shuffle();

    /// 取出生成结果
    const SynthData& data() const { return data_; }

private:
    bool isIsolated(int gx, int gy, int64_t t) const;

    ClusterParams params_;
    int           width_;
    int           height_;
    std::mt19937  rng_;
    SynthData     data_;
};

#endif // CLUSTER_SYNTH_DATA_H
