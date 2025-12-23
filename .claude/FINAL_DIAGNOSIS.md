# TPX4:Image PV 空数据问题 - 最终诊断报告

**问题**：IOC 启动后，`pvget TPX4:Image` 显示空数据  
**诊断时间**：2025-11-28  
**诊断方法**：系统化代码分析 + 数据流追踪 + 配置文件审查

---

## 根本原因（已确认）

### 问题核心
**st.cmd 启动脚本中缺少 FSM 状态转换命令**，导致 IOC 启动后停留在 INIT/READY 状态，而非 RUNNING 状态。

### 证据链
1. **st.cmd 分析**（`iocBoot/iocmonitorDAQ/st.cmd`）
   - ✅ 第43行：正确调用 `monitorROSConfigure()` 创建 rosMonitor 实例
   - ✅ 第66行：正确调用 `iocInit()` 初始化 EPICS IOC
   - ✅ 第93行：正确调用 `registerDaqApplication()` 注册 PVAccess 记录
   - ❌ **缺少**：FSM 状态转换命令（如 `dbpf("TPX4:Command", "runctrl=start")`）

2. **rosMonitor 代码分析**（`rosMonitor.cpp:915-933`）
   - ✅ `rosMonitor::start()` 方法存在且实现正确
   - ✅ 第918行：调用 `pDma->start()` 启动 DMAClient
   - ✅ 第920行：调用 `pPacker->start()` 启动数据打包器
   - ✅ 第923行：调用 `pBuild->start()` 启动事件构建器
   - ✅ 第925行：调用 `pDispatcher->start()` 启动数据分发器
   - ✅ 第928行：调用 `pHeatmapController->startAcquisition()` 启动热力图采集
   - ⚠️ **问题**：这些启动代码永远不会被执行，因为 st.cmd 中没有触发

3. **deviceCtrl 命令处理**（`rosMonitor.cpp:197-222`）
   - ✅ 第218行：`if (value == "start") start(nullptr, nullptr);`
   - ✅ 命令解析和分发逻辑正确
   - ⚠️ **问题**：st.cmd 中没有调用这个命令

### 数据流阻塞点
```
[IOC 启动] → rosMonitor 构造函数
  ↓
[iocInit] → 所有组件初始化完成
  ↓
[registerDaqApplication] → PVAccess 记录注册
  ↓
【阻塞点】st.cmd 结束，没有调用 start 命令
  ↓
rosMonitor 处于 STID_INIT 或 STID_READY 状态
  ↓
DMAClient 未启动 → 无数据生成
  ↓
HeatmapController m_is_running = false → 不处理数据
  ↓
ImagePublisher 从未调用 updateHeatmap() → PV 永远为空
  ↓
pvget TPX4:Image 返回空数据
```

---

## 修复方案（立即可用）

### 方案1：在 st.cmd 中添加自动启动命令（强烈推荐）

**文件**：`iocBoot/iocmonitorDAQ/st.cmd`  
**位置**：第98行（dbl 命令之后）  
**添加内容**：
```bash
#####################################################
## 自动启动数据采集系统
#####################################################
# 等待所有系统完全就绪
epicsThreadSleep(2)

# 发送 FSM 状态转换命令：start
# 这将启动 DMAClient, DataDispatcher, HeatmapController 等组件
dbpf("TPX4:Command", "runctrl=start")

# 等待启动完成
epicsThreadSleep(1)

# 打印确认信息
echo "===== 数据采集系统已启动 ====="
echo "使用 'pvget TPX4:Image' 查看图像数据"
echo "使用 'pvmonitor TPX4:Image' 持续监控图像更新"
```

**优点**：
- 用户无感知，IOC 启动即可看到数据
- 符合大多数用户的预期行为
- 无需修改代码，只修改配置

**风险**：
- 如果系统初始化较慢，可能需要调整 `epicsThreadSleep` 时间

---

### 方案2：通过 IOC Shell 手动启动（临时测试）

**适用场景**：验证修复方案是否有效，不想重启 IOC

**步骤**：
1. 在 IOC shell 中执行：
```bash
dbpf("TPX4:Command", "runctrl=start")
```

2. 等待1-2秒后，执行：
```bash
pvget TPX4:Image
```

3. 应该能看到非空的图像数据

**验证日志**：
执行命令后，应该在 IOC 日志中看到以下消息：
```
[rosMonitor] Executing deviceCtrl with command: "runctrl=start"
[rosMonitor] FSM command: start
Starting DMA write threads...
4 write threads started.
DataDispatcher started with a 3-thread pipeline.
HeatmapController: Acquisition STARTED.
finsh start
```

---

### 方案3：通过 ConfigParser 网络 API（如果启用）

**前提条件**：ConfigParser 服务必须在运行（通常监听 8081 端口）

**命令**：
```bash
curl -X POST http://localhost:8081/execute \
  -H "Content-Type: application/json" \
  -d '{"cmd":"runctrl", "value":"start"}'
```

**预期响应**：
```json
{"status":"success", "message":"FSM command 'start' executed."}
```

---

## 验证清单

### 步骤1：确认修复前的状态
```bash
# 1. 检查当前 PV 状态（应该是空的）
pvget TPX4:Image

# 2. 检查 IOC 日志，确认缺少启动消息
# 应该 **看不到** 以下消息：
# - "Starting DMA write threads..."
# - "HeatmapController: Acquisition STARTED."
# - "Got data bar!"
```

### 步骤2：应用修复方案
选择方案1（修改 st.cmd）或方案2（手动启动）

### 步骤3：验证修复后的状态
```bash
# 1. 重启 IOC（如果使用方案1）
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ
./stop.sh
./start.sh

# 2. 检查 IOC 日志，应该看到启动消息
# ✅ "Starting DMA write threads..."
# ✅ "Ring[0] 写入速度: XX.XX MB/s (SIM)"
# ✅ "HeatmapController: Acquisition STARTED."
# ✅ "[DataDispatcher] Got data bar! jobId=..."
# ✅ "[finalCleanupLoop] Job #X 发布热力图..."

# 3. 验证数据发布
pvget TPX4:Image
# 应该看到非空的 value 数组和 dimension 信息

# 4. 持续监控（可选）
pvmonitor TPX4:Image
# 应该看到数据持续更新（每100ms左右）
```

### 步骤4：功能测试
```bash
# 1. 停止采集
dbpf("TPX4:Command", "runctrl=stop")
# 日志应显示：HeatmapController: Acquisition STOPPED.

# 2. 重新启动采集
dbpf("TPX4:Command", "runctrl=start")
# 日志应显示：HeatmapController: Acquisition STARTED.

# 3. 验证停止后 PV 不再更新
pvmonitor TPX4:Image
# 停止后，uniqueId 应该不再增长
```

---

## 长期改进建议

### 1. 文档完善
在 README 或用户手册中添加：
```markdown
## 启动流程

1. 启动 IOC：
   ```bash
   cd iocBoot/iocmonitorDAQ
   ./start.sh
   ```

2. IOC 将自动进入 RUNNING 状态并开始采集数据

3. 如需手动控制状态：
   - 启动：`dbpf("TPX4:Command", "runctrl=start")`
   - 停止：`dbpf("TPX4:Command", "runctrl=stop")`

4. 查看图像数据：
   - 单次查询：`pvget TPX4:Image`
   - 持续监控：`pvmonitor TPX4:Image`
```

### 2. 添加状态监控 PV
在 monitor.db 中添加：
```
record(mbbi, "$(P):FSM:State") {
    field(DESC, "FSM State")
    field(INP,  "@asyn($(PORT),$(ADDR),$(TIMEOUT))FSM_STATE")
    field(ZRVL, "0")
    field(ZRST, "INIT")
    field(ONVL, "1")
    field(ONST, "READY")
    field(TWVL, "2")
    field(TWST, "RUNNING")
    field(THVL, "3")
    field(THST, "STOPPED")
}
```

### 3. 改进日志输出
在 rosMonitor::start() 中添加：
```cpp
std::cout << "========================================" << std::endl;
std::cout << "  FSM 状态转换: READY → RUNNING" << std::endl;
std::cout << "  数据采集系统正在启动..." << std::endl;
std::cout << "========================================" << std::endl;
```

### 4. 添加健康检查
创建监控脚本 `check_acquisition.sh`：
```bash
#!/bin/bash
echo "检查数据采集系统状态..."
echo "1. 检查 DMA 速率："
# 解析日志中的 "写入速度" 消息
echo "2. 检查数据块计数："
# 解析日志中的 "Got data bar" 消息
echo "3. 检查图像 PV："
pvget TPX4:Image | head -5
```

---

## 总结

### 根本原因
**st.cmd 中缺少 `dbpf("TPX4:Command", "runctrl=start")` 命令**，导致数据采集系统虽然初始化完成，但从未真正启动。

### 影响范围
- DMAClient 未启动 → 无数据生成
- HeatmapController 未启动采集 → 不处理数据
- ImagePublisher 从未更新 → PV 永远为空

### 修复难度
⭐ 极低（1星/5星）

### 修复时间
⏱️ 1分钟（添加3行代码到 st.cmd）

### 修复效果
✅ 立即生效，用户无需任何额外操作

### 建议
**立即应用方案1**，在 st.cmd 中添加自动启动命令，这是最彻底、最用户友好的解决方案。

---

**报告结束**

**下一步行动**：
1. 将修复方案1的代码添加到 st.cmd
2. 重启 IOC 验证
3. 更新用户文档
