/**
 * @file clusterGolden.cpp
 * @brief CPU 串行参考聚类的实现（可读版并查集）
 *
 * 算法：按时间排序后用滑动窗口枚举满足 |Δt| ≤ s 的 hit 对，
 * 空间上 Chebyshev 距离 ≤ d 即为一条边；
 *  - 第一遍统计每 hit 的邻居数，得出核心点标记；
 *  - 第二遍仅对核心-核心边做并查集 union；
 *  - 第三遍把非核心边界点挂到确定性选取的核心邻居上。
 * 复杂度 O(N · W)，W 为时间窗口内的平均命中数；测试规模下足够。
 */
#include "clusterGolden.h"

#include <algorithm>
#include <map>
#include <numeric>

namespace {

/// 可读版并查集：路径压缩，不做按秩合并（规模小，无需）
class DisjointSet {
public:
    explicit DisjointSet(int n) : parent_(n) {
        std::iota(parent_.begin(), parent_.end(), 0);
    }
    int find(int x) {
        while (parent_[x] != x) {
            parent_[x] = parent_[parent_[x]]; // 路径减半
            x = parent_[x];
        }
        return x;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) parent_[std::max(a, b)] = std::min(a, b); // 小下标作根，保证标号确定性
    }
private:
    std::vector<int> parent_;
};

/// 空间 + 时间判据（时间在调用处由滑动窗口保证，这里只判空间）
inline bool spatiallyClose(const ClusterHit& a, const ClusterHit& b, int d) {
    return std::abs(a.gx - b.gx) <= d && std::abs(a.gy - b.gy) <= d;
}

} // namespace

std::vector<int> clusterGolden(const std::vector<ClusterHit>& hits,
                               const ClusterParams& params) {
    const int n = static_cast<int>(hits.size());
    std::vector<int> labels(n, CLUSTER_NOISE);
    if (n == 0) return labels;

    // 按时间排序的下标序（order[k] 是原数组下标），输入乱序在此被修复
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if (hits[a].t != hits[b].t) return hits[a].t < hits[b].t;
        return a < b; // 同时间按下标，保证确定性
    });

    // 第一遍：滑动窗口统计每 hit 的邻居数（不含自身），判核心点
    std::vector<int> neighborCount(n, 0);
    for (int ki = 0; ki < n; ++ki) {
        const int i = order[ki];
        for (int kj = ki + 1; kj < n; ++kj) {
            const int j = order[kj];
            if (hits[j].t - hits[i].t > params.s) break; // 窗口外，后续更远
            if (spatiallyClose(hits[i], hits[j], params.d)) {
                ++neighborCount[i];
                ++neighborCount[j];
            }
        }
    }
    std::vector<bool> isCore(n);
    for (int i = 0; i < n; ++i) {
        isCore[i] = neighborCount[i] >= params.minPts; // minPts=0 时全部为核心
    }

    // 第二遍：仅核心-核心边参与 union（非核心点不串联两个核团）
    DisjointSet dsu(n);
    for (int ki = 0; ki < n; ++ki) {
        const int i = order[ki];
        if (!isCore[i]) continue;
        for (int kj = ki + 1; kj < n; ++kj) {
            const int j = order[kj];
            if (hits[j].t - hits[i].t > params.s) break;
            if (isCore[j] && spatiallyClose(hits[i], hits[j], params.d)) {
                dsu.unite(i, j);
            }
        }
    }

    // 第三遍：边界点挂到下标最小的核心邻居（确定性选取）；无核心邻居 → 噪声
    std::vector<int> attachTo(n, -1);
    for (int ki = 0; ki < n; ++ki) {
        const int i = order[ki];
        for (int kj = ki + 1; kj < n; ++kj) {
            const int j = order[kj];
            if (hits[j].t - hits[i].t > params.s) break;
            if (!spatiallyClose(hits[i], hits[j], params.d)) continue;
            if (!isCore[i] && isCore[j] && (attachTo[i] < 0 || j < attachTo[i])) attachTo[i] = j;
            if (!isCore[j] && isCore[i] && (attachTo[j] < 0 || i < attachTo[j])) attachTo[j] = i;
        }
    }

    // 产出标号：核心点用自己的根；边界点用所挂核心的根；其余保持噪声
    for (int i = 0; i < n; ++i) {
        if (isCore[i]) {
            labels[i] = dsu.find(i);
        } else if (attachTo[i] >= 0) {
            labels[i] = dsu.find(attachTo[i]);
        }
    }

    // 规范化：每簇标号统一为簇内最小 hit 下标（root 本身即最小核心下标，
    // 但边界点下标可能更小，统一重映射一次）
    std::map<int, int> rootToMin;
    for (int i = 0; i < n; ++i) {
        if (labels[i] == CLUSTER_NOISE) continue;
        auto it = rootToMin.find(labels[i]);
        if (it == rootToMin.end() || i < it->second) rootToMin[labels[i]] = i;
    }
    for (int i = 0; i < n; ++i) {
        if (labels[i] != CLUSTER_NOISE) labels[i] = rootToMin[labels[i]];
    }
    return labels;
}

bool samePartition(const std::vector<int>& a, const std::vector<int>& b) {
    if (a.size() != b.size()) return false;
    // 噪声须逐点对应；非噪声标号须构成双射
    std::map<int, int> a2b, b2a;
    for (size_t i = 0; i < a.size(); ++i) {
        const bool na = (a[i] == CLUSTER_NOISE), nb = (b[i] == CLUSTER_NOISE);
        if (na != nb) return false;
        if (na) continue;
        auto ia = a2b.find(a[i]);
        if (ia == a2b.end()) a2b[a[i]] = b[i];
        else if (ia->second != b[i]) return false;
        auto ib = b2a.find(b[i]);
        if (ib == b2a.end()) b2a[b[i]] = a[i];
        else if (ib->second != a[i]) return false;
    }
    return true;
}
