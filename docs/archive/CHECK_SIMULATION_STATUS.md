# 模拟数据源运行状态诊断

## 当前观察到的现象

从日志中看到：
```
Ring[0] 写入速度: 0.17 MB/s (SIM)
Ring[1] 写入速度: 0.17 MB/s (SIM)
Ring[2] 写入速度: 0.17 MB/s (SIM)
Ring[3] 写入速度: 0.17 MB/s (SIM)
```

**标记 `(SIM)` 表示模拟模式已成功启用**，但没有看到后续 dataPacker 和 eventBuild 的输出。

## 问题分析

### 1. 数据生成速率很低

**计算验证**：
- 每个模拟数据包大小：184 字节（56 头 + 128 数据 + 16 尾）
- 默认发送间隔：1000 微秒 = 1 毫秒
- 理论速率：184 bytes × 1000 packets/s = 184 KB/s ≈ **0.18 MB/s** ✓

这与观察到的 `0.17 MB/s` 完全吻合！

### 2. 为什么没有后续处理输出？

可能的原因：

#### A. 数据量太少，触发日志的条件未满足

dataPacker 和 eventBuild 可能使用了批量处理或定时日志策略：
- 只在累积足够数据时才输出日志
- 或者每隔 N 秒/N 个事件才输出一次

#### B. 数据正在正常处理，但静默运行

检查项：
- dataPacker 的 `runRingProcessing()` 线程是否在运行
- eventBuild 是否在静默处理事件
- 数据是否成功写入到下游的 cudaRing1D

#### C. 数据包格式可能不完全匹配

需要验证：
- Header 魔数是否正确识别
- PID/SID/FEB ID 的位域解析是否正确
- Tail 魔数验证是否通过

## 解决方案

### 方案1：增加模拟数据生成速率（推荐）

通过减小发送间隔来增加数据量：

```bash
# 将间隔从 1000us 减小到 100us（增加10倍速率）
echo "simctrl=interval 100" | nc localhost 8080

# 预期写入速度：0.17 MB/s × 10 = 1.7 MB/s
```

或者更激进：

```bash
# 将间隔减小到 10us（增加100倍速率）
echo "simctrl=interval 10" | nc localhost 8080

# 预期写入速度：0.17 MB/s × 100 = 17 MB/s
```

**注意**：间隔太小可能导致 CPU 占用过高。

### 方案2：添加详细日志验证数据流

修改代码添加调试日志：

#### 在 DMAClient.cpp 中验证数据包生成

```cpp
// DMAClient.cpp:289 附近
if (written > 0) {
    pRing->afterWrite(written);
    total_bytes_in_interval += written;

    // 添加日志：每100个包输出一次
    static uint64_t packet_count[4] = {0};
    if (++packet_count[dma_channel] % 100 == 0) {
        printf("Ring[%d] generated %lu packets\n", dma_channel, packet_count[dma_channel]);
    }
}
```

#### 在 dataPacker.cpp 中验证数据读取

```cpp
// dataPacker.cpp:205 附近，SEEKING_HEADER 分支
size_t readSize = currentRing->snapRead(headerBuffer, readSnap, HEADER_SIZE);
if (readSize < HEADER_SIZE) {
    isPackingReady = false;
    break;
}

// 添加日志
static uint64_t header_read_count[4] = {0};
if (++header_read_count[ringIndex] % 100 == 0) {
    printf("Ring[%lu] read %lu headers\n", ringIndex, header_read_count[ringIndex]);
}
```

### 方案3：检查 dataPacker 的日志输出条件

查看 dataPacker 在何时输出日志：

```bash
# 搜索 dataPacker 中的所有输出语句
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
grep -n "std::cout\|printf\|std::cerr" monitorROSApp/src/dataPacker.cpp | grep -v "^[[:space:]]*//"
```

可能发现日志只在特定条件下触发（如每处理 1000 个包）。

### 方案4：使用系统工具监控线程活动

```bash
# 查看 monitorROS 进程的线程活动
ps -eLf | grep monitorROS

# 查看线程的 CPU 占用
top -H -p $(pidof monitorROS)
```

如果看到多个线程在运行且有 CPU 占用，说明 dataPacker/eventBuild 在工作。

### 方案5：检查 cudaRing1D 的数据写入

eventBuild 会将数据写入 cudaRing1D，检查这个环形缓冲区的状态：

```cpp
// 在 eventBuild 中添加日志
printf("cudaRing1D write pointer: %lu, read pointer: %lu\n",
       pR1D1->getWritePointer(), pR1D1->getReadPointer());
```

## 快速诊断命令

### 1. 先增加数据速率

```bash
# 连接到 ConfigParser
nc localhost 8080

# 发送命令
simctrl=interval 10
simctrl=status
```

预期看到写入速度显著增加（从 0.17 MB/s 增加到 10+ MB/s）。

### 2. 观察日志变化

如果数据速率增加后，dataPacker 和 eventBuild 开始输出日志，说明之前是数据量不足。

### 3. 如果仍无输出，检查数据格式

在 DMAClient 中添加日志输出生成的数据包的前几个字节：

```cpp
// DMAClient.cpp:284
uint32_t written = generateSimulationPacket(...);
if (written > 0) {
    uint64_t* header = reinterpret_cast<uint64_t*>(pWrite);
    printf("Ring[%d] packet header: 0x%016lx\n", dma_channel, header[0]);
}
```

验证 header 是否为 `0xa0a0a0a0b0b0b0b0` 或 `0xc0c0c0c0d0d0d0d0`。

## 预期结果

**正常情况下**，增加数据速率到 10us 间隔后，应该能看到：

```
Ring[0] 写入速度: 18.40 MB/s (SIM)
Ring[1] 写入速度: 18.40 MB/s (SIM)
Ring[2] 写入速度: 18.40 MB/s (SIM)
Ring[3] 写入速度: 18.40 MB/s (SIM)

# 以及后续的处理日志（如果有配置）
dataPacker: Processed 1000 packets from Ring[0]
eventBuild: Built 250 events
```

## 总结

**当前状态**：
- ✅ 模拟模式已成功启用（标记 `(SIM)`）
- ✅ 数据包正在生成（0.17 MB/s 符合预期）
- ❓ 后续处理可能在静默运行（数据量太少，未触发日志）

**建议操作**：
1. 立即尝试：`echo "simctrl=interval 10" | nc localhost 8080`
2. 观察写入速度是否增加到 17-20 MB/s
3. 等待 10-30 秒，观察是否出现 dataPacker/eventBuild 的日志

如果按照方案1操作后仍无输出，再考虑添加调试日志深入诊断。
