/**
 * @file show_pixelClusterL5_output.cu
 * @brief 展示 L5 写入 cudaRing data/aux 后的数据形态
 *
 * 运行方式：make show_pixelClusterL5_output && ./show_pixelClusterL5_output
 */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <cuda_runtime.h>

#include "ParsedData.h"
#include "heatmapProcessor.h" // HistogramDimensions
#include "pixelCluster.h"

namespace {

constexpr int W_SLICE = 1000;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        if (!(cond)) {                                                          \
            std::fprintf(stderr, "[FAIL] %s:%d %s\n", __FILE__, __LINE__, msg); \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

#define CHECK_CUDA(expr)                                                        \
    do {                                                                        \
        cudaError_t e_ = (expr);                                                \
        if (e_ != cudaSuccess) {                                                \
            std::fprintf(stderr, "[FAIL] %s:%d CUDA: %s\n", __FILE__, __LINE__, \
                         cudaGetErrorString(e_));                               \
            std::exit(1);                                                       \
        }                                                                       \
    } while (false)

struct DemoHit {
    int gx;
    int gy;
    int64_t t;
    const char* note;
};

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

ParsedData makeParsed(const DemoHit& h, int origIdx) {
    ParsedData pd{};
    pd.PID = static_cast<uint64_t>(origIdx);
    pd.SID = static_cast<uint16_t>(h.t / W_SLICE);
    pd.ToA = static_cast<uint16_t>(h.t % W_SLICE);
    pd.Col = h.gx;
    pd.Row = h.gy;
    pd.POS = h.gy * 4096 + h.gx;
    pd.TOF = origIdx; // 展示用：输出时反查原始输入下标
    return pd;
}

void printInput(const std::vector<DemoHit>& hits) {
    std::printf("\n=== Input hits (raw order) ===\n");
    std::printf("idx  gx   gy   global_t  slice  toa  note\n");
    for (size_t i = 0; i < hits.size(); ++i) {
        std::printf("%3zu  %3d  %3d  %8lld  %5lld  %3lld  %s\n",
                    i, hits[i].gx, hits[i].gy, (long long)hits[i].t,
                    (long long)(hits[i].t / W_SLICE),
                    (long long)(hits[i].t % W_SLICE), hits[i].note);
    }
}

void printOutput(const ParsedData* ringData, const int32_t* ringAux) {
    const int32_t nClusters = ringAux[0];

    std::printf("\n=== ringAux ===\n");
    std::printf("ringAux[0] nClusters = %d\n", nClusters);
    std::printf("offsets:");
    for (int32_t i = 0; i <= nClusters; ++i) {
        std::printf(" %d", ringAux[1 + i]);
    }
    std::printf("\n");

    std::printf("\n=== ringData grouped by cluster ===\n");
    for (int32_t c = 0; c < nClusters; ++c) {
        const int32_t begin = ringAux[1 + c];
        const int32_t end = ringAux[1 + c + 1];
        std::printf("cluster %d: ringData[%d .. %d) size=%d\n",
                    c, begin, end, end - begin);
        for (int32_t p = begin; p < end; ++p) {
            const ParsedData& pd = ringData[p];
            const int globalT = static_cast<int>(pd.SID) * W_SLICE + static_cast<int>(pd.ToA);
            std::printf("  out[%2d] orig=%2d  gx=%3d gy=%3d  SID=%u ToA=%u global_t=%d\n",
                        p, pd.TOF, pd.Col, pd.Row,
                        static_cast<unsigned>(pd.SID),
                        static_cast<unsigned>(pd.ToA), globalT);
        }
    }
}

} // namespace

int main() {
    // d=1, s=16, W=1000。B 簇故意跨 slice 1/2 边界。
    const std::vector<DemoHit> hits = {
        {10,  10,   100, "A cluster"},
        {50,  50,  1995, "B cluster, slice tail"},
        {300, 300, 3050, "C singleton"},
        {11,  10,   105, "A cluster"},
        {700, 700, 1200, "D singleton"},
        {50,  51,  2003, "B cluster, next slice"},
        {10,  11,   110, "A cluster"},
        {51,  51,  2010, "B cluster"},
        {52,  51,  2020, "B cluster via chain"},
    };
    const int numSlices = 5;
    const size_t cap = hits.size();

    printInput(hits);

    ClusterInputSoA in = allocSoA(cap);
    ClusterInputSoA sorted = allocSoA(cap);
    ClusterBuckets buckets{};
    ClusterOutputWork work = allocOutputWork(cap);
    unsigned int* nValid = nullptr;
    int32_t* labels = nullptr;
    ParsedData* allParsed = nullptr;
    ParsedData* ringData = nullptr;
    int32_t* ringAux = nullptr;

    CHECK_CUDA(cudaMallocManaged(&nValid, sizeof(unsigned int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&labels, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&allParsed, cap * sizeof(ParsedData), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&ringData, cap * sizeof(ParsedData), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&ringAux, (cap + 2) * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.offsets, (numSlices + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.count, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.cursor, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));

    for (size_t i = 0; i < hits.size(); ++i) {
        in.gx[i] = hits[i].gx;
        in.gy[i] = hits[i].gy;
        in.toa[i] = static_cast<uint16_t>(hits[i].t % W_SLICE);
        in.slice[i] = static_cast<int32_t>(hits[i].t / W_SLICE);
        in.src_idx[i] = static_cast<int32_t>(i);
        allParsed[i] = makeParsed(hits[i], static_cast<int>(i));
    }
    *nValid = static_cast<unsigned int>(hits.size());

    cudaStream_t stream = nullptr;
    CHECK_CUDA(cudaStreamCreate(&stream));
    CHECK(attachClusterSoAToStream(stream, in, cap, cudaMemAttachSingle), "in 绑定失败");
    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachSingle), "sorted 绑定失败");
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
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringData, cap * sizeof(ParsedData),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringAux, (cap + 2) * sizeof(int32_t),
                                        cudaMemAttachSingle));

    PixelClusterConfig config;
    config.slice_width_ticks = W_SLICE;
    HistogramDimensions dims;
    syncClusterParams(dims, config);

    CHECK(launch_bucket_sort_by_slice(stream, in, nValid, static_cast<unsigned int>(cap),
                                      numSlices, sorted, buckets),
          "L2 启动失败");
    CHECK(launch_cluster_within_buckets(stream, sorted, nValid, static_cast<unsigned int>(cap),
                                        numSlices, buckets, labels),
          "L3 启动失败");
    CHECK(launch_merge_bucket_boundaries(stream, sorted, numSlices, buckets, labels),
          "L4 启动失败");
    CHECK(launch_flatten_labels(stream, nValid, static_cast<unsigned int>(cap), labels),
          "flatten 启动失败");
    CHECK(launch_emit_cluster_ring_output(stream, sorted, nValid, static_cast<unsigned int>(cap),
                                          labels, allParsed, ringData, ringAux,
                                          static_cast<unsigned int>(cap + 2), work),
          "L5 ring 输出启动失败");
    CHECK_CUDA(cudaDeviceSynchronize());

    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringData, cap * sizeof(ParsedData),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, ringAux, (cap + 2) * sizeof(int32_t),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamSynchronize(stream));

    printOutput(ringData, ringAux);

    cudaStreamDestroy(stream);
    freeSoA(in);
    freeSoA(sorted);
    freeOutputWork(work);
    cudaFree(nValid);
    cudaFree(labels);
    cudaFree(allParsed);
    cudaFree(ringData);
    cudaFree(ringAux);
    cudaFree(buckets.offsets);
    cudaFree(buckets.count);
    cudaFree(buckets.cursor);
    return 0;
}
