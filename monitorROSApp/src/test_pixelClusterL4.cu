/**
 * @file test_pixelClusterL4.cu
 * @brief Step 4 验证：L4 跨桶边界合并（halo 接缝 union）
 *
 * 覆盖（与计划文档 Step 4 验收一致）：
 *  - 簇故意跨 slice 边界：开 halo 后 GPU == CPU golden
 *  - 关掉 halo 能复现切断错误（反向验证 halo 生效）
 *  - 接缝时间窗边界：跨界 Δt = s 连通、s+1 断开
 *  - 随机场景：跨界簇与桶内簇混合，多种子 + 乱序
 *  - 空桶接缝、首/末 slice 边界
 * 运行方式：make test_pixelClusterL4 && ./test_pixelClusterL4（需 GPU）
 */
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "clusterSynthData.h"
#include "clusterTestHarness.h"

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

constexpr int W_SLICE = 1000; // 合成数据的 slice 宽度（tick）

PixelClusterConfig makeConfig() {
    PixelClusterConfig config; // d=1, s=16
    config.slice_width_ticks = W_SLICE;
    return config;
}

/// 场景 A：骑跨边界的两命中——开 halo 合并（== golden），关 halo 切断
void testCrossSliceMerge() {
    const PixelClusterConfig config = makeConfig();
    const int numSlices = 4;
    std::vector<ClusterHit> hits = {
        {200, 200, 2 * W_SLICE - 1, 0},
        {200, 201, 2 * W_SLICE + 1, 1},
    };
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    auto golden = clusterGolden(hits, gp);
    CHECK(golden[0] == golden[1], "golden 应判为同簇（前提自检）");

    auto gpuOn = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
    CHECK(gpuOn[0] == gpuOn[1], "开 halo 后跨界簇应合并");
    CHECK(samePartition(gpuOn, golden), "开 halo 后应与 golden 一致");

    auto gpuOff = runClusterPipeline(hits, numSlices, config, /*withHalo=*/false);
    CHECK(gpuOff[0] != gpuOff[1], "关 halo 应复现切断错误（反向验证 halo 生效）");
}

/// 场景 B：接缝时间窗边界——跨界 Δt = s 连通、s+1 断开；空间不相邻不合并
void testSeamTimeWindow() {
    const PixelClusterConfig config = makeConfig();
    const int s = config.s_ticks;
    const int numSlices = 4;

    // Δt = W - toa_i + toa_j：toa_i = W-1，toa_j = s-1 → Δt = s（连通）
    {
        std::vector<ClusterHit> hits = {
            {100, 100, 2 * W_SLICE - 1, 0},
            {100, 101, 2 * W_SLICE + s - 1, 1},
        };
        auto gpu = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
        CHECK(gpu[0] == gpu[1], "跨界 Δt=s 应连通");
    }
    // toa_j = s → Δt = s+1（断开）
    {
        std::vector<ClusterHit> hits = {
            {100, 100, 2 * W_SLICE - 1, 0},
            {100, 101, 2 * W_SLICE + s, 1},
        };
        auto gpu = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
        CHECK(gpu[0] != gpu[1], "跨界 Δt=s+1 应断开");
    }
    // 时间满足但空间距离 2 > d：不合并
    {
        std::vector<ClusterHit> hits = {
            {100, 100, 2 * W_SLICE - 1, 0},
            {100, 102, 2 * W_SLICE + 1, 1},
        };
        auto gpu = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
        CHECK(gpu[0] != gpu[1], "接缝处空间不相邻不应合并");
    }
}

/// 场景 C：随机混合场景——跨界簇 + 桶内簇 + 多种子 + 乱序，与 golden 对拍
void testRandomMixedScene(uint32_t seed, bool shuffle) {
    const PixelClusterConfig config = makeConfig();
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    gp.minPts = 0;

    const int numSlices = 64;
    ClusterSynthGen gen(gp, 1024, 1024, seed);
    std::mt19937 rng(seed * 17 + 3);

    const int boxR = 4 * gp.d;
    const int spacing = 2 * boxR + gp.d + 2;
    const int cellsX = 1024 / spacing;
    std::uniform_int_distribution<int> dSlice(1, numSlices - 2);
    std::uniform_int_distribution<int> dHits(4, 20);
    std::uniform_int_distribution<int64_t> dMargin(gp.s, W_SLICE - gp.s - 30);
    const int nClusters = 120;
    for (int c = 0; c < nClusters; ++c) {
        const int cx = (c % cellsX) * spacing + spacing / 2;
        const int cy = (c / cellsX) * spacing + spacing / 2;
        int64_t t0;
        if (c % 3 == 0) {
            // 三分之一的簇骑跨 slice 边界：t0 在边界前 10 tick 内起步，
            // 簇内步长 1 tick、至少 4 命中 → 必然跨界（最多跨 1 条边界）
            t0 = (int64_t)dSlice(rng) * W_SLICE - 1 - (int64_t)(rng() % 3);
        } else {
            t0 = (int64_t)dSlice(rng) * W_SLICE + dMargin(rng);
        }
        gen.addCluster(cx, cy, t0, dHits(rng), boxR, /*tSpread=*/1);
    }
    if (shuffle) gen.shuffle();

    const auto& hits = gen.data().hits;
    auto gpu = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
    auto golden = clusterGolden(hits, gp);
    CHECK(samePartition(gpu, golden), "混合场景 GPU 与 golden 不一致");
    CHECK(samePartition(gpu, gen.data().truth), "混合场景 GPU 与生成器真值不一致");
}

/// 场景 D：边缘情况——空输入、首末 slice、相邻桶一侧为空
void testEdgeCases() {
    const PixelClusterConfig config = makeConfig();
    const int numSlices = 4;

    auto gpuEmpty = runClusterPipeline({}, numSlices, config, /*withHalo=*/true);
    CHECK(gpuEmpty.empty(), "空输入应返回空标号");

    // 首 slice 头部与末 slice 尾部各一个孤立命中：无接缝伙伴，各自成簇
    std::vector<ClusterHit> hits = {
        {10, 10, 0, 0},
        {400, 400, (int64_t)numSlices * W_SLICE - 1, 1},
    };
    auto gpu = runClusterPipeline(hits, numSlices, config, /*withHalo=*/true);
    CHECK(gpu[0] != gpu[1], "孤立命中应各自成簇");
}

} // namespace

int main() {
    testCrossSliceMerge();
    testSeamTimeWindow();
    testRandomMixedScene(/*seed=*/401, /*shuffle=*/false);
    testRandomMixedScene(/*seed=*/502, /*shuffle=*/true);
    testRandomMixedScene(/*seed=*/603, /*shuffle=*/true);
    testEdgeCases();
    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
