# 调试日志添加完成

## 问题
用户在使用DMAClient模拟数据模式时，访问TPX4:Image PV发现为空。

## 已完成的修改

### 1. HeatmapController.cpp - publishHeatmap()
**文件**: monitorROSApp/src/HeatmapController.cpp:100-140

**添加的调试信息**:
- 进入函数提示
- m_gpu_processor空指针检查
- m_data_publisher空指针检查
- m_is_running状态检查
- getHistogramData()调用前后日志
- 返回结果检查（SUCCESS/FAILED）
- 数据大小和维度数打印
- 维度值详细打印
- updateHeatmap()调用前后确认

### 2. HeatmapController.cpp - submitHeatmapTask()
**文件**: monitorROSApp/src/HeatmapController.cpp:94-106

**添加的调试信息**:
- 任务提交时的count参数
- m_is_running状态
- processDataAsync()调用确认
- 跳过处理时的原因说明（GPU处理器状态和运行状态）

### 3. ImagePublisher.cpp - updateHeatmap()
**文件**: monitorROSApp/src/ImagePublisher.cpp:48-167

**添加的调试信息**:
- 进入函数提示，打印数据大小和维度数
- pvNTNDArray空指针检查
- doubleArray创建路径跟踪
- 数据填充确认
- **数据值打印**：打印前5个数据点用于验证数据内容
- 维度数组设置确认
- uniqueId设置确认
- process()调用完成确认

## 调试策略

### 数据流跟踪点
1. **数据提交**: submitHeatmapTask() - 确认数据是否被提交到GPU处理器
2. **GPU处理**: publishHeatmap() - 确认GPU是否成功处理数据
3. **PV更新**: updateHeatmap() - 确认数据是否成功写入EPICS PV

### 关键检查点
- [ ] m_is_running是否为true（在startAcquisition中设置）
- [ ] m_gpu_processor是否有效初始化
- [ ] m_data_publisher是否有效初始化
- [ ] getHistogramData()是否返回SUCCESS
- [ ] 返回的数据是否为空（heatmap_data.size()）
- [ ] 返回的维度是否正确（dims.size()和dims值）
- [ ] pvNTNDArray是否正确初始化
- [ ] doubleArray是否成功创建和填充
- [ ] process()是否被调用

## 使用方法

### 1. 重新编译
```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean
make
```

### 2. 运行测试
```bash
cd iocBoot/iocmonitorDAQ
./start.sh
```

### 3. 观察日志输出
查找以下关键日志标记：
- `[DEBUG submitHeatmapTask]` - 数据提交
- `[DEBUG publishHeatmap]` - 热力图发布
- `[DEBUG updateHeatmap]` - PV更新

### 4. 分析日志
根据日志输出，确定问题出现在哪个环节：

#### 情况A: 看不到任何DEBUG日志
**原因**: HeatmapController未启动或DataDispatcher未调用publishHeatmap
**检查**:
- rosMonitor::start()是否执行
- startAcquisition()是否被调用
- DataDispatcher的finalCleanupLoop是否运行

#### 情况B: 看到submitHeatmapTask但显示"跳过处理"
**原因**: m_is_running=false 或 m_gpu_processor为空
**检查**:
- HeatmapController构造函数中GPU处理器初始化
- startAcquisition()是否成功执行

#### 情况C: 看到publishHeatmap但提示"m_is_running=false"
**原因**: 采集未启动
**检查**: rosMonitor::start()中对startAcquisition()的调用

#### 情况D: 看到getHistogramData返回FAILED
**原因**: GPU处理器内部错误
**检查**: heatmapProcessor的实现和CUDA错误

#### 情况E: 看到数据大小为0
**原因**: GPU处理器没有累积数据或数据被清空
**检查**:
- submitHeatmapTask是否被调用
- processDataAsync是否正确处理数据
- GPU histogram累积逻辑

#### 情况F: 看到数据大小>0但PV仍为空
**原因**: EPICS PVAccess发布问题
**检查**:
- pvNTNDArray初始化
- PVDatabase注册
- 客户端连接状态

## 预期输出示例

### 正常情况的日志序列
```
[DEBUG submitHeatmapTask] 提交任务, count=1000, m_is_running=1
[DEBUG submitHeatmapTask] 已调用processDataAsync
...
[DEBUG publishHeatmap] 进入函数
[DEBUG publishHeatmap] 调用getHistogramData...
[DEBUG publishHeatmap] getHistogramData返回: SUCCESS
[DEBUG publishHeatmap] 数据大小: 256, 维度数: 2
[DEBUG publishHeatmap] 维度值: 256 1
[DEBUG publishHeatmap] 调用updateHeatmap...
[DEBUG updateHeatmap] 进入函数, 数据大小=256, 维度数=2
[DEBUG updateHeatmap] 创建新的doubleArray
[DEBUG updateHeatmap] 填充doubleArray, 大小=256
[DEBUG updateHeatmap] 数据前5个值: 0.5 1.2 0.8 2.3 1.1
[DEBUG updateHeatmap] 设置dimArray, 维度数=2
[DEBUG updateHeatmap] 设置uniqueId=1
[DEBUG updateHeatmap] 数据更新完成，已调用process()
[DEBUG publishHeatmap] updateHeatmap完成
```

### 异常情况的日志
参见上文"分析日志"部分的各种情况。

## 后续步骤

1. 根据日志输出定位问题
2. 修复发现的问题
3. 移除或注释调试日志（保留关键错误日志）
4. 验证修复效果

## 注意事项

- 这些调试日志会产生大量输出，可能影响性能
- 仅用于调试目的，生产环境应移除或降低日志级别
- 关注stderr和stdout，确保所有输出都被捕获
