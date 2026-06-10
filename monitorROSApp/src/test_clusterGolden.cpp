/**
 * @file test_clusterGolden.cpp
 * @brief Step 0 验证：CPU golden 在合成数据上给出正确分簇
 *
 * 覆盖：正常流程（单簇/多簇/随机大场景）、边界条件（空输入/单点/阈值恰好相等）、
 * 时间乱序恢复、d 与 s 的判据边界、minPts 抗噪（噪声桥/哑铃/孤立噪声/边界点）。
 * 运行方式：make test_clusterGolden && ./test_clusterGolden
 * 全部通过输出 "ALL PASS"，任一失败立即报错并以非零码退出。
 */
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "clusterGolden.h"
#include "clusterSynthData.h"

namespace {

int g_checks = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        ++g_checks;                                                             \
        if (!(cond)) {                                                          \
            std::fprintf(stderr, "[FAIL] %s:%d %s\n", __FILE__, __LINE__, msg); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

/// 便捷构造：手工 hit 列表（src_idx 自动按位置填）
std::vector<ClusterHit> makeHits(std::initializer_list<ClusterHit> list) {
    std::vector<ClusterHit> v(list);
    for (size_t i = 0; i < v.size(); ++i) v[i].src_idx = static_cast<int>(i);
    return v;
}

/// 空输入与单点
void testTrivial() {
    ClusterParams p; // d=1, s=1, minPts=0
    CHECK(clusterGolden({}, p).empty(), "空输入应返回空标号");

    auto labels = clusterGolden(makeHits({{10, 10, 0, 0}}), p);
    CHECK(labels.size() == 1 && labels[0] == 0, "单点自成一簇");
}

/// 空间判据边界：d=1 对角线连通、距离 2 断开；d=2 桥接距离 2
void testSpatialBoundary() {
    ClusterParams p;
    p.d = 1;
    p.s = 100;
    // 对角线相邻（Chebyshev=1）：连通
    auto labels = clusterGolden(makeHits({{10, 10, 0, 0}, {11, 11, 0, 0}}), p);
    CHECK(labels[0] == labels[1], "d=1 对角线应连通");
    // 间隔一格（Chebyshev=2）：d=1 断开，d=2 连通
    auto hits2 = makeHits({{10, 10, 0, 0}, {12, 10, 0, 0}});
    labels = clusterGolden(hits2, p);
    CHECK(labels[0] != labels[1], "d=1 时距离 2 应断开");
    p.d = 2;
    labels = clusterGolden(hits2, p);
    CHECK(labels[0] == labels[1], "d=2 时距离 2 应连通（桥接死像素场景）");
}

/// 时间判据边界：|Δt| = s 连通，|Δt| = s+1 断开；空间重叠但时间分离 → 两簇
void testTemporalBoundary() {
    ClusterParams p;
    p.d = 1;
    p.s = 5;
    auto hitsEq = makeHits({{10, 10, 100, 0}, {10, 11, 105, 0}});
    auto labels = clusterGolden(hitsEq, p);
    CHECK(labels[0] == labels[1], "|Δt|=s 应连通（判据为 ≤）");

    auto hitsGt = makeHits({{10, 10, 100, 0}, {10, 11, 106, 0}});
    labels = clusterGolden(hitsGt, p);
    CHECK(labels[0] != labels[1], "|Δt|=s+1 应断开");

    // 同一像素位置、时间相隔 > s 的两组命中：空间重叠不应粘连
    auto hitsTwo = makeHits({{20, 20, 0, 0}, {20, 21, 1, 0},      // 簇 A
                             {20, 20, 1000, 0}, {20, 21, 1001, 0}}); // 簇 B
    labels = clusterGolden(hitsTwo, p);
    CHECK(labels[0] == labels[1] && labels[2] == labels[3] && labels[0] != labels[2],
          "空间重叠但时间分离 > s 应为两簇");
}

/// 时间传递性：A-B 相近、B-C 相近、A-C 超窗 → 仍是一条链一个簇
void testTemporalChain() {
    ClusterParams p;
    p.d = 1;
    p.s = 5;
    auto hits = makeHits({{10, 10, 0, 0}, {10, 11, 5, 0}, {10, 12, 10, 0}});
    auto labels = clusterGolden(hits, p);
    CHECK(labels[0] == labels[1] && labels[1] == labels[2],
          "时间链应传递连通（A-C 超窗不影响）");
}

/// 乱序输入：打乱后划分不变
void testOrderInvariance() {
    ClusterParams p;
    p.d = 1;
    p.s = 10;
    ClusterSynthGen gen(p, 512, 512, /*seed=*/42);
    gen.makeRandomScene(/*nClusters=*/20, 3, 12, /*nNoise=*/30, /*tRange=*/100000);

    auto labelsOrdered = clusterGolden(gen.data().hits, p);
    CHECK(samePartition(labelsOrdered, gen.data().truth), "顺序输入应复原真值划分");

    ClusterSynthGen gen2(p, 512, 512, /*seed=*/42);
    gen2.makeRandomScene(20, 3, 12, 30, 100000);
    gen2.shuffle();
    auto labelsShuffled = clusterGolden(gen2.data().hits, p);
    CHECK(samePartition(labelsShuffled, gen2.data().truth), "乱序输入应复原真值划分");
}

/// 随机大场景：多种子回归
void testRandomScenes() {
    for (uint32_t seed : {1u, 7u, 12345u}) {
        ClusterParams p;
        p.d = 1;
        p.s = 8;
        ClusterSynthGen gen(p, 1024, 1024, seed);
        gen.makeRandomScene(/*nClusters=*/60, 2, 20, /*nNoise=*/100, /*tRange=*/8000 * 100);
        gen.shuffle();
        auto labels = clusterGolden(gen.data().hits, p);
        CHECK(labels.size() == gen.data().hits.size(), "标号数量守恒");
        CHECK(samePartition(labels, gen.data().truth), "随机场景应复原真值划分");
    }
}

/// minPts 抗噪：孤立噪声点 → CLUSTER_NOISE；minPts=0 时自成一簇
void testIsolatedNoise() {
    ClusterParams p;
    p.d = 1;
    p.s = 10;
    p.minPts = 2;
    ClusterSynthGen gen(p, 256, 256, /*seed=*/3);
    gen.addCluster(50, 50, 0, /*nHits=*/8, /*boxR=*/2, /*tSpread=*/1); // 紧凑核团
    gen.addIsolatedNoise(10);
    auto labels = clusterGolden(gen.data().hits, p);
    CHECK(samePartition(labels, gen.data().truth), "孤立噪声应判为 CLUSTER_NOISE");
    for (size_t i = 8; i < labels.size(); ++i) {
        CHECK(labels[i] == CLUSTER_NOISE, "每个孤立噪声点都应为噪声");
    }
}

/// minPts 抗噪：稀疏单链桥把两个核团连成哑铃——
/// minPts=0 时粘成一簇（复现问题），minPts=3 时断开且核团完整（验证修复）
void testNoiseBridge() {
    // 两个 3×3 实心核团（每点邻居数 ≥ 3），中间一条单像素横链相接
    std::vector<ClusterHit> hits;
    auto addBlock = [&](int x0, int y0) {
        for (int dy = 0; dy < 3; ++dy)
            for (int dx = 0; dx < 3; ++dx)
                hits.push_back({x0 + dx, y0 + dy, 0, static_cast<int>(hits.size())});
    };
    addBlock(10, 10);              // 核团 A：下标 0..8
    addBlock(20, 10);              // 核团 B：下标 9..17
    for (int x = 13; x < 20; ++x)  // 桥：y=11 一条单链，两端与核团相邻
        hits.push_back({x, 11, 0, static_cast<int>(hits.size())});

    ClusterParams p;
    p.d = 1;
    p.s = 10;

    p.minPts = 0; // 关抗噪：复现哑铃粘连
    auto labels = clusterGolden(hits, p);
    CHECK(labels[0] == labels[9], "minPts=0 时噪声桥应把两核团粘成一簇（复现问题）");

    p.minPts = 3; // 开抗噪：链点邻居数 ≤ 2，非核心，不能串联
    labels = clusterGolden(hits, p);
    CHECK(labels[0] != labels[9], "minPts=3 时两核团应分开");
    for (int i = 0; i < 9; ++i) {
        CHECK(labels[i] == labels[0], "核团 A 应保持完整");
        CHECK(labels[9 + i] == labels[9], "核团 B 应保持完整");
    }
    // 桥两端紧贴核团的点可作为边界点并入，但中段链点应为噪声
    CHECK(labels[18 + 3] == CLUSTER_NOISE, "桥中段应判为噪声");
}

/// minPts 抗噪：长径迹不被误杀（径迹沿途稠密，每点邻居数足够）
void testTrackNotKilled() {
    // 两像素宽的长径迹：每点邻居数 ≥ 3（上下/左右/斜向）
    std::vector<ClusterHit> hits;
    for (int x = 10; x < 60; ++x) {
        hits.push_back({x, 10, 0, static_cast<int>(hits.size())});
        hits.push_back({x, 11, 0, static_cast<int>(hits.size())});
    }
    ClusterParams p;
    p.d = 1;
    p.s = 10;
    p.minPts = 3;
    auto labels = clusterGolden(hits, p);
    for (size_t i = 0; i < hits.size(); ++i) {
        CHECK(labels[i] == labels[0], "稠密长径迹应保持为一个完整簇（不被长宽比类规则误杀）");
    }
}

/// 边界点归属：非核心点挨着核心 → 并入；且不应把它当作传播媒介
void testBorderPoint() {
    // 紧凑 3×3 核团 + 一个只挨着核团边缘的单点（自身邻居数 1）
    std::vector<ClusterHit> hits;
    for (int dy = 0; dy < 3; ++dy)
        for (int dx = 0; dx < 3; ++dx)
            hits.push_back({30 + dx, 30 + dy, 0, static_cast<int>(hits.size())});
    hits.push_back({33, 33, 0, static_cast<int>(hits.size())}); // 边界点，仅邻 (32,32)

    ClusterParams p;
    p.d = 1;
    p.s = 10;
    p.minPts = 3;
    auto labels = clusterGolden(hits, p);
    CHECK(labels[9] == labels[0], "边界点应并入相邻核团");
}

} // namespace

int main() {
    testTrivial();
    testSpatialBoundary();
    testTemporalBoundary();
    testTemporalChain();
    testOrderInvariance();
    testRandomScenes();
    testIsolatedNoise();
    testNoiseBridge();
    testTrackNotKilled();
    testBorderPoint();
    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
