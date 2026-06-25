/**
 * @file test_pixelClusterL5.cu
 * @brief Step 5 验证：L5 按簇输出 + cluster_offsets
 *
 * 覆盖（与计划文档 Step 5 验收一致）：
 *  - L2→L3→L4→flatten→L5 后，输出数组同簇连续
 *  - cluster_offsets 边界正确、单调、总命中数守恒
 *  - clusteredOutput 凭 sorted.src_idx 正确取回完整 ParsedData
 *  - ring aux 布局为 [NC, offset_0, ..., offset_NC]
 *  - 空输入、单命中、跨 slice 簇、随机乱序混合场景
 * 运行方式：make test_pixelClusterL5 && ./test_pixelClusterL5（需 GPU）
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <vector>

#include "ParsedData.h"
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

constexpr int W_SLICE = 1000;

struct L5Result {
    std::vector<int>     outputOrig;
    std::vector<int32_t> offsets;
    int32_t              nClusters = 0;
};

PixelClusterConfig makeConfig() {
    PixelClusterConfig config; // d=1, s=16
    config.slice_width_ticks = W_SLICE;
    return config;
}

ClusterInputSoA allocSoA(size_t cap) {
    ClusterInputSoA s{};
    CHECK_CUDA(cudaMallocManaged(&s.gx, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&s.gy, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&s.toa, cap * sizeof(uint16_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&s.slice, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&s.src_idx, cap * sizeof(int32_t), cudaMemAttachHost));
    return s;
}

void freeSoA(ClusterInputSoA& s) {
    cudaFree(s.gx);
    cudaFree(s.gy);
    cudaFree(s.toa);
    cudaFree(s.slice);
    cudaFree(s.src_idx);
    s = ClusterInputSoA{};
}

ClusterOutputWork allocOutputWork(size_t cap) {
    ClusterOutputWork w{};
    CHECK_CUDA(cudaMallocManaged(&w.root_counts, (cap + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&w.root_offsets, (cap + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&w.root_flags, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&w.root_ranks, cap * sizeof(int32_t), cudaMemAttachHost));
    return w;
}

void freeOutputWork(ClusterOutputWork& w) {
    cudaFree(w.root_counts);
    cudaFree(w.root_offsets);
    cudaFree(w.root_flags);
    cudaFree(w.root_ranks);
    w = ClusterOutputWork{};
}

ParsedData makeParsedForHit(const ClusterHit& h, int originalIndex) {
    ParsedData pd{};
    pd.PID = 0xC1000000ull + static_cast<uint64_t>(originalIndex);
    pd.SID = static_cast<uint16_t>(h.t / W_SLICE);
    pd.ToA = static_cast<uint16_t>(h.t % W_SLICE);
    pd.Col = h.gx;
    pd.Row = h.gy;
    pd.POS = h.gy * 4096 + h.gx;
    pd.TOF = originalIndex; // L5 校验用：反查原始 ParsedData 下标
    return pd;
}

L5Result runPipelineL5(const std::vector<ClusterHit>& hits, int numSlices,
                       const PixelClusterConfig& config, bool withHalo) {
    const size_t n = hits.size();
    const size_t cap = n > 0 ? n : 1;

    ClusterInputSoA in = allocSoA(cap);
    ClusterInputSoA sorted = allocSoA(cap);
    ClusterBuckets buckets{};
    ClusterOutputWork work = allocOutputWork(cap);
    unsigned int* nValid = nullptr;
    int32_t* labels = nullptr;
    ParsedData* allParsed = nullptr;
    ParsedData* clusteredOutput = nullptr;
    int32_t* ringAux = nullptr;

    CHECK_CUDA(cudaMallocManaged(&nValid, sizeof(unsigned int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&labels, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&allParsed, cap * sizeof(ParsedData), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&clusteredOutput, cap * sizeof(ParsedData),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&ringAux, (cap + 2) * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.offsets, (numSlices + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.count, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.cursor, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));

    for (size_t i = 0; i < n; ++i) {
        CHECK(hits[i].t >= 0 && hits[i].t < (int64_t)numSlices * W_SLICE,
              "合成命中时间超出 slice 范围");
        in.gx[i] = hits[i].gx;
        in.gy[i] = hits[i].gy;
        in.toa[i] = static_cast<uint16_t>(hits[i].t % W_SLICE);
        in.slice[i] = static_cast<int32_t>(hits[i].t / W_SLICE);
        in.src_idx[i] = static_cast<int32_t>(i);
        allParsed[i] = makeParsedForHit(hits[i], static_cast<int>(i));
    }
    *nValid = static_cast<unsigned int>(n);

    cudaStream_t stream = nullptr;
    CHECK_CUDA(cudaStreamCreate(&stream));
    CHECK(attachClusterSoAToStream(stream, in, cap, cudaMemAttachSingle), "in 绑定失败");
    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachSingle),
          "sorted 绑定失败");
    CHECK(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachSingle),
          "buckets 绑定失败");
    CHECK(attachClusterOutputWorkToStream(stream, work, cap, cudaMemAttachSingle),
          "L5 work 绑定失败");
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, labels, cap * sizeof(int32_t),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, allParsed, cap * sizeof(ParsedData),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, clusteredOutput, cap * sizeof(ParsedData),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringAux, (cap + 2) * sizeof(int32_t),
                                        cudaMemAttachSingle));

    HistogramDimensions dims;
    syncClusterParams(dims, config);
    CHECK(launch_bucket_sort_by_slice(stream, in, nValid, static_cast<unsigned int>(cap),
                                      numSlices, sorted, buckets),
          "L2 启动失败");
    CHECK(launch_cluster_within_buckets(stream, sorted, nValid, static_cast<unsigned int>(cap),
                                        numSlices, buckets, labels),
          "L3 启动失败");
    if (withHalo) {
        CHECK(launch_merge_bucket_boundaries(stream, sorted, numSlices, buckets, labels),
              "L4 启动失败");
    }
    CHECK(launch_flatten_labels(stream, nValid, static_cast<unsigned int>(cap), labels),
          "flatten 启动失败");
    CHECK(launch_emit_cluster_ring_output(stream, sorted, nValid,
                                          static_cast<unsigned int>(cap), labels, allParsed,
                                          clusteredOutput, ringAux,
                                          static_cast<unsigned int>(cap + 2), work),
          "L5 启动失败");
    CHECK_CUDA(cudaDeviceSynchronize());

    CHECK_CUDA(cudaStreamAttachMemAsync(stream, clusteredOutput, cap * sizeof(ParsedData),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringAux, (cap + 2) * sizeof(int32_t),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamSynchronize(stream));

    L5Result result;
    result.nClusters = ringAux[0];
    result.outputOrig.resize(n);
    for (size_t i = 0; i < n; ++i) result.outputOrig[i] = clusteredOutput[i].TOF;
    result.offsets.assign(ringAux + 1, ringAux + result.nClusters + 2);

    cudaStreamDestroy(stream);
    freeSoA(in);
    freeSoA(sorted);
    freeOutputWork(work);
    cudaFree(nValid);
    cudaFree(labels);
    cudaFree(allParsed);
    cudaFree(clusteredOutput);
    cudaFree(ringAux);
    cudaFree(buckets.offsets);
    cudaFree(buckets.count);
    cudaFree(buckets.cursor);
    return result;
}

int countGoldenClusters(const std::vector<int>& golden) {
    std::map<int, int> labels;
    for (int l : golden) {
        if (l != CLUSTER_NOISE) labels[l] = 1;
    }
    return static_cast<int>(labels.size());
}

void verifyL5Result(const std::vector<ClusterHit>& hits, const std::vector<int>& golden,
                    const L5Result& result) {
    const int n = static_cast<int>(hits.size());
    CHECK(static_cast<int>(result.outputOrig.size()) == n, "输出 hit 数应守恒");
    CHECK(result.nClusters == countGoldenClusters(golden), "簇数应与 golden 一致");
    CHECK(static_cast<int>(result.offsets.size()) == result.nClusters + 1,
          "offset 数量应为 nClusters+1");
    CHECK(result.offsets[0] == 0, "clusterOffsets[0] 应为 0");
    CHECK(result.offsets[result.nClusters] == n, "最后一个 offset 应为 N");

    std::vector<int> seen(n, 0);
    std::map<int, int> goldenLabelToCluster;
    for (int c = 0; c < result.nClusters; ++c) {
        const int32_t begin = result.offsets[c];
        const int32_t end = result.offsets[c + 1];
        CHECK(begin < end, "每个输出簇都应非空");
        CHECK(begin >= 0 && end <= n, "offset 不应越界");
        CHECK(begin <= end, "offset 应单调");

        const int firstOrig = result.outputOrig[begin];
        CHECK(firstOrig >= 0 && firstOrig < n, "输出 ParsedData.TOF 应能反查原始下标");
        const int label = golden[firstOrig];
        CHECK(label != CLUSTER_NOISE, "当前 GPU L5 测试不覆盖 L0 噪声输出");
        CHECK(goldenLabelToCluster.find(label) == goldenLabelToCluster.end(),
              "同一个 golden 簇不应分散到多个输出区间");
        goldenLabelToCluster[label] = c;

        for (int32_t p = begin; p < end; ++p) {
            const int orig = result.outputOrig[p];
            CHECK(orig >= 0 && orig < n, "输出 ParsedData.TOF 应在原始范围内");
            CHECK(!seen[orig], "同一原始 hit 不应重复输出");
            seen[orig] = 1;
            CHECK(golden[orig] == label, "同一个输出 offset 区间内必须是同一簇");
        }
    }
    for (int i = 0; i < n; ++i) CHECK(seen[i], "每个原始 hit 都应输出一次");
}

void runAndVerify(const std::vector<ClusterHit>& hits, int numSlices, bool withHalo) {
    const PixelClusterConfig config = makeConfig();
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    gp.minPts = 0;

    const auto golden = clusterGolden(hits, gp);
    const auto result = runPipelineL5(hits, numSlices, config, withHalo);
    verifyL5Result(hits, golden, result);
}

void testManualCrossSlice() {
    const int numSlices = 6;
    std::vector<ClusterHit> hits = {
        {100, 100, 2 * W_SLICE - 1, 0},
        {100, 101, 2 * W_SLICE + 1, 1},
        {300, 300, 3 * W_SLICE + 100, 2},
        {301, 301, 3 * W_SLICE + 108, 3},
        {700, 700, 4 * W_SLICE + 200, 4},
    };
    runAndVerify(hits, numSlices, /*withHalo=*/true);
}

void testRandomMixed(uint32_t seed, bool shuffle) {
    const PixelClusterConfig config = makeConfig();
    ClusterParams gp;
    gp.d = config.d;
    gp.s = config.s_ticks;
    gp.minPts = 0;

    const int numSlices = 64;
    ClusterSynthGen gen(gp, 1024, 1024, seed);
    std::mt19937 rng(seed * 19 + 5);
    const int boxR = 4 * gp.d;
    const int spacing = 2 * boxR + gp.d + 2;
    const int cellsX = 1024 / spacing;
    std::uniform_int_distribution<int> dSlice(1, numSlices - 2);
    std::uniform_int_distribution<int> dHits(3, 16);
    std::uniform_int_distribution<int64_t> dMargin(gp.s, W_SLICE - gp.s - 64);

    const int nClusters = 80;
    for (int c = 0; c < nClusters; ++c) {
        const int cx = (c % cellsX) * spacing + spacing / 2;
        const int cy = (c / cellsX) * spacing + spacing / 2;
        const int64_t t0 = (c % 4 == 0)
            ? (int64_t)dSlice(rng) * W_SLICE - 1 - (int64_t)(rng() % 3)
            : (int64_t)dSlice(rng) * W_SLICE + dMargin(rng);
        gen.addCluster(cx, cy, t0, dHits(rng), boxR, /*tSpread=*/1);
    }
    if (shuffle) gen.shuffle();
    runAndVerify(gen.data().hits, numSlices, /*withHalo=*/true);
}

void testSingletonsAndEmpty() {
    runAndVerify({}, 8, /*withHalo=*/true);
    std::vector<ClusterHit> one = {{10, 10, 123, 0}};
    runAndVerify(one, 8, /*withHalo=*/true);

    std::vector<ClusterHit> singles;
    for (int i = 0; i < 64; ++i) {
        singles.push_back({i * 3, i * 3, (int64_t)(i % 8) * W_SLICE + 50, i});
    }
    runAndVerify(singles, 8, /*withHalo=*/true);
}

} // namespace

int main() {
    testManualCrossSlice();
    testRandomMixed(/*seed=*/701, /*shuffle=*/false);
    testRandomMixed(/*seed=*/802, /*shuffle=*/true);
    testRandomMixed(/*seed=*/903, /*shuffle=*/true);
    testSingletonsAndEmpty();
    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
