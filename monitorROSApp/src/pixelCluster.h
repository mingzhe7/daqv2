/**
 * @file pixelCluster.h
 * @brief GPU 像素聚类模块对外接口
 *
 * 模块在流水线中的位置（见《GPU聚类_整体方案与实现计划.md》§2）：
 *   dataPacker → cudaRing1D(raw) → 本模块(parse + L1~L5) → 新ring(按簇分组) → eventBuild
 *
 * 分层（同文档 §3）：
 *   L1 解析 + 过滤 + SoA 提取（本头当前覆盖）
 *   L2 计数排序按 slice 分桶
 *   L3 桶内并查集聚类
 *   L4 跨桶边界合并
 *   L5 按簇重排输出
 * 后续各层接口随实现步骤递增到本头文件。
 */
#ifndef PIXEL_CLUSTER_H
#define PIXEL_CLUSTER_H

#include <cstdint>
#include <cuda_runtime.h>

struct ParsedData;
struct BatchInfo;
struct HistogramDimensions;

/// 聚类参数（含义与默认值见计划文档 §6；由 ConfigParser 在 Step 7 接入）
struct PixelClusterConfig {
    int     d           = 1;    ///< 空间连通半径（Chebyshev 距离，像素；1 = 8 邻接）
    int     s_ticks     = 16;   ///< 时间符合窗口（ToA tick），具体值待实测
    int     minPts      = 0;    ///< 抗噪核心点阈值，0 = 关闭
    bool    drop_pileup = true; ///< L1 是否滤除 Pileup 命中
    /// 一个 slice 的宽度（ToA tick）。L4 跨桶时间换算用：
    /// 相邻桶命中的 Δt = W - toa_i + toa_j。必须 > s_ticks；
    /// 真实值随 slice 公式在 Step 2 对真实包核定（与 [风险表] 同一待定项）。
    int     slice_width_ticks = 0;
};

/**
 * @brief 聚类的紧凑输入 SoA（L1 产出，设备/统一内存指针由调用方分配）
 *
 * 各数组容量须 ≥ totalDataBlocks；有效命中数由 launch_extract_cluster_input
 * 的 validCount 给出，数组前 N_valid 项有效（顺序未定义，L2 负责排序）。
 */
struct ClusterInputSoA {
    int*      gx;      ///< 全局列 = Col + 芯片列偏移
    int*      gy;      ///< 全局行 = Row + 芯片行偏移
    uint16_t* toa;     ///< ToA（时间符合判据用）
    int32_t*  slice;   ///< 时间桶号（当前 = SID 占位，精确公式 Step 2 对真实包核定）
    int32_t*  src_idx; ///< 指回全量 ParsedData 数组的下标
};

/**
 * @brief L2 计数排序的桶结构（CSR 偏移 + 工作区，由调用方分配，统一内存）
 */
struct ClusterBuckets {
    int32_t* offsets; ///< [numSlices+1]，offsets[b]..offsets[b+1] 为桶 b 的命中区间
    int32_t* count;   ///< [numSlices] 工作区（计数）
    int32_t* cursor;  ///< [numSlices] 工作区（散射游标）
};

/**
 * @brief L5 输出重排工作区（调用方分配，统一内存）
 *
 * 数组容量约定：
 *  - root_counts  [capacity+1]：先保存每个 root 的簇大小，后复用为散射游标
 *  - root_offsets [capacity+1]：按 root 下标域的前缀和
 *  - root_flags   [capacity]：root 下标是否对应一个非空簇
 *  - root_ranks   [capacity]：root_flags 的 exclusive scan，root → 紧凑簇序号
 *
 * L5 的 cluster_offsets 输出容量须 ≥ capacity+1；最坏情况下每个 hit 一个簇。
 */
struct ClusterOutputWork {
    int32_t* root_counts;
    int32_t* root_offsets;
    int32_t* root_flags;
    int32_t* root_ranks;
};

/**
 * @brief 把芯片布局与聚类参数同步到本模块的 GPU __constant__（仿 syncDirectHistogramDims）
 *
 * 必须在首次 launch 前调用；dims/config 变更后须重新调用。
 */
void syncClusterParams(const HistogramDimensions& dims, const PixelClusterConfig& config);

/**
 * AGX Orin 统一内存流绑定协议（无 concurrentManagedAccess，与
 * eventBuild::attachBarToStream / heatmapProcessor::attachInternalToStream 同款）：
 *   1. 分配：cudaMallocManaged(&p, size, cudaMemAttachHost)
 *   2. GPU 用前：attach*ToStream(stream, ..., cudaMemAttachSingle)
 *   3. CPU 读结果前：attach*ToStream(stream, ..., cudaMemAttachHost) + cudaStreamSynchronize
 * 集成层（dispatcher）负责调用；launch_* 本身不做绑定。
 */

/// 绑定一组 SoA 缓冲到流；mode = cudaMemAttachSingle（GPU 用）或 cudaMemAttachHost（CPU 用）
bool attachClusterSoAToStream(cudaStream_t stream, const ClusterInputSoA& soa,
                              size_t capacity, unsigned int mode);

/// 绑定 L2 桶结构到流
bool attachClusterBucketsToStream(cudaStream_t stream, const ClusterBuckets& buckets,
                                  int numSlices, unsigned int mode);

/// 绑定 L5 工作区到流
bool attachClusterOutputWorkToStream(cudaStream_t stream, const ClusterOutputWork& work,
                                     size_t capacity, unsigned int mode);

/**
 * @brief L1：解析 raw bar + 有效性过滤 + SoA 提取
 *
 * 有效判据（与 heatmap filterDataKernel / eventBuilder 调试判据对齐）：
 *   raw 字非全零 且 EoC ≤ 223 且芯片内 Col∈[0,447]、Row∈[0,511]
 *   且（drop_pileup 时）Pileup == 0
 *
 * @param stream          CUDA 流（异步执行，调用方负责同步）
 * @param barData         raw bar 数据（与 eventBuild 输入同源）
 * @param d_batchInfo     批次信息（设备/统一内存）
 * @param batchCount      批次数
 * @param headSize        包头字节数（sizeof(RawPacketHeader) = 40）
 * @param totalDataBlocks 64 位事例字总数
 * @param pAllParsed      [out] 全量解析结果，容量 ≥ totalDataBlocks（含无效项，
 *                        下标与事例字全局下标一致，L5 凭 src_idx 取回）
 * @param soa             [out] 紧凑有效命中 SoA
 * @param validCount      [out] 有效命中数（设备/统一内存，launch 前会被清零）
 * @return true = kernel 启动成功
 */
bool launch_extract_cluster_input(
    cudaStream_t stream,
    const char* barData,
    const BatchInfo* d_batchInfo,
    int batchCount,
    int headSize,
    unsigned int totalDataBlocks,
    ParsedData* pAllParsed,
    ClusterInputSoA soa,
    unsigned int* validCount);

/**
 * @brief L2：按 slice 号计数排序分桶（三 kernel：计数 → 前缀和 → 散射）
 *
 * 输入命中（顺序任意、时间乱序）被重排为按 slice 非降序的紧凑数组，
 * 桶间时间有序；桶内顺序未定义（L3 不依赖桶内顺序）。
 * 越界 slice（<0 或 ≥numSlices）被钳制到边界桶——正常数据不应出现，
 * 该行为仅为防御（slice 公式核定后由 L1 保证范围）。
 *
 * @param stream    CUDA 流（与 L1 同流则自动串联，无需主机同步）
 * @param in        L1 产出的紧凑 SoA（只读）
 * @param nValid    有效命中数（设备/统一内存指针，L1 的 validCount）
 * @param capacity  in/sorted 数组容量上界（用于网格规模，≥ *nValid）
 * @param numSlices 时间桶总数（一个 T0 约 8000）
 * @param sorted    [out] 重排后的 SoA（与 in 不得重叠）
 * @param buckets   [out] CSR 偏移与工作区
 * @return true = kernel 全部启动成功
 */
bool launch_bucket_sort_by_slice(
    cudaStream_t stream,
    ClusterInputSoA in,
    const unsigned int* nValid,
    unsigned int capacity,
    int numSlices,
    ClusterInputSoA sorted,
    ClusterBuckets buckets);

/**
 * @brief L3：桶内并查集聚类（一 block 一桶）
 *
 * 对每个 slice 桶内的命中做 Chebyshev 距离 ≤ d 且 |ΔToA| ≤ s 的连通合并：
 *  - labels[k] 初始 = k（k 为 sorted 数组下标，全局唯一，跨桶不撞号）
 *  - 合并仅经 atomicMin 把大根挂到小根（单调下钩，无 ABA、无收敛回环）；
 *    union 阶段不做路径压缩，根查找为只读游走，写竞争为零
 *  - 桶命中 ≤ 1024 时 gx/gy/toa 载入 shared memory；超出走全局内存 fallback
 *  - 本层不跨桶（halo 由 L4 负责）；ΔToA 不处理 16-bit 回绕
 *    （slice 公式核定后由桶边界语义保证，见计划文档风险表）
 *
 * 桶内当前为全对比较 O(cnt²)（典型桶仅十到百级命中）；若 Nsight 实测 L3
 * 成为瓶颈，再升级为计划文档的 cell-list 空间索引（Step 7 调优钩子）。
 *
 * @param labels [out] 并查集标签数组，容量 ≥ capacity；调用后未扁平化
 */
bool launch_cluster_within_buckets(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    int numSlices,
    ClusterBuckets buckets,
    int32_t* labels);

/**
 * @brief L4：跨桶边界合并（halo 接缝 union）
 *
 * 对每对相邻桶 (b, b+1)：桶 b 中 toa ≥ W-s 的尾部命中与桶 b+1 中 toa ≤ s
 * 的头部命中做同一判据的 union（Δt = W - toa_i + toa_j ≤ s 且 Chebyshev ≤ d）。
 * 须在 L3 之后、flatten 之前调用；要求 config.slice_width_ticks > s_ticks
 * 且已经 syncClusterParams 同步，否则返回 false。
 * 单中子事件 < 1 slice 的物理假设下，簇最多跨 2 个相邻 slice，仅相邻桶接缝即可。
 */
bool launch_merge_bucket_boundaries(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    int numSlices,
    ClusterBuckets buckets,
    int32_t* labels);

/**
 * @brief 把标签扁平化为根标号（labels[k] = 所在簇的最小 sorted 下标）
 *
 * 在所有 union（L3 桶内 + L4 跨桶）完成后调用一次；与 union 不并发。
 */
bool launch_flatten_labels(
    cudaStream_t stream,
    const unsigned int* nValid,
    unsigned int capacity,
    int32_t* labels);

/**
 * @brief L5：按 cluster root 重排输出，并生成紧凑 cluster_offsets
 *
 * 前置条件：
 *  - labels 已由 launch_flatten_labels 扁平化，labels[k] 是 sorted 下标域内的 root；
 *  - sorted.src_idx[k] 指向 pAllParsed 中的完整 ParsedData；
 *  - clusteredOutput 容量 ≥ capacity；
 *  - clusterOffsets 容量 ≥ capacity+1；
 *  - nClusters 是单个 int32_t 输出；
 *  - work 按 ClusterOutputWork 注释分配。
 *
 * 输出：
 *  - clusteredOutput[clusterOffsets[c] .. clusterOffsets[c+1]) 属于同一簇；
 *  - *nClusters 为非空簇数量；
 *  - clusterOffsets[0] = 0，clusterOffsets[*nClusters] = *nValid。
 *
 * 当前 scan 为单 block 分块实现，优先保证 Step 5 正确性；若 L5 在真实数据上成为
 * 瓶颈，Step 7 可替换为 CUB/多级 scan，不改变本接口。
 */
bool launch_emit_cluster_output(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    const int32_t* labels,
    const ParsedData* pAllParsed,
    ParsedData* clusteredOutput,
    int32_t* clusterOffsets,
    int32_t* nClusters,
    ClusterOutputWork work);

/**
 * @brief L5：直接写 cudaRing bar.data / bar.aux 的便捷入口
 *
 * ringData 指向新 cudaRing 的 data bar，ringAux 指向同一 bar 的 aux 区。
 * 输出布局固定为：
 *  - ringData[0 .. *nValid) = 按簇连续重排的 ParsedData
 *  - ringAux[0] = nClusters
 *  - ringAux[1 .. nClusters+1] = cluster_offsets[0 .. nClusters]
 *
 * ringAuxCapacityInts 是 aux 区可容纳的 int 数量；为保证最坏情况（每个 hit 一个簇）
 * 不越界，当前要求 ringAuxCapacityInts >= capacity + 2。
 */
bool launch_emit_cluster_ring_output(
    cudaStream_t stream,
    ClusterInputSoA sorted,
    const unsigned int* nValid,
    unsigned int capacity,
    const int32_t* labels,
    const ParsedData* pAllParsed,
    ParsedData* ringData,
    int32_t* ringAux,
    unsigned int ringAuxCapacityInts,
    ClusterOutputWork work);

#endif // PIXEL_CLUSTER_H
