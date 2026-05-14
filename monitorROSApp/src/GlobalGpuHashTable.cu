#include "GlobalGpuHashTable.h"
#include "heatmapProcessor.h" // HistogramDimensions 结构体 + syncHistogramDimensionsToGpu 声明
#include "GpuDataUtils.hpp"
#include <iostream>
#include <stdexcept>

// =========================================================================
// 直方图维度（GPU __constant__ 内存）
// 运行时通过 syncHistogramDimensionsToGpu() 从 config.json 的配置写入，
// 不再需要与 heatmapProcessor.h 手动同步。
// =========================================================================
__constant__ int HISTOGRAM_BINS_1D  = 4096;
__constant__ int HISTOGRAM_COLS_2D  = 450;
__constant__ int HISTOGRAM_ROWS_2D  = 512;
__constant__ int HISTOGRAM_COLS_3D  = 128;
__constant__ int HISTOGRAM_ROWS_3D  = 128;
__constant__ int HISTOGRAM_DEPTH_3D = 64;

// 芯片偏移常量（每个 TPX4_ID 对应的行/列全局偏移）
__constant__ int CHIP_OFFSET_ROW[MAX_CHIPS] = {0};
__constant__ int CHIP_OFFSET_COL[MAX_CHIPS] = {0};
__constant__ int NUM_CHIPS = 1;

// 从 CPU 端将维度配置和芯片偏移写入 GPU __constant__ 内存
void syncHistogramDimensionsToGpu(const HistogramDimensions& dims) {
    cudaMemcpyToSymbol(HISTOGRAM_BINS_1D,  &dims.bins_1d,  sizeof(int));
    cudaMemcpyToSymbol(HISTOGRAM_COLS_2D,  &dims.cols_2d,  sizeof(int));
    cudaMemcpyToSymbol(HISTOGRAM_ROWS_2D,  &dims.rows_2d,  sizeof(int));
    cudaMemcpyToSymbol(HISTOGRAM_COLS_3D,  &dims.cols_3d,  sizeof(int));
    cudaMemcpyToSymbol(HISTOGRAM_ROWS_3D,  &dims.rows_3d,  sizeof(int));
    cudaMemcpyToSymbol(HISTOGRAM_DEPTH_3D, &dims.depth_3d, sizeof(int));
    cudaMemcpyToSymbol(CHIP_OFFSET_ROW, dims.chip_offset_row, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(CHIP_OFFSET_COL, dims.chip_offset_col, sizeof(int) * MAX_CHIPS);
    cudaMemcpyToSymbol(NUM_CHIPS, &dims.num_chips, sizeof(int));
    cudaDeviceSynchronize();
    std::cout << "[syncHistogramDimensionsToGpu] GPU维度已更新: "
              << "1D=" << dims.bins_1d
              << ", 2D=" << dims.rows_2d << "x" << dims.cols_2d
              << " (芯片=" << dims.num_chips << ", 单芯片=" << dims.chip_rows << "x" << dims.chip_cols << ")"
              << ", 3D=" << dims.rows_3d << "x" << dims.cols_3d << "x" << dims.depth_3d
              << std::endl;
}

// 混合散列：将key与event_idx混合，生成整表范围内的起始探测位置
// 同一key的不同线程因event_idx不同而散布到不同位置，自然打散热点
__device__ inline unsigned int mixHash(unsigned long long key, unsigned int event_idx) {
    unsigned int mixed = static_cast<unsigned int>(key) ^
                         static_cast<unsigned int>(key >> 32) ^
                         (event_idx * 0x9E3779B9u);
    return mixed;
}

// =========================================================================
// GlobalGpuHashTable 内部使用的 CUDA 核函数
// =========================================================================

/**
 * @brief 核函数: 初始化/清空全局哈希表的键数组
 */
__global__ void clearGlobalHashTableKernel(unsigned long long* keys, int size, unsigned long long empty_key) {
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < size) {
        keys[i] = empty_key;
    }
}

/**
 * @brief 核函数: (阶段一) Warp 级局部聚合 + 单表多散列
 *
 * 优化：同一 warp 内 key 相同的线程用 __match_any_sync 找出来，
 * 只由 leader 做一次 atomicCAS + atomicAdd(count)，
 * 大幅减少 atomic 冲突（尤其对热点像素，32 倍 atomic 压力降为 1 倍）。
 */
__global__ void aggregateToGlobalHashTableKernel(const ParsedData* pData, int num_elements,
                                                 bool* valid_flags,
                                                 FieldID x_field, FieldID y_field, FieldID z_field,
                                                 VisualizationMode mode,
                                                 unsigned long long* hash_keys, int* hash_values,
                                                 int table_size, int max_probe,
                                                 unsigned long long empty_key)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    int lane = threadIdx.x & 31;

    bool valid = (i < num_elements) && valid_flags[i];

    // 无效线程 key 设为 empty_key（作为 invalid 标记，warp 内不会与有效 key 匹配）
    unsigned long long key = empty_key;

    if (valid) {
        const ParsedData& pd = pData[i];
        int x = static_cast<int>(GpuDataUtils::getFieldValue(pd, x_field));
        if (mode == VisualizationMode::D1) {
            key = static_cast<unsigned long long>(x);
        } else {
            int y = static_cast<int>(GpuDataUtils::getFieldValue(pd, y_field));

            // 多芯片拼图：根据 TPX4_ID 将局部坐标映射到全局坐标
            if (NUM_CHIPS > 1) {
                int chip_id = pd.TPX4_ID;
                if (chip_id >= 0 && chip_id < NUM_CHIPS) {
                    if (x_field == FIELD_Col) x += CHIP_OFFSET_COL[chip_id];
                    if (x_field == FIELD_Row) x += CHIP_OFFSET_ROW[chip_id];
                    if (y_field == FIELD_Col) y += CHIP_OFFSET_COL[chip_id];
                    if (y_field == FIELD_Row) y += CHIP_OFFSET_ROW[chip_id];
                }
            }

            if (mode == VisualizationMode::D2) {
                key = GpuDataUtils::pack_key_2d(x, y);
            } else { // D3
                int z = static_cast<int>(GpuDataUtils::getFieldValue(pd, z_field));
                key = GpuDataUtils::pack_key_3d(x, y, z);
            }
        }
    }

    // Warp 级同步匹配：必须所有 32 lane 都执行，不能提前 return
    unsigned int match_mask = __match_any_sync(0xFFFFFFFFu, key);

    // 无效线程到此为止（不参与 atomic 插入）
    if (!valid) return;

    int count  = __popc(match_mask);
    int leader = __ffs(match_mask) - 1;

    // 只由 warp 内该 key 组的 leader 做 atomic 操作
    if (lane != leader) return;

    // 单表多散列：混合key与event_idx，在整张表内计算起始位置
    unsigned int start = mixHash(key, static_cast<unsigned int>(i)) % static_cast<unsigned int>(table_size);

    for (int j = 0; j < max_probe; ++j) {
        int idx = (start + j) % table_size;

        unsigned long long old_key = atomicCAS(&hash_keys[idx], empty_key, key);

        if (old_key == empty_key || old_key == key) {
            atomicAdd(&hash_values[idx], count);  // 一次累加整个 warp 组的计数
            return;
        }
    }
}

/**
 * @brief 核函数: (阶段二) 将无序的哈希表结果散播到有序的最终直方图
 */
__global__ void scatterHashToHistogramKernel(unsigned long long* hash_keys, int* hash_values,
                                             int table_size, unsigned long long empty_key,
                                             VisualizationMode mode,
                                             int* hist1d, int* hist2d, int* hist3d)
{
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= table_size) return;

    unsigned long long key = hash_keys[i];
    if (key != empty_key) {
        // 读取value。注意：这里我们假设在scatter之前，整个聚合已经完成。
        // 如果需要持续累加，这里的逻辑会更复杂。
        // 在当前的设计中，每次processDataAsync都会清空并重建，所以直接读取即可。
        int value = hash_values[i];
        
        if (mode == VisualizationMode::D1) {
            int bin = static_cast<int>(key);
            if (bin >= 0 && bin < HISTOGRAM_BINS_1D) {
                atomicAdd(&hist1d[bin], value);
            }
        } else if (mode == VisualizationMode::D2) {
            int x, y;
            GpuDataUtils::unpack_key_2d(key, x, y);
            if (x >= 0 && x < HISTOGRAM_COLS_2D && y >= 0 && y < HISTOGRAM_ROWS_2D) {
                atomicAdd(&hist2d[y * HISTOGRAM_COLS_2D + x], value);
            }
        } else { // D3
            int x, y, z;
            GpuDataUtils::unpack_key_3d(key, x, y, z);
            if (x >= 0 && x < HISTOGRAM_COLS_3D && 
                y >= 0 && y < HISTOGRAM_ROWS_3D &&
                z >= 0 && z < HISTOGRAM_DEPTH_3D) {
                int idx = z * (HISTOGRAM_ROWS_3D * HISTOGRAM_COLS_3D) +
                          y * HISTOGRAM_COLS_3D + x;
                atomicAdd(&hist3d[idx], value);
            }
        }
    }
}

// ===================================================================
//                 GlobalGpuHashTable 成员函数实现
// ===================================================================

GlobalGpuHashTable::GlobalGpuHashTable() : d_keys_(nullptr), d_values_(nullptr) {}

GlobalGpuHashTable::~GlobalGpuHashTable() {
    // 自动调用 free() 来释放资源
    free();
}

void GlobalGpuHashTable::allocate() {
    // 防止内存泄漏：如果指针非空，说明可能已经分配
    if (d_keys_ != nullptr || d_values_ != nullptr) {
        std::cout << "Warning: GlobalGpuHashTable::allocate() called on an already allocated object. Ignoring." << std::endl;
        return;
    }
    
    cudaError_t err_k, err_v;
    err_k = cudaMallocManaged(&d_keys_, (size_t)TOTAL_TABLE_SIZE * sizeof(unsigned long long));
    err_v = cudaMallocManaged(&d_values_, (size_t)TOTAL_TABLE_SIZE * sizeof(int));
    
    if (err_k != cudaSuccess || err_v != cudaSuccess) {
        // 如果任何一个分配失败，确保所有已分配的内存都被释放
        free(); 
        throw std::runtime_error("Failed to allocate memory for GlobalGpuHashTable");
    }
    
    std::cout << "GlobalGpuHashTable memory allocated successfully." << std::endl;
}

void GlobalGpuHashTable::free() {
    cudaFree(d_keys_);
    d_keys_ = nullptr;
    cudaFree(d_values_);
    d_values_ = nullptr;
}

void GlobalGpuHashTable::clear(cudaStream_t stream) {
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        // 如果内存未分配，则不执行任何操作
        return;
    }
    // EMPTY_KEY = 0xFFFFFFFFFFFFFFFF（全1），可用 memset 0xFF 代替 kernel，硬件级 DMA 更快
    cudaMemsetAsync(d_keys_, 0xFF, (size_t)TOTAL_TABLE_SIZE * sizeof(unsigned long long), stream);
    cudaMemsetAsync(d_values_, 0, (size_t)TOTAL_TABLE_SIZE * sizeof(int), stream);
}

void GlobalGpuHashTable::aggregate(const ParsedData* pData, int num_elements, bool* valid_flags,
                                   FieldID x_field, FieldID y_field, FieldID z_field,
                                   VisualizationMode mode, cudaStream_t stream)
{
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        throw std::runtime_error("HashTable is not allocated. Cannot call aggregate().");
    }

    int blocks = (num_elements + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    aggregateToGlobalHashTableKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(
        pData, num_elements, valid_flags,
        x_field, y_field, z_field,
        mode, d_keys_, d_values_,
        TOTAL_TABLE_SIZE, MAX_PROBE_LEN, EMPTY_KEY
    );
}

void GlobalGpuHashTable::scatter(int* hist1d, int* hist2d, int* hist3d,
                                 VisualizationMode mode, cudaStream_t stream,
                                 size_t hist_size_bytes)
{
    if (d_keys_ == nullptr || d_values_ == nullptr) {
        throw std::runtime_error("HashTable is not allocated. Cannot call scatter().");
    }

    // 不在此清零 histogram：清零由 heatmapProcessor 基于 publish 触发。
    // 哈希表本身每帧 clear() 是必须的；scatter 只负责把本帧哈希表结果
    // atomicAdd 到 histogram，从而跨帧累加形成时间窗口图。
    (void)hist_size_bytes;

    int blocks = (TOTAL_TABLE_SIZE + THREADS_PER_BLOCK - 1) / THREADS_PER_BLOCK;
    scatterHashToHistogramKernel<<<blocks, THREADS_PER_BLOCK, 0, stream>>>(
        d_keys_, d_values_, TOTAL_TABLE_SIZE, EMPTY_KEY,
        mode, hist1d, hist2d, hist3d
    );
}

bool GlobalGpuHashTable::attachToStream(cudaStream_t stream, unsigned int mode) {
    if (d_keys_ == nullptr || d_values_ == nullptr) return false;

    cudaError_t err;
    err = cudaStreamAttachMemAsync(stream, d_keys_, (size_t)TOTAL_TABLE_SIZE * sizeof(unsigned long long), mode);
    if (err != cudaSuccess) return false;
    err = cudaStreamAttachMemAsync(stream, d_values_, (size_t)TOTAL_TABLE_SIZE * sizeof(int), mode);
    if (err != cudaSuccess) return false;

    return true;
}

bool GlobalGpuHashTable::attachToHost(cudaStream_t stream) {
    return attachToStream(stream, cudaMemAttachHost);
}
