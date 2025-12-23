/**
 *  Filename: eventBuilder_sharedmem_example.cu
 *  Purpose : 演示“按 batch 缓存包头到共享内存”的 CUDA 方案。
 *
 *  说明：
 *    - 此文件不会被当前构建系统编译，只是为了阐释实现思路。
 *    - 如需接入正式流水线，可将这里的 kernel/launch 逻辑
 *      迁移到 eventBuilder_kernel.cu 中并替换原有实现。
 */

#include <cuda_runtime.h>
#include <cstdint>

#include "ParsedData.h"

// 在实际工程中，这个 BatchInfo 结构应当由 GPU 预处理阶段填充。
struct BatchWorkItem {
    unsigned int firstGlobalIndex;   // 当前 batch 中第一个64bit词在全局输出中的索引
    unsigned int batchStartOffset;   // BAR 缓冲区里本 batch 的起始偏移（指向包头）
    unsigned int dataBlockCount;     // 本 batch 含有多少个 64bit 数据块
};

// 与原 kernel 中完全相同的包头布局。
struct __attribute__((packed)) SharedRawPacketHeader {
    uint64_t magic_word;
    uint64_t t0;
    uint64_t t0_sync;
    uint64_t pid_sid_feb_word;
};

// 仅供本示例使用的解析函数（和现有 parse64bit 相同）。
static __device__ __forceinline__ ParsedData decode_tpx_word(uint64_t data) {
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

    int eoc = pd.EoC;
    int sp  = pd.SPGroup;
    int pix = pd.Pixel;

    if (pd.Top) {
        eoc = 223 - pd.EoC;
        sp  = 15  - pd.SPGroup;
        pix = 31  - pd.Pixel;
    }

    pd.Col = 2 * eoc + (int)((pix % 8) / 4);
    pd.Row = pix % 4 + (int)(pix / 8) * 4 + sp * 16 + pd.Top * 256;
    return pd;
}

/**
 * @brief 每个线程块一次处理一个 Batch，并把包头缓存至共享内存。
 *
 * @param barData          指向 DMA BAR 数据的设备指针
 * @param batches          描述每个 batch 起始偏移及长度的数组
 * @param batchCount       batch 数量
 * @param headSize         包头长度（字节）
 * @param parsedOutput     全局输出数组
 */
extern "C" __global__
void processBatchSharedHeaderKernel(
    const char* __restrict__ barData,
    const BatchWorkItem* __restrict__ batches,
    int batchCount,
    int headSize,
    ParsedData* __restrict__ parsedOutput)
{
    // 每个 block 只有一份共享包头，大小几十字节即可。
    extern __shared__ unsigned char sharedHeaderRaw[];
    SharedRawPacketHeader& sharedHeader =
        *reinterpret_cast<SharedRawPacketHeader*>(sharedHeaderRaw);

    const int NUM_COLUMNS = 512;

    for (int batchIdx = blockIdx.x; batchIdx < batchCount; batchIdx += gridDim.x) {
        const BatchWorkItem batch = batches[batchIdx];

        // 1) block 内单个线程将包头拷贝到共享内存
        if (threadIdx.x == 0) {
            const SharedRawPacketHeader* headerPtr =
                reinterpret_cast<const SharedRawPacketHeader*>(barData + batch.batchStartOffset);
            sharedHeader = *headerPtr;
        }
        __syncthreads();

        // 2) block 内所有线程共享并复用包头内容
        for (unsigned int localIdx = threadIdx.x;
             localIdx < batch.dataBlockCount;
             localIdx += blockDim.x)
        {
            const unsigned int globalWordIdx = batch.firstGlobalIndex + localIdx;
            const unsigned int dataOffset =
                batch.batchStartOffset + headSize + localIdx * sizeof(uint64_t);

            const uint64_t* valuePtr = reinterpret_cast<const uint64_t*>(barData + dataOffset);
            ParsedData result = decode_tpx_word(*valuePtr);

            // 共享内存中读取公共字段
            result.T0       = sharedHeader.t0;
            result.T0_sync  = sharedHeader.t0_sync;

            uint64_t pid_sid_word = sharedHeader.pid_sid_feb_word;
            uint64_t pid = pid_sid_word >> 16;
            uint16_t sid = (pid_sid_word & 0xFFFF) >> 7;
            uint8_t  feb = (pid_sid_word & 0x7F) >> 2;

            result.PID    = pid;
            result.SID    = sid;
            result.FEB_ID = feb;

            uint16_t t0_sync_low16 = result.T0_sync & 0xFFFF;
            result.TOF = static_cast<uint16_t>(result.ToA - t0_sync_low16);
            result.POS = result.Row * NUM_COLUMNS + result.Col;

            parsedOutput[globalWordIdx] = result;
        }
        __syncthreads(); // 确保所有线程使用完共享包头后再进入下一批
    }
}

/**
 * @brief 演示用的 launch 包装。真正接入时可与现有调度逻辑合并。
 */
extern "C" bool launch_sharedmem_demo_kernel(
    cudaStream_t stream,
    const char* barData,
    const BatchWorkItem* batches,
    int batchCount,
    int headSize,
    ParsedData* parsedOutput)
{
    if (!stream || !barData || !batches || batchCount <= 0 || !parsedOutput) {
        return false;
    }

    const int threadsPerBlock = 256;
    const int blocks = min(batchCount, 1024);
    size_t sharedBytes = sizeof(SharedRawPacketHeader);

    processBatchSharedHeaderKernel<<<blocks, threadsPerBlock, sharedBytes, stream>>>(
        barData, batches, batchCount, headSize, parsedOutput);

    cudaError_t err = cudaGetLastError();
    return err == cudaSuccess;
}
