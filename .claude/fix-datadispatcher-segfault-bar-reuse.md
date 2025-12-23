# 修复 DataDispatcher 段错误问题 - bar 复用竞态条件

## 问题现象

运行 IOC 并执行 `runctrl=start` 后，系统段错误退出：

```
[DataDispatcher] Job #0 pWriteBar地址: 0x260159000
[DataDispatcher] ✓ Job #0 GPU kernel启动成功，提交到回收队列
[DataDispatcher] ========== Job #1 开始处理 ==========
[DataDispatcher] pBar地址: 0x205747008
[DataDispatcher] Job #1 pWriteBar地址: 0x260159000  ← 与 Job #0 相同！
Segmentation fault (core dumped)
```

**关键证据**：Job #0 和 Job #1 使用了**相同的 pWriteBar 地址**！

## 根本原因

### 问题代码位置

**monitorROSApp/src/DataDispatcher.cpp:233** (修复前)

```cpp
void DataDispatcher::gpuReaperLoop() {
    ...
    // 6. 提交目标环形缓冲区的写操作
    m_targetRing->afterWrite();  // ← 过早释放写指针！
    std::cout << "[gpuReaperLoop] ✓ Job #" << job.id << " 完成" << std::endl;
}
```

### 竞态条件分析

**错误的执行流程**：

```
时刻 T0: Job #0 从 dispatchLoop 获取 writeBar[5]
时刻 T1: Job #0 启动 eventBuild GPU kernel（异步）
时刻 T2: Job #0 进入 gpuReaperLoop，等待 eventBuild 完成
时刻 T3: Job #0 eventBuild GPU kernel 完成
时刻 T4: Job #0 启动 heatmap GPU kernel（异步）
时刻 T5: Job #0 调用 afterWrite() → pWrite 从 bar[5] 前进到 bar[6]  ← 问题！
时刻 T6: Job #1 从 dispatchLoop 获取 writeBar，拿到 bar[6]（正常）
时刻 T7: Job #1 启动 eventBuild GPU kernel
...
时刻 T100: Job #100 获取 writeBar，由于 ring 只有 200 个槽位，拿到 bar[5]（循环）
时刻 T101: 💥 Job #0 的 heatmap kernel 还在使用 bar[5]，但 Job #100 也在写入 bar[5]！
```

**核心问题**：
- `afterWrite()` 在 `gpuReaperLoop` 中调用时，**heatmap GPU kernel 还在异步执行**
- 写指针过早前进，导致新的 Job 可能拿到正在被使用的 bar
- 如果 GPU 任务处理速度慢于数据生成速度，ring 会循环，新 Job 会拿到旧 Job 还在使用的 bar

### cudaRing 的 afterWrite() 语义

**neutronROSApp/src/cudaRing.hpp:451-473**

```cpp
template<typename T> int cudaRing<T>::afterWrite() {
    std::unique_lock<std::mutex> lock(ringMutex);
    if(vaild == false) return -1;

    if (pRead == NULL) { // Buffer was empty
        pRead = pWrite;
    }

    pWrite++;  // ← 写指针前进到下一个槽位
    if(pWrite == pEnd) {
        pWrite = pStart;  // 循环
    }

    usedSize++;  // 已使用槽位 +1

    if(pWrite == pRead) { // Buffer is now full
        // getWriteBar 将返回 NULL，直到 afterRead 释放槽位
    }
    return 0;
}
```

**关键点**：
- `afterWrite()` 会立即使 `pWrite++`，下一个 `getWriteBar()` 会拿到新的槽位
- 如果 `usedSize` 达到 ring 大小（200），ring 会满，`getWriteBar()` 返回 NULL
- 但如果 GPU 处理速度慢，即使 ring 未满，循环时也会复用正在使用的 bar

## 修复方案

### 原则

**afterWrite() 必须在 bar 的所有 GPU 任务（eventBuild + heatmap）完全完成后才能调用**，确保写指针前进时，bar 已经不再被任何 GPU kernel 使用。

### 修复1：移除 gpuReaperLoop 中的 afterWrite()

**monitorROSApp/src/DataDispatcher.cpp:232-235** (修复后)

```cpp
// 【修复】不在此调用 afterWrite()，因为热力图任务还未完成
// afterWrite() 应该在 finalCleanupLoop 中调用，确保所有GPU任务完成后才释放写指针
// m_targetRing->afterWrite();  // ← 移除，避免过早释放写指针导致bar复用冲突
std::cout << "[gpuReaperLoop] ✓ Job #" << job.id << " 完成，移交到最终清理" << std::endl;
```

### 修复2：在 finalCleanupLoop 中调用 afterWrite()

**monitorROSApp/src/DataDispatcher.cpp:277-282** (修复后)

```cpp
// 【关键修复】在热力图完成后提交目标环形缓冲区的写操作
// 这样确保写指针只在所有GPU任务（eventBuild + heatmap）完成后才前进
// 避免过早释放导致新Job拿到相同的bar造成竞态条件
std::cout << "[finalCleanupLoop] Job #" << job.id << " 提交目标ring写操作..." << std::endl;
m_targetRing->afterWrite();
std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 目标ring写操作已提交" << std::endl;

// 【关键】释放目标 ring 的读指针，回收 cudaRingPD 的 bar
std::cout << "[finalCleanupLoop] Job #" << job.id << " 释放目标ring读指针..." << std::endl;
m_targetRing->afterRead();
std::cout << "[finalCleanupLoop] ✓ Job #" << job.id << " 目标bar已回收" << std::endl;
```

### 正确的执行流程

```
dispatchLoop:
  1. getWriteBar() → 获取 bar[X]
  2. 启动 eventBuild GPU kernel（异步）
  3. 将 Job 推送到 gpuReaperQueue

gpuReaperLoop:
  1. pop Job from gpuReaperQueue
  2. cudaEventSynchronize(eventBuild) → 等待 eventBuild GPU kernel 完成
  3. unbindBars() → 解绑 eventBuild 的 bar
  4. 绑定 bar 到 heatmap stream
  5. 启动 heatmap GPU kernel（异步）
  6. 将 Job 推送到 finalCleanupQueue
  7. ✅ 不调用 afterWrite()

finalCleanupLoop:
  1. pop Job from finalCleanupQueue
  2. cudaEventSynchronize(heatmap) → 等待 heatmap GPU kernel 完成
  3. publishHeatmap() → 发布热力图
  4. attachBarToHost() → 解绑 heatmap bar
  5. ✅ afterWrite() → 现在才释放写指针（所有GPU任务完成）
  6. afterRead() → 释放读指针
  7. afterReadBarOrderly() → 有序释放源 bar
```

**关键改进**：
- `afterWrite()` 从 gpuReaperLoop 移到 finalCleanupLoop
- 确保 eventBuild + heatmap 两个 GPU kernel 都完成后才释放写指针
- 避免竞态条件和 bar 复用冲突

## 验证方法

### 重新编译

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
rm -f monitorROSApp/src/O.linux-aarch64/DataDispatcher.o
make
```

### 运行测试

```bash
cd iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

在 IOC 启动后，发送命令：

```bash
pvput TPX4:Control.Request "simctrl=interval 10"  # 高速模式，触发更多并发
pvput TPX4:Control.Request "runctrl=start"
```

### 预期日志

修复后应该看到：

```
[DataDispatcher] Job #0 pWriteBar地址: 0x260159000
[gpuReaperLoop] ✓ Job #0 完成，移交到最终清理
[DataDispatcher] Job #1 pWriteBar地址: 0x260159008  ← 不同的地址！
[finalCleanupLoop] Job #0 提交目标ring写操作...
[finalCleanupLoop] ✓ Job #0 目标ring写操作已提交
```

**关键指标**：
- ✅ 每个 Job 的 pWriteBar 地址都不同
- ✅ 没有段错误
- ✅ GPU 任务正常完成
- ✅ 热力图数据正确发布

## 技术总结

### 教训

1. **异步操作的生命周期管理**：
   - 异步 GPU kernel 启动后，相关内存在 kernel 完成前都不能释放或复用
   - `cudaEventSynchronize` 只是等待完成，不代表资源可以立即释放

2. **Ring buffer 的 afterWrite/afterRead 语义**：
   - `afterWrite()` 会立即使写指针前进，允许新的写入操作
   - 必须确保当前写入操作**完全完成**（包括所有异步任务）后才能调用
   - `afterRead()` 会释放读槽位，允许覆盖旧数据

3. **流水线设计的时序约束**：
   - 三线程流水线（dispatch → gpuReaper → finalCleanup）必须严格维护资源生命周期
   - 每个阶段只负责等待自己启动的异步任务，不能过早释放后续阶段还在使用的资源

### 对比：正确的资源管理模式

```cpp
// ❌ 错误：过早释放
gpuReaperLoop:
    cudaEventSynchronize(eventBuild);  // 只等待 eventBuild
    launchHeatmap();  // 启动 heatmap（异步）
    afterWrite();  // ← 错误！heatmap 还在运行

// ✅ 正确：完全完成后释放
finalCleanupLoop:
    cudaEventSynchronize(heatmap);  // 等待 heatmap
    // 现在所有 GPU 任务都完成了
    afterWrite();  // ← 正确！可以安全释放
```

## 相关问题修复历史

1. ✅ PVUnion UNDEFINED_INDEX - 使用 select() 初始化
2. ✅ 数据不通知客户端 - 添加 beginGroupPut()/endGroupPut()
3. ✅ ImagePublisher 重复创建 - 统一注册流程
4. ✅ 段错误（initPVRecord） - 添加 initPVRecord() 调用
5. ✅ bad_weak_ptr - 移除 enable_shared_from_this
6. ✅ **DataDispatcher 段错误 - 修复 afterWrite() 时序（本修复）**
