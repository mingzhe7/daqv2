/**
 * @file test_pixelClusterL3.cu
 * @brief Step 3 验证：L3 桶内并查集聚类（L2→L3 端到端，与 CPU golden 对拍）
 *
 * 覆盖（与计划文档 Step 3 验收一致）：
 *  - 簇不跨 slice 边界的合成数据：GPU 分簇 == CPU golden
 *  - 桶内时间边界：|ΔToA| = s 连通、s+1 断开
 *  - 大桶 fallback：单桶命中数 > shared 容量（1024）时走全局内存路径，结果不变
 *  - 乱序输入端到端不变性
 *  - 反向验证：跨 slice 边界的簇在无 halo 时被切断（Step 4 修复后此行为反转）
 * 运行方式：make test_pixelClusterL3 && ./test_pixelClusterL3（需 GPU）
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <vector>

#include "clusterGolden.h"
#include "clusterSynthData.h"
#include "heatmapProcessor.h" // HistogramDimensions
#include "pixelCluster.h"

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

#define CHECK_CUDA(expr)                                                          \
    do {                                                                          \
        cudaError_t e_ = (expr);                                                  \
        if (e_ != cudaSuccess) {                                                  \
            std::fprintf(stderr, "[FAIL] %s:%d CUDA: %s\n", __FILE__, __LINE__,   \
                         cudaGetErrorString(e_));                                 \
            std::exit(1);                                                         \
        }                                                                         \
    } while (false)

constexpr int64_t W_SLICE = 1000; // 合成数据的 slice 宽度（tick），< 65536 保证 toa 不回绕

/// 把 (gx, gy, t) 命中经 L2+L3+flatten 跑完，返回按原始下标的规范化簇标号
std::vector<int> runPipeline(const std::vector<ClusterHit>& hits, int numSlices,
                             const PixelClusterConfig& config) {
    const size_t n = hits.size();
    const size_t cap = std::max<size_t>(n, 1);

    ClusterInputSoA in{}, sorted{};
    ClusterBuckets buckets{};
    unsigned int* nValid = nullptr;
    int32_t* labels = nullptr;
    CHECK_CUDA(cudaMallocManaged(&in.gx, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&in.gy, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&in.toa, cap * sizeof(uint16_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&in.slice, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&in.src_idx, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&sorted.gx, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&sorted.gy, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&sorted.toa, cap * sizeof(uint16_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&sorted.slice, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&sorted.src_idx, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&nValid, sizeof(unsigned int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.offsets, (numSlices + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.count, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.cursor, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&labels, cap * sizeof(int32_t), cudaMemAttachHost));

    for (size_t i = 0; i < n; ++i) {
        CHECK(hits[i].t >= 0 && hits[i].t < (int64_t)numSlices * W_SLICE,
              "合成命中时间超出 slice 范围");
        in.gx[i] = hits[i].gx;
        in.gy[i] = hits[i].gy;
        in.toa[i] = (uint16_t)(hits[i].t % W_SLICE);
        in.slice[i] = (int32_t)(hits[i].t / W_SLICE);
        in.src_idx[i] = (int32_t)i;
    }
    *nValid = (unsigned int)n;

    cudaStream_t stream = nullptr;
    CHECK_CUDA(cudaStreamCreate(&stream));
    CHECK(attachClusterSoAToStream(stream, in, cap, cudaMemAttachSingle), "in 绑定失败");
    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachSingle), "sorted 绑定失败");
    CHECK(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachSingle),
          "buckets 绑定失败");
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, labels, cap * sizeof(int32_t),
                                        cudaMemAttachSingle));

    HistogramDimensions dims;
    syncClusterParams(dims, config);
    CHECK(launch_bucket_sort_by_slice(stream, in, nValid, (unsigned int)cap, numSlices,
                                      sorted, buckets),
          "L2 启动失败");
    CHECK(launch_cluster_within_buckets(stream, sorted, nValid, (unsigned int)cap,
                                        numSlices, buckets, labels),
          "L3 启动失败");
    CHECK(launch_flatten_labels(stream, nValid, (unsigned int)cap, labels), "flatten 启动失败");
    CHECK_CUDA(cudaDeviceSynchronize());

    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachHost), "sorted 回绑失败");
    CHECK(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachHost),
          "buckets 回绑失败");
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, labels, cap * sizeof(int32_t),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamSynchronize(stream));

    // 标签从 sorted 下标域映射回原始下标域，并规范化为"簇内最小原始下标"
    std::map<int32_t, int> rootToMin; // 根标号（sorted 域）→ 簇内最小原始下标
    std::vector<int32_t> origRoot(n, -1);
    for (size_t k = 0; k < n; ++k) {
        const int orig = sorted.src_idx[k];
        const int32_t r = labels[k];
        origRoot[orig] = r;
        auto it = rootToMin.find(r);
        if (it == rootToMin.end() || orig < it->second) rootToMin[r] = orig;
    }
    std::vector<int> canon(n);
    for (size_t i = 0; i < n; ++i) canon[i] = rootToMin[origRoot[i]];

    cudaStreamDestroy(stream);
    cudaFree(in.gx); cudaFree(in.gy); cudaFree(in.toa); cudaFree(in.slice); cudaFree(in.src_idx);
    cudaFree(sorted.gx); cudaFree(sorted.gy); cudaFree(sorted.toa); cudaFree(sorted.slice);
    cudaFree(sorted.src_idx);
    cudaFree(nValid); cudaFree(buckets.offsets); cudaFree(buckets.count); cudaFree(buckets.cursor);
    cudaFree(labels);
    return canon;
}

/// 场景 A：多簇 + 噪声，全部不跨 slice 边界，GPU == golden
void testGoldenAgreement(uint32_t seed, bool shuffle) {
    PixelClusterConfig config; // d=1, s=16
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    gp.minPts = 0;

    const int numSlices = 64;
    ClusterSynthGen gen(gp, 1024, 1024, seed);
    std::mt19937 rng(seed * 31 + 7);

    // 安全间距网格摆放（与生成器 makeRandomScene 同样的间距推导）
    const int boxR = 4 * gp.d;
    const int spacing = 2 * boxR + gp.d + 2;
    const int cellsX = 1024 / spacing;
    std::uniform_int_distribution<int> dSlice(0, numSlices - 1);
    std::uniform_int_distribution<int> dHits(2, 20);
    std::uniform_int_distribution<int64_t> dMargin(gp.s, W_SLICE - gp.s - 30);
    const int nClusters = 120;
    for (int c = 0; c < nClusters; ++c) {
        const int cx = (c % cellsX) * spacing + spacing / 2;
        const int cy = (c / cellsX) * spacing + spacing / 2;
        // t0 离 slice 边界 ≥ s，簇内步长 1 tick、最多 20 命中 → 不跨界
        const int64_t t0 = (int64_t)dSlice(rng) * W_SLICE + dMargin(rng);
        gen.addCluster(cx, cy, t0, dHits(rng), boxR, /*tSpread=*/1);
    }
    if (shuffle) gen.shuffle();

    const auto& hits = gen.data().hits;
    auto gpu = runPipeline(hits, numSlices, config);
    auto golden = clusterGolden(hits, gp);
    CHECK(samePartition(gpu, golden), "GPU 分簇与 CPU golden 不一致");
    CHECK(samePartition(gpu, gen.data().truth), "GPU 分簇与生成器真值不一致");
}

/// 场景 B：桶内时间边界（|ΔToA| = s 连通，= s+1 断开）
void testTimeBoundaryInBucket() {
    PixelClusterConfig config;
    config.s_ticks = 16;
    const int numSlices = 4;

    // 同一 slice 内：A-B 相距 s（连通），C 与 B 相距 s+1（断开）
    std::vector<ClusterHit> hits = {
        {100, 100, 100, 0},
        {100, 101, 100 + config.s_ticks, 1},
        {101, 101, 100 + 2 * config.s_ticks + 1, 2},
    };
    auto gpu = runPipeline(hits, numSlices, config);
    CHECK(gpu[0] == gpu[1], "|ΔToA|=s 应连通");
    CHECK(gpu[2] != gpu[0], "|ΔToA|=s+1 应断开");

    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    CHECK(samePartition(gpu, clusterGolden(hits, gp)), "时间边界场景与 golden 不一致");
}

/// 场景 C：大桶 fallback——单桶 2000 命中（> shared 容量 1024）
void testBigBucketFallback() {
    PixelClusterConfig config; // d=1, s=16
    const int numSlices = 4;
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;

    // 100 个 4×5=20 命中的实心簇，安全间距摆放，全部塞进 slice 1
    std::vector<ClusterHit> hits;
    const int spacing = 8; // 簇尺寸 4×5，间距 8 > 4+d
    for (int c = 0; c < 100; ++c) {
        const int x0 = (c % 32) * spacing + 4;
        const int y0 = (c / 32) * spacing + 4;
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = 0; dx < 4; ++dx)
                hits.push_back({x0 + dx, y0 + dy, W_SLICE + 500 + (dx + dy) % 2,
                                (int)hits.size()});
    }
    CHECK((int)hits.size() == 2000 && 2000 > 1024, "场景应超过 shared 容量触发 fallback");

    auto gpu = runPipeline(hits, numSlices, config);
    auto golden = clusterGolden(hits, gp);
    CHECK(samePartition(gpu, golden), "大桶 fallback 分簇与 golden 不一致");
}

/// 场景 D：跨 slice 边界的簇——无 halo 时必然被切断（反向验证，Step 4 修复后反转）
void testCrossSliceSplitWithoutHalo() {
    PixelClusterConfig config;
    config.s_ticks = 16;
    const int numSlices = 4;

    // 两命中空间相邻、时间相差 2 tick，但正好骑在 slice 1/2 边界两侧
    std::vector<ClusterHit> hits = {
        {200, 200, 2 * W_SLICE - 1, 0},
        {200, 201, 2 * W_SLICE + 1, 1},
    };
    // golden（全局时间）认为是一个簇
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    auto golden = clusterGolden(hits, gp);
    CHECK(golden[0] == golden[1], "golden 应判为同簇（前提自检）");

    // 无 halo 的 GPU 必然切断——该断言记录 Step 3 的已知局限
    auto gpu = runPipeline(hits, numSlices, config);
    CHECK(gpu[0] != gpu[1], "无 halo 时跨界簇应被切断（Step 4 修复后此断言反转）");
}

} // namespace

int main() {
    testGoldenAgreement(/*seed=*/101, /*shuffle=*/false);
    testGoldenAgreement(/*seed=*/202, /*shuffle=*/true);
    testGoldenAgreement(/*seed=*/303, /*shuffle=*/true);
    testTimeBoundaryInBucket();
    testBigBucketFallback();
    testCrossSliceSplitWithoutHalo();
    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
