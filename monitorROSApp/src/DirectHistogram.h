#ifndef DIRECT_HISTOGRAM_H
#define DIRECT_HISTOGRAM_H

#include <cuda_runtime.h>
#include "shared_field_defs.h"
#include "VisualizationTypes.h"

struct HistogramDimensions;

/**
 * @brief 基于 warp-merge + 直接 atomicAdd 的稠密直方图聚合器
 *
 * 替代 GlobalGpuHashTable 的 aggregate+scatter 两阶段流程。
 * 利用 __match_any_sync 在 warp 内合并相同 bin，每 warp 仅发一次
 * atomicAdd 到最终 histogram，跳过 16M 槽中间表。
 *
 * 无内部工作缓冲：allocate/free/attach* 均为空，对外保持与
 * GlobalGpuHashTable 一致的生命周期接口，便于 heatmapProcessor 切换。
 */
class DirectHistogram {
public:
    DirectHistogram() = default;
    ~DirectHistogram() = default;

    DirectHistogram(const DirectHistogram&) = delete;
    DirectHistogram& operator=(const DirectHistogram&) = delete;

    void allocate() {}
    void free() {}
    void clear(cudaStream_t) {}

    /**
     * @brief 一次性完成：清零目标 histogram + warp-merge + 直接 atomicAdd
     *
     * 调用者传入 1D/2D/3D 三个 histogram 指针和当前 mode，
     * 内部只会读写当前 mode 对应的那一个。
     */
    void aggregate(const ParsedData* pData, int num_elements,
                   const bool* valid_flags,
                   FieldID x_field, FieldID y_field, FieldID z_field,
                   VisualizationMode mode, cudaStream_t stream,
                   int* hist1d, int* hist2d, int* hist3d,
                   size_t hist_size_bytes);

    bool attachToStream(cudaStream_t, unsigned int = cudaMemAttachSingle) { return true; }
    bool attachToHost(cudaStream_t) { return true; }

private:
    static constexpr int THREADS_PER_BLOCK = 256;
};

/**
 * @brief 将 HistogramDimensions 同步到 DirectHistogram 专用的 __constant__ 内存
 * 需在每次 config 变更后调用（与 syncHistogramDimensionsToGpu 并列调用即可）
 */
void syncDirectHistogramDims(const HistogramDimensions& dims);

#endif // DIRECT_HISTOGRAM_H
