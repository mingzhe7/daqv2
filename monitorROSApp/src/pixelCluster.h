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
 * @brief 把芯片布局与聚类参数同步到本模块的 GPU __constant__（仿 syncDirectHistogramDims）
 *
 * 必须在首次 launch 前调用；dims/config 变更后须重新调用。
 */
void syncClusterParams(const HistogramDimensions& dims, const PixelClusterConfig& config);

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

#endif // PIXEL_CLUSTER_H
