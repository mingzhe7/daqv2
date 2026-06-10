/**
 * @file test_pixelClusterL2.cu
 * @brief Step 2 验证：L2 计数排序按 slice 分桶
 *
 * 验收（与计划文档 Step 2 一致）：
 *  - 输出按 slice 非降序；CSR 偏移正确（offsets[0]=0、offsets[S]=N、单调）
 *  - 排序是置换：每桶命中集合与输入逐字段一致，不增不减
 *  - 乱序输入正确归桶；空桶/全同桶/空输入/单命中边界
 *  - 越界 slice 钳制到边界桶（防御行为）
 * 运行方式：make test_pixelClusterL2 && ./test_pixelClusterL2（需 GPU）
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <vector>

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

struct HostRow {
    int gx, gy;
    uint16_t toa;
    int32_t slice, src_idx;
};

/// 统一内存 SoA 的分配/释放（cudaMemAttachHost：CPU 先安全填充，Orin 流绑定协议）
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

/// 跑一次 L2 并做全部验收检查（期望桶号 = 输入 slice 钳制到 [0,numSlices)）
void runAndVerify(const std::vector<HostRow>& rows, int numSlices) {
    const size_t n = rows.size();
    const size_t cap = std::max<size_t>(n, 1);

    ClusterInputSoA in = allocSoA(cap);
    ClusterInputSoA sorted = allocSoA(cap);
    unsigned int* nValid = nullptr;
    ClusterBuckets buckets{};
    CHECK_CUDA(cudaMallocManaged(&nValid, sizeof(unsigned int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.offsets, (numSlices + 1) * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.count, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&buckets.cursor, numSlices * sizeof(int32_t),
                                 cudaMemAttachHost));

    for (size_t i = 0; i < n; ++i) {
        in.gx[i] = rows[i].gx;
        in.gy[i] = rows[i].gy;
        in.toa[i] = rows[i].toa;
        in.slice[i] = rows[i].slice;
        in.src_idx[i] = rows[i].src_idx;
    }
    *nValid = (unsigned int)n;

    cudaStream_t stream = nullptr;
    CHECK_CUDA(cudaStreamCreate(&stream));

    // GPU 用前：绑定到处理流（cudaMemAttachSingle）
    CHECK(attachClusterSoAToStream(stream, in, cap, cudaMemAttachSingle), "in 绑定失败");
    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachSingle),
          "sorted 绑定失败");
    CHECK(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachSingle),
          "buckets 绑定失败");
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int),
                                        cudaMemAttachSingle));

    CHECK(launch_bucket_sort_by_slice(stream, in, nValid, (unsigned int)cap, numSlices,
                                      sorted, buckets),
          "L2 启动失败");
    CHECK_CUDA(cudaDeviceSynchronize());

    // CPU 读结果前：回绑 Host 并同步流
    CHECK(attachClusterSoAToStream(stream, in, cap, cudaMemAttachHost), "in 回绑失败");
    CHECK(attachClusterSoAToStream(stream, sorted, cap, cudaMemAttachHost), "sorted 回绑失败");
    CHECK(attachClusterBucketsToStream(stream, buckets, numSlices, cudaMemAttachHost),
          "buckets 回绑失败");
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, nValid, sizeof(unsigned int),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamSynchronize(stream));

    // CPU 期望：按钳制后桶号分组
    auto clamp = [&](int32_t s) {
        return s < 0 ? 0 : (s >= numSlices ? numSlices - 1 : s);
    };
    std::vector<std::vector<int32_t>> expect(numSlices); // 每桶 src_idx 集合
    std::map<int32_t, HostRow> bySrc;
    for (const auto& r : rows) {
        expect[clamp(r.slice)].push_back(r.src_idx);
        bySrc[r.src_idx] = r;
    }

    // 验收 1：CSR 偏移
    CHECK(buckets.offsets[0] == 0, "offsets[0] 应为 0");
    CHECK(buckets.offsets[numSlices] == (int32_t)n, "offsets[S] 应为 N（总数守恒）");
    for (int b = 0; b < numSlices; ++b) {
        CHECK(buckets.offsets[b] <= buckets.offsets[b + 1], "offsets 应单调非降");
        CHECK(buckets.offsets[b + 1] - buckets.offsets[b] == (int32_t)expect[b].size(),
              "桶大小与期望不一致");
    }

    // 验收 2：输出按 slice 非降序，且每桶集合与输入一致（置换、字段保真）
    for (int b = 0; b < numSlices; ++b) {
        std::vector<int32_t> got;
        for (int32_t k = buckets.offsets[b]; k < buckets.offsets[b + 1]; ++k) {
            CHECK(sorted.slice[k] == b, "桶内 slice 标号应等于桶号");
            const auto it = bySrc.find(sorted.src_idx[k]);
            CHECK(it != bySrc.end(), "输出 src_idx 不在输入集中");
            CHECK(sorted.gx[k] == it->second.gx && sorted.gy[k] == it->second.gy &&
                      sorted.toa[k] == it->second.toa,
                  "重排后字段不保真");
            got.push_back(sorted.src_idx[k]);
        }
        auto exp = expect[b];
        std::sort(got.begin(), got.end());
        std::sort(exp.begin(), exp.end());
        CHECK(got == exp, "桶内命中集合与期望不一致");
    }

    cudaStreamDestroy(stream);
    freeSoA(in);
    freeSoA(sorted);
    cudaFree(nValid);
    cudaFree(buckets.offsets);
    cudaFree(buckets.count);
    cudaFree(buckets.cursor);
}

std::vector<HostRow> makeRows(uint32_t seed, int n, int sliceLo, int sliceHi) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dc(0, 447), dr(0, 511), dt(0, 0xFFFF);
    std::uniform_int_distribution<int> ds(sliceLo, sliceHi);
    std::vector<HostRow> rows(n);
    for (int i = 0; i < n; ++i) {
        rows[i] = {dc(rng), dr(rng), (uint16_t)dt(rng), ds(rng), i};
    }
    return rows;
}

} // namespace

int main() {
    // 大规模乱序：30 万命中、8000 桶（含大量空桶）
    runAndVerify(makeRows(11, 300000, 0, 7999), 8000);

    // 倾斜分布：全部集中在少数桶（原子争用最大化）
    runAndVerify(makeRows(12, 100000, 0, 3), 8000);

    // 全同桶
    runAndVerify(makeRows(13, 50000, 42, 42), 8000);

    // 空输入、单命中
    runAndVerify({}, 8000);
    runAndVerify(makeRows(14, 1, 0, 7999), 8000);

    // 越界 slice 钳制（防御行为）：负值入桶 0，超界入桶 S-1
    {
        auto rows = makeRows(15, 1000, 0, 99);
        rows[0].slice = -5;
        rows[1].slice = 100000;
        runAndVerify(rows, 100);
    }

    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
