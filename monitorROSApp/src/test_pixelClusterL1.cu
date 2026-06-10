/**
 * @file test_pixelClusterL1.cu
 * @brief Step 1 验证：GPU L1（解析 + 过滤 + SoA 提取）与 CPU 参考实现对拍
 *
 * 覆盖：
 *  1. encode64bit ↔ parse64bit roundtrip 自检（编码器正确性的前提）
 *  2. 随机大批量包 + 注入无效字（全零 / EoC 越界 / Pileup）：
 *     全量 ParsedData 逐字段一致、SoA 集合一致、N_valid 一致
 *  3. 空 bar 边界
 *  4. drop_pileup 开关行为
 * 运行方式：make test_pixelClusterL1 && ./test_pixelClusterL1（需 GPU）
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "clusterRawTestUtil.h"
#include "eventBuilder_kernel.h" // 交叉比对：与现 eventBuild kernel 的输出逐字段一致
#include "heatmapProcessor.h"    // HistogramDimensions, syncChipLayoutToEventBuilder
#include "pixelCluster.h"
#include "pixelClusterCommon.cuh"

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

/// 编码器自检：encode64bit 后 parse64bit 必须还原全部聚类相关字段
void testRoundtrip() {
    const int cols[] = {0, 1, 2, 222, 223, 224, 225, 446, 447};
    const int rows[] = {0, 1, 3, 4, 15, 16, 255, 256, 257, 510, 511};
    const uint16_t toas[] = {0, 1, 0x7FFF, 0xFFFF};
    for (int col : cols)
        for (int row : rows)
            for (uint16_t toa : toas)
                for (int pu = 0; pu <= 1; ++pu) {
                    const uint64_t w = encode64bit(col, row, toa, 100, pu != 0);
                    const ParsedData pd = parse64bit(w);
                    CHECK(pd.Col == col && pd.Row == row && pd.ToA == toa &&
                              pd.ToT == 100 && pd.Pileup == (pu != 0),
                          "roundtrip 字段不一致");
                }
    std::mt19937 rng(2026);
    std::uniform_int_distribution<int> dc(0, 447), dr(0, 511), dt(0, 0xFFFF), dq(1, 0x7FF);
    for (int k = 0; k < 20000; ++k) {
        const int col = dc(rng), row = dr(rng);
        const uint16_t toa = (uint16_t)dt(rng), tot = (uint16_t)dq(rng);
        const ParsedData pd = parse64bit(encode64bit(col, row, toa, tot, false));
        CHECK(pd.Col == col && pd.Row == row && pd.ToA == toa && pd.ToT == tot,
              "随机 roundtrip 字段不一致");
    }
}

/// CPU 参考实现：与 extractClusterInputKernel 完全相同的语义（共用判定函数）
struct RefSoARow {
    int gx, gy;
    uint16_t toa;
    int32_t slice, src_idx;
};

void cpuReference(const std::vector<RawTestPacket>& packets,
                  const HistogramDimensions& dims, int drop_pileup,
                  std::vector<ParsedData>& allParsed, std::vector<RefSoARow>& soaRows) {
    allParsed.clear();
    soaRows.clear();
    int32_t srcIdx = 0;
    for (const auto& p : packets) {
        const uint64_t pid_sid_word = (p.pid << 16) | ((uint64_t)p.sid << 7) |
                                      ((uint64_t)p.feb_id << 2) | p.tpx4_id;
        const PacketHeaderFields hf = decodePidSidFeb(pid_sid_word);
        for (uint64_t w : p.words) {
            ParsedData pd = parse64bit(w);
            pd.T0 = p.t0;
            pd.T0_sync = p.t0_sync;
            pd.PID = hf.pid;
            pd.SID = hf.sid;
            pd.FEB_ID = hf.feb_id;
            pd.TPX4_ID = hf.tpx4_id;
            pd.TOF = (uint16_t)pd.ToA - (uint16_t)(p.t0_sync & 0xFFFF);
            int gx = pd.Col;
            int gy = pd.Row;
            if (dims.num_chips > 1 && hf.tpx4_id < dims.num_chips) {
                gx += dims.chip_offset_col[hf.tpx4_id];
                gy += dims.chip_offset_row[hf.tpx4_id];
            }
            pd.POS = gy * dims.cols_2d + gx;
            allParsed.push_back(pd);
            if (isValidHit(w, pd, drop_pileup)) {
                soaRows.push_back({gx, gy, pd.ToA, computeSlice(hf, pd.ToA), srcIdx});
            }
            ++srcIdx;
        }
    }
}

bool sameParsed(const ParsedData& a, const ParsedData& b) {
    return a.T0 == b.T0 && a.T0_sync == b.T0_sync && a.PID == b.PID && a.SID == b.SID &&
           a.FEB_ID == b.FEB_ID && a.TPX4_ID == b.TPX4_ID && a.Top == b.Top &&
           a.EoC == b.EoC && a.SPGroup == b.SPGroup && a.SPixel == b.SPixel &&
           a.Pixel == b.Pixel && a.ToA == b.ToA && a.ufToA_start == b.ufToA_start &&
           a.ufToA_stop == b.ufToA_stop && a.fToA_rise == b.fToA_rise &&
           a.fToA_fall == b.fToA_fall && a.ToT == b.ToT && a.Pileup == b.Pileup &&
           a.Col == b.Col && a.Row == b.Row && a.POS == b.POS && a.TOF == b.TOF;
}

/// GPU 端跑一遍 L1 并与 CPU 参考比对
void runAndCompare(const std::vector<RawTestPacket>& packets,
                   const HistogramDimensions& dims, const PixelClusterConfig& config) {
    std::vector<char> barHost;
    std::vector<BatchInfo> batchHost;
    const unsigned int totalBlocks = buildRawBar(packets, barHost, batchHost);

    std::vector<ParsedData> refParsed;
    std::vector<RefSoARow> refRows;
    cpuReference(packets, dims, config.drop_pileup ? 1 : 0, refParsed, refRows);

    // 统一内存分配：cudaMemAttachHost 标志，CPU 先安全填充（AGX Orin 流绑定协议）
    char* d_bar = nullptr;
    BatchInfo* d_batch = nullptr;
    ParsedData* d_allParsed = nullptr;
    unsigned int* d_validCount = nullptr;
    ClusterInputSoA soa{};
    const size_t cap = std::max<size_t>(totalBlocks, 1);
    const size_t barBytes = std::max<size_t>(barHost.size(), 1);
    const size_t batchBytes = batchHost.size() * sizeof(BatchInfo);
    CHECK_CUDA(cudaMallocManaged(&d_bar, barBytes, cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&d_batch, batchBytes, cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&d_allParsed, cap * sizeof(ParsedData), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&d_validCount, sizeof(unsigned int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&soa.gx, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&soa.gy, cap * sizeof(int), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&soa.toa, cap * sizeof(uint16_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&soa.slice, cap * sizeof(int32_t), cudaMemAttachHost));
    CHECK_CUDA(cudaMallocManaged(&soa.src_idx, cap * sizeof(int32_t), cudaMemAttachHost));
    std::copy(barHost.begin(), barHost.end(), d_bar);
    std::copy(batchHost.begin(), batchHost.end(), d_batch);

    cudaStream_t stream = nullptr;
    CHECK_CUDA(cudaStreamCreate(&stream));

    // GPU 用前：绑定到处理流（cudaMemAttachSingle）
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_bar, barBytes, cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_batch, batchBytes, cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_allParsed, cap * sizeof(ParsedData),
                                        cudaMemAttachSingle));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_validCount, sizeof(unsigned int),
                                        cudaMemAttachSingle));
    CHECK(attachClusterSoAToStream(stream, soa, cap, cudaMemAttachSingle), "SoA 绑定失败");

    syncClusterParams(dims, config);
    CHECK(launch_extract_cluster_input(stream, d_bar, d_batch, (int)batchHost.size(),
                                       (int)sizeof(RawPacketHeader), totalBlocks,
                                       d_allParsed, soa, d_validCount),
          "L1 kernel 启动失败");

    // eventBuild kernel 交叉比对在同一流上排队（CPU 校验统一放在后面）
    ParsedData* ebParsed = nullptr;
    BatchInfo* eb_d_batch = nullptr;
    if (totalBlocks > 0) {
        CHECK_CUDA(cudaMallocManaged(&ebParsed, cap * sizeof(ParsedData), cudaMemAttachHost));
        CHECK_CUDA(cudaStreamAttachMemAsync(stream, ebParsed, cap * sizeof(ParsedData),
                                            cudaMemAttachSingle));
        syncChipLayoutToEventBuilder(dims);
        CHECK(launch_tpx4_event_kernel_only(stream, d_bar, batchHost.data(),
                                            (int)batchHost.size(), totalBlocks, ebParsed,
                                            &eb_d_batch, (int)sizeof(RawPacketHeader)),
              "eventBuilder kernel 启动失败");
    }
    CHECK_CUDA(cudaDeviceSynchronize());

    // CPU 读结果前：回绑 Host 并同步流
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_bar, barBytes, cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_batch, batchBytes, cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_allParsed, cap * sizeof(ParsedData),
                                        cudaMemAttachHost));
    CHECK_CUDA(cudaStreamAttachMemAsync(stream, d_validCount, sizeof(unsigned int),
                                        cudaMemAttachHost));
    CHECK(attachClusterSoAToStream(stream, soa, cap, cudaMemAttachHost), "SoA 回绑失败");
    if (ebParsed) {
        CHECK_CUDA(cudaStreamAttachMemAsync(stream, ebParsed, cap * sizeof(ParsedData),
                                            cudaMemAttachHost));
    }
    CHECK_CUDA(cudaStreamSynchronize(stream));

    // 比对 1：有效命中数
    CHECK(*d_validCount == refRows.size(), "N_valid 与 CPU 参考不一致");

    // 比对 2：全量 ParsedData 逐字段一致
    for (unsigned int i = 0; i < totalBlocks; ++i) {
        CHECK(sameParsed(refParsed[i], d_allParsed[i]), "ParsedData 字段与 CPU 参考不一致");
    }

    // 比对 2b：与现 eventBuild kernel 输出逐字段交叉比对（同一 bar，GPU 对 GPU）
    if (ebParsed) {
        for (unsigned int i = 0; i < totalBlocks; ++i) {
            CHECK(sameParsed(ebParsed[i], d_allParsed[i]),
                  "L1 输出与 eventBuild kernel 输出不一致");
        }
        cudaFree(eb_d_batch);
        cudaFree(ebParsed);
    }

    // 比对 3：SoA 集合一致（压实顺序未定义，按 src_idx 排序后比较）
    std::vector<RefSoARow> gpuRows(*d_validCount);
    for (unsigned int k = 0; k < *d_validCount; ++k) {
        gpuRows[k] = {soa.gx[k], soa.gy[k], soa.toa[k], soa.slice[k], soa.src_idx[k]};
    }
    auto bySrc = [](const RefSoARow& a, const RefSoARow& b) { return a.src_idx < b.src_idx; };
    std::sort(gpuRows.begin(), gpuRows.end(), bySrc);
    std::sort(refRows.begin(), refRows.end(), bySrc);
    for (size_t k = 0; k < refRows.size(); ++k) {
        CHECK(gpuRows[k].gx == refRows[k].gx && gpuRows[k].gy == refRows[k].gy &&
                  gpuRows[k].toa == refRows[k].toa && gpuRows[k].slice == refRows[k].slice &&
                  gpuRows[k].src_idx == refRows[k].src_idx,
              "SoA 行与 CPU 参考不一致");
    }

    cudaStreamDestroy(stream);
    cudaFree(d_bar);
    cudaFree(d_batch);
    cudaFree(d_allParsed);
    cudaFree(d_validCount);
    cudaFree(soa.gx);
    cudaFree(soa.gy);
    cudaFree(soa.toa);
    cudaFree(soa.slice);
    cudaFree(soa.src_idx);
}

/// 随机大批量场景（含注入无效字）；nChips > 1 时包轮流落在各芯片上
std::vector<RawTestPacket> makeScene(uint32_t seed, int nPackets, int wordsPerPacket,
                                     double zeroRate, double badEocRate, double pileupRate,
                                     int nChips = 1) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dc(0, 447), dr(0, 511), dt(0, 0xFFFF), dq(1, 0x7FF);
    std::uniform_real_distribution<double> du(0.0, 1.0);

    std::vector<RawTestPacket> packets(nPackets);
    for (int p = 0; p < nPackets; ++p) {
        auto& pk = packets[p];
        pk.t0 = 100000 + p;
        pk.t0_sync = 0x1234 + p;
        pk.pid = 7000 + p;
        pk.sid = (uint16_t)(p % 512);
        pk.feb_id = 5;
        pk.tpx4_id = (uint8_t)(p % nChips);
        pk.words.reserve(wordsPerPacket);
        for (int k = 0; k < wordsPerPacket; ++k) {
            const double u = du(rng);
            if (u < zeroRate) {
                pk.words.push_back(0); // 全零填充字
            } else if (u < zeroRate + badEocRate) {
                // EoC 字段 > 223（解析坐标无意义，必须被过滤）
                pk.words.push_back((0xFFULL << 55) | ((uint64_t)dt(rng) << 30) | (100ULL << 1));
            } else {
                const bool pu = du(rng) < pileupRate;
                pk.words.push_back(encode64bit(dc(rng), dr(rng), (uint16_t)dt(rng),
                                               (uint16_t)dq(rng), pu));
            }
        }
    }
    return packets;
}

} // namespace

int main() {
    testRoundtrip();

    HistogramDimensions dims; // 默认即单芯片 448×512
    PixelClusterConfig config;

    // 大批量随机场景：200 包 × 500 字 = 100000 事例字
    auto packets = makeScene(/*seed=*/9, 200, 500, 0.01, 0.01, 0.02);
    runAndCompare(packets, dims, config);

    // 空 bar：1 个空包
    std::vector<RawTestPacket> empty(1);
    empty[0].sid = 1;
    runAndCompare(empty, dims, config);

    // drop_pileup 关闭：Pileup 命中应保留
    config.drop_pileup = false;
    runAndCompare(packets, dims, config);

    // 4 芯片 2×2 布局：验证坐标偏移与 POS 计算（gx/gy 加偏移路径）
    HistogramDimensions dims4;
    dims4.num_chips = 4;
    dims4.cols_2d = 896;
    dims4.rows_2d = 1024;
    const int offRow[4] = {0, 0, 512, 512};
    const int offCol[4] = {0, 448, 0, 448};
    for (int c = 0; c < 4; ++c) {
        dims4.chip_offset_row[c] = offRow[c];
        dims4.chip_offset_col[c] = offCol[c];
    }
    config.drop_pileup = true;
    runAndCompare(makeScene(/*seed=*/21, 80, 400, 0.01, 0.01, 0.02, /*nChips=*/4),
                  dims4, config);

    std::printf("ALL PASS（共 %d 项断言）\n", g_checks);
    return 0;
}
