# GPU 包头共享内存优化方案

## 背景
在 `processBarDataGridStrideKernel` 中，每个线程都会：

1. 通过二分查找找到自己所属的 `BatchInfo`
2. 根据 `batchStartOffset` 定位包头
3. 直接从全局内存读取 `RawPacketHeader`
4. 从包头字段 (`t0/t0_sync/pid/sid/feb`) 计算公共信息

因为同一个 batch 中的所有 64bit 数据块共用同一份头部信息，当前做法会导致 **成百上千个线程重复读取同一个包头**，而且这些访问通常跨越不连续地址，缓存命中率很低。

## 目标
让 **同一个 batch 的所有线程块共享一次包头访问**，将包头暂存到共享内存中，所有线程通过共享内存读取公共字段，从而减少全局内存访问次数并提升访存连续性。

## 核心思路

1. **调度方式调整**  
   - 以 “每个线程块处理一个 batch” 为基本原则（或者在 batch 与线程块数量不匹配时采用循环）。
   - thread block 内部用 `threadIdx.x` 配合 grid-stride 处理该 batch 中的全部 64bit 数据块。

2. **共享内存缓存**  
   - 在 kernel 中定义 `__shared__ RawPacketHeader s_header;`
   - 进入某个 batch 的处理时，`threadIdx.x == 0` 的线程从全局内存读取包头字段写入 `s_header`。
   - `__syncthreads()` 之后，所有线程都从 `s_header` 获取公共字段。

3. **数据读取**  
   - 每个线程仍然只负责自己的 `indexInBatch`，去 `barData + headSize + offset` 处读取 64bit 数据并调用 `parse64bit`。
   - 公共字段直接从共享内存读取，无需每个线程单独访存。

## 伪代码

```cuda
extern "C" __global__
void processBatchKernel(char* barData,
                        const BatchInfo* batches,
                        int batchCount,
                        int headSize,
                        ParsedData* outData) {
    extern __shared__ RawPacketHeader s_header;

    for (int batchIdx = blockIdx.x; batchIdx < batchCount; batchIdx += gridDim.x) {
        const BatchInfo batch = batches[batchIdx];

        if (threadIdx.x == 0) {
            const RawPacketHeader* header =
                reinterpret_cast<const RawPacketHeader*>(barData + batch.batchStartOffset);
            s_header = *header;  // 拷贝到共享内存
        }
        __syncthreads();

        for (unsigned int i = threadIdx.x; i < batch.dataBlockCount; i += blockDim.x) {
            unsigned int globalIdx = batch.cumulativeDataBlocks + i;
            unsigned int dataOffset = batch.batchStartOffset + headSize + i * 8;
            uint64_t value = *reinterpret_cast<uint64_t*>(barData + dataOffset);

            ParsedData result = parse64bit(value);
            result.T0 = s_header.t0;
            result.T0_sync = s_header.t0_sync;
            // ... 其余公共字段同样来自 s_header

            outData[globalIdx] = result;
        }
        __syncthreads();
    }
}
```

## 注意事项
1. **共享内存大小**：包头结构应尽量小（几十字节），确保在每个线程块中放置一个实例不会超过共享内存限制。
2. **批量差异**：如果 `batchCount > gridDim.x`，使用 `for (batchIdx += gridDim.x)` 的循环模式即可；共享内存每次循环都会被覆盖。
3. **同步**：需要两个 `__syncthreads()` 保证共享内存写完后再读取，并在处理完一个 batch 后保证所有线程都完成，防止提前进入下一轮写入。
4. **host 端配置**：启动 kernel 时建议 `<<<min(batchCount, maxBlocks), blockSize, sizeof(RawPacketHeader)>>>`，共享内存大小就是包头大小（或加上其他需要缓存的数据）。
5. **扩展性**：若包头内还有其它供所有数据块使用的元数据（例如校准常量、转换系数等），都可以一并缓存到共享内存，进一步减少全局访存。

此文档描述了实现思路和伪代码，确认后即可据此改写现有 kernel（或新增新的 kernel）并调整 host 端调度逻辑。
