/**
 * @file clusterTestHarness.h
 * @brief 测试专用：L2→L3(→L4)→flatten 聚类流水线运行器（L3/L4 测试共用）
 *
 * 输入 (gx, gy, t) 命中（t 为全局 tick），按 config.slice_width_ticks 切片，
 * 跑完 GPU 流水线后返回按原始下标规范化的簇标号（簇标号 = 簇内最小原始下标），
 * 可直接与 clusterGolden 输出做 samePartition 比较。
 * 全程遵循 AGX Orin 统一内存流绑定协议。
 */
#ifndef CLUSTER_TEST_HARNESS_H
#define CLUSTER_TEST_HARNESS_H

#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

#include <cuda_runtime.h>

#include "clusterGolden.h"
#include "heatmapProcessor.h" // HistogramDimensions
#include "pixelCluster.h"

inline void th_require(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL][harness] %s\n", msg);
        std::exit(1);
    }
}

inline void th_cuda(cudaError_t e, const char* what) {
    if (e != cudaSuccess) {
        std::fprintf(stderr, "[FAIL][harness] %s: %s\n", what, cudaGetErrorString(e));
        std::exit(1);
    }
}

/**
 * @param withHalo true = 在 L3 与 flatten 之间执行 L4 跨桶边界合并
 */
inline std::vector<int> runClusterPipeline(const std::vector<ClusterHit>& hits,
                                           int numSlices,
                                           const PixelClusterConfig& config,
                                           bool withHalo) {
    const int64_t W = config.slice_width_ticks;
    th_require(W > 0 && W < 65536, "config.slice_width_ticks 必须在 (0, 65536)");
    const size_t n = hits.size();
    const size_t cap = n > 0 ? n : 1;

    ClusterInputSoA in{}, sorted{};
    ClusterBuckets buckets{};
    unsigned int* nValid = nullptr;
    int32_t* labels = nullptr;
    th_cuda(cudaMallocManaged(&in.gx, cap * sizeof(int), cudaMemAttachHost), "alloc in.gx");
    th_cuda(cudaMallocManaged(&in.gy, cap * sizeof(int), cudaMemAttachHost), "alloc in.gy");
    th_cuda(cudaMallocManaged(&in.toa, cap * sizeof(uint16_t), cudaMemAttachHost), "alloc in.toa");
    th_cuda(cudaMallocManaged(&in.slice, cap * sizeof(int32_t), cudaMemAttachHost),
            "alloc in.slice");
    th_cuda(cudaMallocManaged(&in.src_idx, cap * sizeof(int32_t), cudaMemAttachHost),
            "alloc in.src_idx");
    th_cuda(cudaMallocManaged(&sorted.gx, cap * sizeof(int), cudaMemAttachHost), "alloc s.gx");
    th_cuda(cudaMallocManaged(&sorted.gy, cap * sizeof(int), cudaMemAttachHost), "alloc s.gy");
    th_cuda(cudaMallocManaged(&sorted.toa, cap * sizeof(uint16_t), cudaMemAttachHost),
            "alloc s.toa");
    th_cuda(cudaMallocManaged(&sorted.slice, cap * sizeof(int32_t), cudaMemAttachHost),
            "alloc s.slice");
    th_cuda(cudaMallocManaged(&sorted.src_idx, cap * sizeof(int32_t), cudaMemAttachHost),
            "alloc s.src_idx");
    th_cuda(cudaMallocManaged(&nValid, sizeof(unsigned int), cudaMemAttachHost), "alloc nValid");
    th_cuda(cudaMallocManaged(&buckets.offsets, (numSlices + 1) * sizeof(int32_t),
                              cudaMemAttachHost),
            "alloc offsets");
    th_cuda(cudaMallocManaged(&buckets.count, numSlices * sizeof(int32_t), cudaMemAttachHost),
            "alloc count");
    th_cuda(cudaMallocManaged(&buckets.cursor, numSlices * sizeof(int32_t), cudaMemAttachHost),
            "alloc cursor");
    th_cuda(cudaMallocManaged(&labels, cap * sizeof(int32_t), cudaMemAttachHost), "alloc labels");

    for (size_t i = 0; i < n; ++i) {
        th_require(hits[i].t >= 0 && hits[i].t < (int64_t)numSlices * W,
                   "合成命中时间超出 slice 范围");
        in.gx[i] = hits[i].gx;
        in.gy[i] = hits[i].gy;
        in.toa[i] = (uint16_t)(hits[i].t % W);
        in.slice[i] = (int32_t)(hits[i].t / W);
        in.src_idx[i] = (int32_t)i;
    }
    *nValid = (unsigned int)n;

    cudaStream_t stream = nullptr;
    th_cuda(cudaStreamCreate(&stream), "stream create");
    th_require(attachClusterSoAToStream(stream, in, cap, cudaMemAttachSingle), "in 绑定失败");
    th_require(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachSingle),
               "sorted 绑定失败");
    th_require(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachSingle),
               "buckets 绑定失败");
    th_cuda(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int), cudaMemAttachSingle),
            "nValid 绑定");
    th_cuda(cudaStreamAttachMemAsync(stream, labels, cap * sizeof(int32_t), cudaMemAttachSingle),
            "labels 绑定");

    HistogramDimensions dims;
    syncClusterParams(dims, config);
    th_require(launch_bucket_sort_by_slice(stream, in, nValid, (unsigned int)cap, numSlices,
                                           sorted, buckets),
               "L2 启动失败");
    th_require(launch_cluster_within_buckets(stream, sorted, nValid, (unsigned int)cap,
                                             numSlices, buckets, labels),
               "L3 启动失败");
    if (withHalo) {
        th_require(launch_merge_bucket_boundaries(stream, sorted, numSlices, buckets, labels),
                   "L4 启动失败");
    }
    th_require(launch_flatten_labels(stream, nValid, (unsigned int)cap, labels),
               "flatten 启动失败");
    th_cuda(cudaDeviceSynchronize(), "device sync");

    th_require(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachHost),
               "sorted 回绑失败");
    th_require(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachHost),
               "buckets 回绑失败");
    th_cuda(cudaStreamAttachMemAsync(stream, labels, cap * sizeof(int32_t), cudaMemAttachHost),
            "labels 回绑");
    th_cuda(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int), cudaMemAttachHost),
            "nValid 回绑");
    th_cuda(cudaStreamSynchronize(stream), "stream sync");

    // 标签从 sorted 下标域映射回原始下标域，并规范化为"簇内最小原始下标"
    std::map<int32_t, int> rootToMin;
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

#endif // CLUSTER_TEST_HARNESS_H
