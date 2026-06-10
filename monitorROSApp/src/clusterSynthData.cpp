/**
 * @file clusterSynthData.cpp
 * @brief 合成测试数据生成器的实现
 */
#include "clusterSynthData.h"

#include <algorithm>
#include <cassert>
#include <map>

void SynthData::canonicalizeTruth() {
    std::map<int, int> labelToMin;
    for (size_t i = 0; i < truth.size(); ++i) {
        if (truth[i] == CLUSTER_NOISE) continue;
        auto it = labelToMin.find(truth[i]);
        if (it == labelToMin.end() || static_cast<int>(i) < it->second) {
            labelToMin[truth[i]] = static_cast<int>(i);
        }
    }
    for (auto& l : truth) {
        if (l != CLUSTER_NOISE) l = labelToMin[l];
    }
}

ClusterSynthGen::ClusterSynthGen(const ClusterParams& params, int width, int height,
                                 uint32_t seed)
    : params_(params), width_(width), height_(height), rng_(seed) {
    assert(width > 0 && height > 0);
}

int ClusterSynthGen::addCluster(int seedX, int seedY, int64_t t0, int nHits, int boxR,
                                int64_t tSpread) {
    assert(nHits >= 1);
    assert(tSpread <= params_.s); // 时间链步长必须 ≤ s，否则簇会断
    const int label = static_cast<int>(data_.hits.size());

    std::uniform_int_distribution<int>     stepXY(-params_.d, params_.d);
    std::uniform_int_distribution<int64_t> stepT(0, tSpread);

    int     x = seedX;
    int     y = seedY;
    int64_t t = t0;
    for (int k = 0; k < nHits; ++k) {
        const int idx = static_cast<int>(data_.hits.size());
        data_.hits.push_back({x, y, t, idx});
        data_.truth.push_back(label);

        // 随机游走一步：空间 ≤d、时间 ≤tSpread，钳制在限制盒与探测器范围内
        x = std::clamp(x + stepXY(rng_), std::max(seedX - boxR, 0),
                       std::min(seedX + boxR, width_ - 1));
        y = std::clamp(y + stepXY(rng_), std::max(seedY - boxR, 0),
                       std::min(seedY + boxR, height_ - 1));
        t += stepT(rng_);
    }
    return label;
}

bool ClusterSynthGen::isIsolated(int gx, int gy, int64_t /*t*/) const {
    // 用纯空间间距保证孤立（与时间无关，判据更强、推理更简单）
    for (const auto& h : data_.hits) {
        if (std::abs(h.gx - gx) <= params_.d && std::abs(h.gy - gy) <= params_.d) {
            return false;
        }
    }
    return true;
}

void ClusterSynthGen::addIsolatedNoise(int n) {
    std::uniform_int_distribution<int> distX(0, width_ - 1);
    std::uniform_int_distribution<int> distY(0, height_ - 1);
    int64_t maxT = 0;
    for (const auto& h : data_.hits) maxT = std::max(maxT, h.t);
    std::uniform_int_distribution<int64_t> distT(0, std::max<int64_t>(maxT, 1));

    int placed = 0;
    int attempts = 0;
    const int maxAttempts = n * 1000; // 防止占据率过高时死循环
    while (placed < n && attempts < maxAttempts) {
        ++attempts;
        const int     gx = distX(rng_);
        const int     gy = distY(rng_);
        const int64_t t  = distT(rng_);
        if (!isIsolated(gx, gy, t)) continue;
        const int idx = static_cast<int>(data_.hits.size());
        data_.hits.push_back({gx, gy, t, idx});
        // minPts>0：孤立点无任何邻居 → 非核心且无核心邻居 → 噪声
        // minPts=0：所有点都是核心 → 孤立点自成一簇
        data_.truth.push_back(params_.minPts > 0 ? CLUSTER_NOISE : idx);
        ++placed;
    }
    assert(placed == n && "孤立噪声放置失败：占据率过高或探测器太小");
}

void ClusterSynthGen::makeRandomScene(int nClusters, int hitsPerClusterMin,
                                      int hitsPerClusterMax, int nNoise,
                                      int64_t tRange) {
    assert(hitsPerClusterMin >= 1 && hitsPerClusterMax >= hitsPerClusterMin);

    // 安全间距网格摆放：限制盒半径 boxR，格距 > 两个包络 + d，保证簇间不可能连通
    const int boxR    = 4 * params_.d;
    const int spacing = 2 * boxR + params_.d + 2;
    const int cellsX  = width_ / spacing;
    const int cellsY  = height_ / spacing;
    assert(cellsX * cellsY >= nClusters && "探测器装不下这么多安全间距的簇");

    std::vector<int> cells(cellsX * cellsY);
    for (size_t i = 0; i < cells.size(); ++i) cells[i] = static_cast<int>(i);
    std::shuffle(cells.begin(), cells.end(), rng_);

    std::uniform_int_distribution<int>     distHits(hitsPerClusterMin, hitsPerClusterMax);
    std::uniform_int_distribution<int64_t> distT(0, std::max<int64_t>(tRange, 1));
    for (int c = 0; c < nClusters; ++c) {
        const int cx = (cells[c] % cellsX) * spacing + spacing / 2;
        const int cy = (cells[c] / cellsX) * spacing + spacing / 2;
        addCluster(cx, cy, distT(rng_), distHits(rng_), boxR, params_.s);
    }
    addIsolatedNoise(nNoise);
}

void ClusterSynthGen::shuffle() {
    const int n = static_cast<int>(data_.hits.size());
    std::vector<int> perm(n);
    for (int i = 0; i < n; ++i) perm[i] = i;
    std::shuffle(perm.begin(), perm.end(), rng_);

    SynthData shuffled;
    shuffled.hits.resize(n);
    shuffled.truth.resize(n);
    std::vector<int> newPos(n); // 旧下标 → 新下标
    for (int i = 0; i < n; ++i) newPos[perm[i]] = i;
    for (int i = 0; i < n; ++i) {
        shuffled.hits[i]  = data_.hits[perm[i]];
        shuffled.truth[i] = data_.truth[perm[i]];
    }
    // 真值标号引用的是旧下标，重映射后再规范化
    for (auto& l : shuffled.truth) {
        if (l != CLUSTER_NOISE) l = newPos[l];
    }
    // src_idx 保持指向"原始数据数组"的语义：打乱后即新位置自身
    for (int i = 0; i < n; ++i) shuffled.hits[i].src_idx = i;
    data_ = std::move(shuffled);
    data_.canonicalizeTruth();
}
