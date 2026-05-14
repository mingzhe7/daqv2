/**
 * @file benchmark_header_access.cu
 * @brief Warp包头访问优化 vs 基础全局内存访问 性能对比 Benchmark
 *
 * 测试目标：
 *   对比 processBarDataGridStrideKernel（基础版）与
 *   processBarDataWarpOptKernel（Warp共享内存优化版）在不同
 *   "每包事例数"（events_per_batch）场景下的吞吐量与延迟差异。
 *
 * 核心优化原理：
 *   基础版中，同一 Batch 内的多个线程（在 Warp 内连续分布时）
 *   会对全局内存中同一地址（包头）发起重复读取。
 *   Warp 优化版通过共享内存缓存，将这些重复的全局内存事务合并为
 *   一次协作加载，理论上可将包头访问带宽压力降低至 1/min(32, EPB)。
 *
 * 编译方式（在 Jetson AGX Orin 上）：
 *   nvcc -O3 -arch=sm_87 benchmark_header_access.cu -o bench_header
 *
 * 运行：
 *   ./bench_header
 */

#include <cuda_runtime.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cassert>
#include <vector>
#include <cmath>

// ============================================================================
// 数据结构定义（与正式代码保持一致）
// ============================================================================

struct ParsedData {
    uint64_t T0;
    uint64_t T0_sync;
    uint64_t PID;
    uint16_t SID;
    uint8_t  FEB_ID;
    bool     Top;
    uint8_t  EoC;
    uint8_t  SPGroup;
    uint8_t  SPixel;
    uint8_t  Pixel;
    uint16_t ToA;
    uint8_t  ufToA_start;
    uint8_t  ufToA_stop;
    uint8_t  fToA_rise;
    uint8_t  fToA_fall;
    uint16_t ToT;
    bool     Pileup;
    int      Col;
    int      Row;
    int      POS;
    int      TOF;
};

struct __attribute__((packed)) RawPacketHeader {
    uint64_t magic_word;
    uint64_t t0;
    uint64_t t0_sync;
    uint64_t pid_sid_feb_word;
    uint64_t payload_size_bytes;
};
static_assert(sizeof(RawPacketHeader) == 40, "包头必须为40字节");

struct BatchInfo {
    unsigned int cumulativeDataBlocks;
    unsigned int batchStartOffset;
};

// Warp优化版共享内存缓存结构
struct WarpHeaderCache {
    uint64_t t0;
    uint64_t t0_sync;
    uint64_t pid;
    uint16_t sid;
    uint8_t  feb_id;
};
#define MAX_CACHED_BATCHES 8

// ============================================================================
// 设备端公用函数
// ============================================================================

__host__ __device__ ParsedData parse64bit(uint64_t data) {
    ParsedData pd;
    pd.Top          = (data >> 63) & 0x1;
    pd.EoC          = (data >> 55) & 0xFF;
    pd.SPGroup      = (data >> 51) & 0xF;
    pd.SPixel       = (data >> 49) & 0x3;
    pd.Pixel        = (data >> 46) & 0x1F;
    pd.ToA          = (data >> 30) & 0xFFFF;
    pd.ufToA_start  = (data >> 26) & 0xF;
    pd.ufToA_stop   = (data >> 22) & 0xF;
    pd.fToA_rise    = (data >> 17) & 0x1F;
    pd.fToA_fall    = (data >> 12) & 0x1F;
    pd.ToT          = (data >> 1)  & 0x7FF;
    pd.Pileup       = data & 0x1;
    int Eoc = pd.EoC, Sp = pd.SPGroup, Pix = pd.Pixel;
    if (pd.Top) { Eoc = 223 - pd.EoC; Sp = 15 - pd.SPGroup; Pix = 31 - pd.Pixel; }
    pd.Col = 2 * Eoc + (int)((Pix % 8) / 4);
    pd.Row = Pix % 4 + (int)(Pix / 8) * 4 + Sp * 16 + pd.Top * 256;
    return pd;
}

__device__ int find_batch_idx_binary_search(
    const BatchInfo* batchInfo, int batchCount, unsigned int globalIdx)
{
    int low = 0, high = batchCount - 1, result = 0;
    while (low <= high) {
        int mid = low + (high - low) / 2;
        if (batchInfo[mid].cumulativeDataBlocks <= globalIdx) { result = mid; low = mid + 1; }
        else high = mid - 1;
    }
    return result;
}

// ============================================================================
// Kernel 1：基础版（全局内存直接读包头）
// ============================================================================

__global__ void kernel_baseline(
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData)
{
    const int NUM_COLUMNS = 512;
    unsigned int i = blockIdx.x * blockDim.x + threadIdx.x;
    unsigned int stride = gridDim.x * blockDim.x;

    for (; i < totalDataBlocks; i += stride) {
        int targetBatchIdx = find_batch_idx_binary_search(batchInfo, batchCount, i);
        const BatchInfo targetBatch = batchInfo[targetBatchIdx];

        // 每个线程独立从全局内存读包头（关键：同Batch的多个线程重复读同一地址）
        const RawPacketHeader* pHeader =
            (const RawPacketHeader*)(barData + targetBatch.batchStartOffset);
        uint64_t t0          = pHeader->t0;
        uint64_t t0_sync     = pHeader->t0_sync;
        uint64_t pid_sid_word = pHeader->pid_sid_feb_word;
        uint64_t pid = pid_sid_word >> 16;
        uint16_t sid = (pid_sid_word & 0xFFFF) >> 7;
        uint8_t  feb = (pid_sid_word & 0x7F) >> 2;

        unsigned int indexInBatch = i - targetBatch.cumulativeDataBlocks;
        unsigned int dataOffset = targetBatch.batchStartOffset + headSize + indexInBatch * 8;
        uint64_t raw = *(uint64_t*)(barData + dataOffset);
        ParsedData result = parse64bit(raw);

        result.T0     = t0;
        result.T0_sync = t0_sync;
        result.PID    = pid;
        result.SID    = sid;
        result.FEB_ID = feb;
        result.TOF    = (uint16_t)result.ToA - (uint16_t)(t0_sync & 0xFFFF);
        result.POS    = result.Row * NUM_COLUMNS + result.Col;
        pParsedData[i] = result;
    }
}

// ============================================================================
// Kernel 2：Warp共享内存优化版
// ============================================================================

__device__ void collect_unique_batches(
    int my_batch, int lane_id, int* unique_batches, int* unique_count)
{
    if (lane_id == 0) *unique_count = 0;
    __syncwarp();
    for (int chk = 0; chk < 32; chk++) {
        if (lane_id == chk) {
            bool exists = false;
            int cnt = *unique_count;
            for (int i = 0; i < cnt; i++)
                if (unique_batches[i] == my_batch) { exists = true; break; }
            if (!exists) { unique_batches[cnt] = my_batch; *unique_count = cnt + 1; }
        }
        __syncwarp();
    }
}

__global__ void kernel_warp_opt(
    char* barData,
    const BatchInfo* batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pParsedData)
{
    const int NUM_COLUMNS = 512;
    const int WARP_SIZE = 32;
    unsigned int tid    = blockIdx.x * blockDim.x + threadIdx.x;
    unsigned int stride = gridDim.x * blockDim.x;
    int lane_id = threadIdx.x % WARP_SIZE;
    int warp_id = threadIdx.x / WARP_SIZE;

    __shared__ WarpHeaderCache warp_cache[8][MAX_CACHED_BATCHES];
    __shared__ int cached_batch_ids[8][MAX_CACHED_BATCHES];
    __shared__ int num_cached[8];
    __shared__ int unique_list[8][32];
    __shared__ int unique_cnt[8];

    for (unsigned int i = tid; i < totalDataBlocks; i += stride) {
        int my_batch = find_batch_idx_binary_search(batchInfo, batchCount, i);

        // Warp协作收集unique batch列表
        collect_unique_batches(my_batch, lane_id, unique_list[warp_id], &unique_cnt[warp_id]);

        int n_load = min(unique_cnt[warp_id], MAX_CACHED_BATCHES);

        // 前n_load个线程各加载一个batch包头到共享内存
        if (lane_id < n_load) {
            int b = unique_list[warp_id][lane_id];
            const RawPacketHeader* ph =
                (const RawPacketHeader*)(barData + batchInfo[b].batchStartOffset);
            warp_cache[warp_id][lane_id].t0     = ph->t0;
            warp_cache[warp_id][lane_id].t0_sync = ph->t0_sync;
            uint64_t w = ph->pid_sid_feb_word;
            warp_cache[warp_id][lane_id].pid    = w >> 16;
            warp_cache[warp_id][lane_id].sid    = (w & 0xFFFF) >> 7;
            warp_cache[warp_id][lane_id].feb_id = (w & 0x7F) >> 2;
            cached_batch_ids[warp_id][lane_id]  = b;
        }
        if (lane_id == 0) num_cached[warp_id] = n_load;
        __syncwarp();

        // 查共享内存缓存获取包头
        uint64_t t0 = 0, t0_sync = 0, pid = 0;
        uint16_t sid = 0; uint8_t feb = 0;
        bool found = false;
        for (int c = 0; c < num_cached[warp_id]; c++) {
            if (cached_batch_ids[warp_id][c] == my_batch) {
                t0     = warp_cache[warp_id][c].t0;
                t0_sync = warp_cache[warp_id][c].t0_sync;
                pid    = warp_cache[warp_id][c].pid;
                sid    = warp_cache[warp_id][c].sid;
                feb    = warp_cache[warp_id][c].feb_id;
                found  = true; break;
            }
        }
        if (!found) {  // fallback：极少触发（batch数 > MAX_CACHED_BATCHES 时）
            const RawPacketHeader* ph =
                (const RawPacketHeader*)(barData + batchInfo[my_batch].batchStartOffset);
            t0     = ph->t0;
            t0_sync = ph->t0_sync;
            uint64_t w = ph->pid_sid_feb_word;
            pid = w >> 16; sid = (w & 0xFFFF) >> 7; feb = (w & 0x7F) >> 2;
        }

        const BatchInfo tb = batchInfo[my_batch];
        unsigned int idx_in_batch = i - tb.cumulativeDataBlocks;
        unsigned int dataOffset = tb.batchStartOffset + headSize + idx_in_batch * 8;
        uint64_t raw = *(uint64_t*)(barData + dataOffset);
        ParsedData result = parse64bit(raw);

        result.T0     = t0;
        result.T0_sync = t0_sync;
        result.PID    = pid;
        result.SID    = sid;
        result.FEB_ID = feb;
        result.TOF    = (uint16_t)result.ToA - (uint16_t)(t0_sync & 0xFFFF);
        result.POS    = result.Row * NUM_COLUMNS + result.Col;
        pParsedData[i] = result;
    }
}

// ============================================================================
// 测试数据合成工具
// ============================================================================

/**
 * @brief 在统一内存中合成 TPX4 格式数据
 *
 * 内存布局（每个 batch）：
 *   [RawPacketHeader 40B][事例数据 events_per_batch × 8B]
 *
 * @param batch_count      批次数量
 * @param events_per_batch 每批次事例数
 * @param out_bar_data     输出：合成的 BAR 数据指针（统一内存）
 * @param out_batch_info   输出：BatchInfo 数组指针（统一内存）
 * @param out_total_events 输出：总事例数
 * @param out_bar_size     输出：BAR 数据总字节数
 */
static void synthesize_tpx4_data(
    int batch_count, int events_per_batch,
    char** out_bar_data, BatchInfo** out_batch_info,
    unsigned int* out_total_events, size_t* out_bar_size)
{
    const int HEAD_SIZE = (int)sizeof(RawPacketHeader);  // 40 字节
    const int EVENT_SIZE = 8;                             // 每事例 8 字节

    // 每个 batch 占用的字节数（8字节对齐）
    size_t batch_bytes = (size_t)(HEAD_SIZE + events_per_batch * EVENT_SIZE);
    batch_bytes = (batch_bytes + 7) & ~(size_t)7;

    size_t bar_size = (size_t)batch_count * batch_bytes;

    // 分配统一内存
    char* bar_data = nullptr;
    BatchInfo* batch_info = nullptr;
    cudaMallocManaged(&bar_data,    bar_size);
    cudaMallocManaged(&batch_info,  (size_t)batch_count * sizeof(BatchInfo));
    memset(bar_data, 0, bar_size);

    unsigned int cumulative = 0;
    for (int b = 0; b < batch_count; b++) {
        size_t offset = (size_t)b * batch_bytes;

        // 填写包头（使用批次索引作为区分标志）
        RawPacketHeader* hdr = (RawPacketHeader*)(bar_data + offset);
        hdr->magic_word    = 0xa0a0a0a0b0b0b0b0ULL;
        hdr->t0            = (uint64_t)(b * 1000);
        hdr->t0_sync       = (uint64_t)(b * 1000 + 100);
        hdr->pid_sid_feb_word = ((uint64_t)b << 16) | (((uint64_t)b & 0x1FF) << 7) | 0x4;
        hdr->payload_size_bytes = (uint64_t)events_per_batch * (uint64_t)EVENT_SIZE;

        // 填写事例数据（非零值确保 parse64bit 有实际工作量）
        uint64_t* events = (uint64_t*)(bar_data + offset + HEAD_SIZE);
        for (int e = 0; e < events_per_batch; e++) {
            // 伪造一个合法的 TPX4 64位字（Top=0, EoC=10, Pixel=5, ToA=200, ToT=50）
            events[e] = ((uint64_t)0   << 63)   // Top
                      | ((uint64_t)10  << 55)   // EoC
                      | ((uint64_t)3   << 51)   // SPGroup
                      | ((uint64_t)1   << 49)   // SPixel
                      | ((uint64_t)5   << 46)   // Pixel
                      | ((uint64_t)200 << 30)   // ToA
                      | ((uint64_t)2   << 26)   // ufToA_start
                      | ((uint64_t)3   << 22)   // ufToA_stop
                      | ((uint64_t)4   << 17)   // fToA_rise
                      | ((uint64_t)5   << 12)   // fToA_fall
                      | ((uint64_t)50  << 1)    // ToT
                      | (uint64_t)0;            // Pileup
        }

        batch_info[b].cumulativeDataBlocks = cumulative;
        batch_info[b].batchStartOffset     = (unsigned int)offset;
        cumulative += (unsigned int)events_per_batch;
    }

    *out_bar_data     = bar_data;
    *out_batch_info   = batch_info;
    *out_total_events = cumulative;
    *out_bar_size     = bar_size;
}

// ============================================================================
// 单次 Benchmark 运行函数
// ============================================================================

struct BenchResult {
    double avg_ms;   // 平均执行时间（毫秒）
    double min_ms;   // 最短执行时间（毫秒）
    double std_ms;   // 标准差（毫秒）
    double throughput_Gevents_s;  // 吞吐量（10^9 事例/秒）
};

static BenchResult run_bench(
    void (*kernel_launcher)(char*, BatchInfo*, int, int, unsigned int,
                            ParsedData*, cudaStream_t),
    char* bar_data, BatchInfo* batch_info, int batch_count,
    unsigned int total_events, ParsedData* output,
    int warmup_iters, int bench_iters)
{
    cudaStream_t stream;
    cudaStreamCreate(&stream);

    cudaEvent_t ev_start, ev_stop;
    cudaEventCreate(&ev_start);
    cudaEventCreate(&ev_stop);

    // 预热：消除首次运行的 JIT 编译和内存映射开销
    for (int i = 0; i < warmup_iters; i++) {
        kernel_launcher(bar_data, batch_info, batch_count, (int)sizeof(RawPacketHeader),
                        total_events, output, stream);
        cudaStreamSynchronize(stream);
    }

    // 正式计时
    std::vector<float> times(bench_iters);
    for (int i = 0; i < bench_iters; i++) {
        cudaEventRecord(ev_start, stream);
        kernel_launcher(bar_data, batch_info, batch_count, (int)sizeof(RawPacketHeader),
                        total_events, output, stream);
        cudaEventRecord(ev_stop, stream);
        cudaStreamSynchronize(stream);
        cudaEventElapsedTime(&times[i], ev_start, ev_stop);
    }

    // 统计
    double sum = 0, sum_sq = 0, mn = times[0];
    for (float t : times) {
        sum += t; sum_sq += (double)t * t;
        if (t < mn) mn = t;
    }
    double avg = sum / bench_iters;
    double std = sqrt(sum_sq / bench_iters - avg * avg);

    cudaEventDestroy(ev_start);
    cudaEventDestroy(ev_stop);
    cudaStreamDestroy(stream);

    BenchResult r;
    r.avg_ms  = avg;
    r.min_ms  = mn;
    r.std_ms  = std;
    r.throughput_Gevents_s = (double)total_events / (avg * 1e-3) / 1e9;
    return r;
}

// ============================================================================
// Kernel 启动适配器（统一签名供 run_bench 调用）
// ============================================================================

static void launch_baseline(
    char* bar, BatchInfo* bi, int bc, int hs, unsigned int total,
    ParsedData* out, cudaStream_t s)
{
    BatchInfo* d_bi;
    cudaMalloc(&d_bi, (size_t)bc * sizeof(BatchInfo));
    cudaMemcpyAsync(d_bi, bi, (size_t)bc * sizeof(BatchInfo), cudaMemcpyHostToDevice, s);
    kernel_baseline<<<256, 256, 0, s>>>(bar, d_bi, bc, hs, total, out);
    cudaStreamSynchronize(s);
    cudaFree(d_bi);
}

static void launch_warp_opt(
    char* bar, BatchInfo* bi, int bc, int hs, unsigned int total,
    ParsedData* out, cudaStream_t s)
{
    BatchInfo* d_bi;
    cudaMalloc(&d_bi, (size_t)bc * sizeof(BatchInfo));
    cudaMemcpyAsync(d_bi, bi, (size_t)bc * sizeof(BatchInfo), cudaMemcpyHostToDevice, s);
    kernel_warp_opt<<<256, 256, 0, s>>>(bar, d_bi, bc, hs, total, out);
    cudaStreamSynchronize(s);
    cudaFree(d_bi);
}

// ============================================================================
// 正确性验证
// ============================================================================

static bool verify_results(
    const ParsedData* base_out, const ParsedData* warp_out, unsigned int n)
{
    for (unsigned int i = 0; i < n; i++) {
        if (base_out[i].T0    != warp_out[i].T0    ||
            base_out[i].T0_sync != warp_out[i].T0_sync ||
            base_out[i].PID   != warp_out[i].PID   ||
            base_out[i].TOF   != warp_out[i].TOF   ||
            base_out[i].POS   != warp_out[i].POS) {
            printf("[错误] 第 %u 个事例输出不一致！\n", i);
            printf("  基础版: T0=%lu, T0_sync=%lu, PID=%lu, TOF=%d, POS=%d\n",
                   base_out[i].T0, base_out[i].T0_sync, base_out[i].PID,
                   base_out[i].TOF, base_out[i].POS);
            printf("  优化版: T0=%lu, T0_sync=%lu, PID=%lu, TOF=%d, POS=%d\n",
                   warp_out[i].T0, warp_out[i].T0_sync, warp_out[i].PID,
                   warp_out[i].TOF, warp_out[i].POS);
            return false;
        }
    }
    return true;
}

// ============================================================================
// 主函数
// ============================================================================

int main()
{
    // 打印设备信息
    cudaDeviceProp prop;
    cudaGetDeviceProperties(&prop, 0);
    printf("============================================================\n");
    printf("设备: %s (SM %d.%d, 共享内存/Block: %zu KB)\n",
           prop.name, prop.major, prop.minor,
           prop.sharedMemPerBlock / 1024);
    printf("============================================================\n\n");

    // -----------------------------------------------------------------------
    // 测试参数定义
    //   events_per_batch 决定 Warp 内线程落在同一 Batch 的概率：
    //   - EPB >> 32：Warp 内几乎所有线程同 Batch → 共享内存命中率接近100%
    //   - EPB ~  32：平均约 1 个 Warp 正好跨 1 个 Batch → 中等收益
    //   - EPB <<  1：每线程各自不同 Batch → 共享内存无收益
    // -----------------------------------------------------------------------
    const int BATCH_COUNT  = 200;     // 固定批次数（对应一个 Bar 中的包数）
    const int WARMUP       = 5;
    const int BENCH_ITERS  = 50;

    // 待测的 events_per_batch 参数点
    int epb_list[] = {8, 32, 128, 512, 2048};
    int n_cases = (int)(sizeof(epb_list) / sizeof(epb_list[0]));

    printf("%-12s %-10s %-14s %-14s %-14s %-14s %-10s\n",
           "EPB", "总事例数",
           "基础版avg(ms)", "优化版avg(ms)",
           "基础版min(ms)", "优化版min(ms)",
           "加速比");
    printf("------------------------------------------------------------------------"
           "-------------------\n");

    for (int ci = 0; ci < n_cases; ci++) {
        int epb = epb_list[ci];

        // 合成测试数据
        char*      bar_data    = nullptr;
        BatchInfo* batch_info  = nullptr;
        unsigned int total_events = 0;
        size_t bar_size = 0;
        synthesize_tpx4_data(BATCH_COUNT, epb,
                             &bar_data, &batch_info, &total_events, &bar_size);

        // 分配输出缓冲（统一内存，避免额外拷贝开销干扰计时）
        ParsedData* out_base = nullptr;
        ParsedData* out_warp = nullptr;
        cudaMallocManaged(&out_base, (size_t)total_events * sizeof(ParsedData));
        cudaMallocManaged(&out_warp, (size_t)total_events * sizeof(ParsedData));

        // 正确性验证（仅在第一轮运行一次）
        {
            cudaStream_t s; cudaStreamCreate(&s);
            launch_baseline(bar_data, batch_info, BATCH_COUNT,
                            (int)sizeof(RawPacketHeader), total_events, out_base, s);
            launch_warp_opt(bar_data, batch_info, BATCH_COUNT,
                            (int)sizeof(RawPacketHeader), total_events, out_warp, s);
            cudaStreamSynchronize(s);
            cudaStreamDestroy(s);
            if (!verify_results(out_base, out_warp, total_events)) {
                printf("[EPB=%d] 正确性验证失败，跳过性能测试\n", epb);
                goto cleanup;
            }
        }

        {
            BenchResult r_base = run_bench(launch_baseline, bar_data, batch_info,
                                           BATCH_COUNT, total_events, out_base,
                                           WARMUP, BENCH_ITERS);
            BenchResult r_warp = run_bench(launch_warp_opt, bar_data, batch_info,
                                           BATCH_COUNT, total_events, out_warp,
                                           WARMUP, BENCH_ITERS);

            double speedup = r_base.avg_ms / r_warp.avg_ms;
            printf("%-12d %-10u %-14.3f %-14.3f %-14.3f %-14.3f %-10.2fx\n",
                   epb, total_events,
                   r_base.avg_ms, r_warp.avg_ms,
                   r_base.min_ms, r_warp.min_ms,
                   speedup);
        }

    cleanup:
        cudaFree(bar_data);
        cudaFree(batch_info);
        cudaFree(out_base);
        cudaFree(out_warp);
    }

    printf("\n");
    printf("说明：EPB = events_per_batch（每包事例数）\n");
    printf("      EPB 越大，Warp内同Batch线程越多，共享内存命中率越高，加速比越显著\n");

    return 0;
}
