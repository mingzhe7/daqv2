# DMA模拟数据源控制指南

## 概述

本功能允许通过命令控制 DMAClient 在真实 DMA 数据源和模拟数据源之间切换。模拟数据源会生成符合 TPX4 数据格式的模拟数据包，用于系统测试、开发和演示。

## 实现位置

- **命令处理**: `monitorROSApp/src/rosMonitor.cpp`
  - 添加了 `CommandKey::SIM_CTRL` 枚举
  - 在 `deviceCtrl()` 中添加了 `simctrl` 命令处理逻辑
- **数据生成**: `monitorROSApp/src/DMAClient.cpp`
  - `setSimulationEnabled(bool)` - 启用/禁用模拟模式
  - `isSimulationEnabled()` - 查询当前状态
  - `setSimulationPacketIntervalUs(uint64_t)` - 设置数据包发送间隔
  - `generateSimulationPacket()` - 生成 TPX4 格式模拟数据

## 命令格式

所有模拟控制命令都使用 `simctrl` 作为命令键：

```
simctrl=<子命令> [参数]
```

### 支持的子命令

#### 1. 启用模拟模式

```bash
simctrl=enable
```

**功能**: 切换到模拟数据源，开始生成模拟数据包

**返回示例**:
```json
{
  "status": "success",
  "message": "Simulation mode enabled.",
  "simEnabled": true
}
```

#### 2. 禁用模拟模式

```bash
simctrl=disable
```

**功能**: 切换回真实 DMA 数据源

**返回示例**:
```json
{
  "status": "success",
  "message": "Simulation mode disabled.",
  "simEnabled": false
}
```

#### 3. 查询模拟状态

```bash
simctrl=status
```

**功能**: 查询当前是否处于模拟模式

**返回示例**:
```json
{
  "status": "success",
  "message": "Simulation status queried.",
  "simEnabled": false
}
```

#### 4. 设置数据包发送间隔

```bash
simctrl=interval 1000
```

**功能**: 设置模拟数据包的发送间隔（微秒）

**参数**: 间隔值（单位：微秒，uint64_t）

**返回示例**:
```json
{
  "status": "success",
  "message": "Simulation interval set to 1000 us.",
  "intervalUs": 1000
}
```

**常用间隔值**:
- `1000` (1毫秒) - 标准速率
- `100` (0.1毫秒) - 高速模式
- `10000` (10毫秒) - 低速调试模式
- `0` - 无延迟（最快速率，谨慎使用）

## 使用示例

### 通过 ConfigParser 网络接口控制

假设 ConfigParser 运行在 `localhost:8080`：

```bash
# 启用模拟模式
echo "simctrl=enable" | nc localhost 8080

# 设置发送间隔为 500 微秒
echo "simctrl=interval 500" | nc localhost 8080

# 查询当前状态
echo "simctrl=status" | nc localhost 8080

# 禁用模拟模式
echo "simctrl=disable" | nc localhost 8080
```

### 通过 Python 脚本控制

```python
import socket

def send_command(cmd, host='localhost', port=8080):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.connect((host, port))
        s.sendall(cmd.encode())
        response = s.recv(1024)
        print(f"Response: {response.decode()}")

# 启用模拟模式
send_command("simctrl=enable")

# 设置间隔
send_command("simctrl=interval 1000")

# 查询状态
send_command("simctrl=status")

# 禁用模拟模式
send_command("simctrl=disable")
```

## 模拟数据包格式

模拟数据包严格遵循 TPX4 数据格式规范：

### 数据包结构

```
+-------------------+--------+
| Header            | 8 bytes|
| T0                | 8 bytes|
| T0_sync           | 8 bytes|
| PID+SID+FEB+TPX4  | 8 bytes|
| Size              | 8 bytes|
+-------------------+--------+
| TPX4 Data         |128 bytes (16个64位字)
+-------------------+--------+
| Checksum          | 8 bytes|
| Packet End Magic  | 8 bytes|
+-------------------+--------+
总计: 184 bytes
```

### 魔数定义

- **TPX4_DATA_HEADER**: `0xa0a0a0a0b0b0b0b0` - 普通数据段
- **TPX4_LAST_HEADER**: `0xc0c0c0c0d0d0d0d0` - 每个 T0 最后一个小包
- **PACKET_END_MAGIC**: `0xe0e0e0e0ccddeeff` - 包尾标识

### 字段说明

- **PID (Pulse ID)**: 48位，单调递增，标识 T0 事件
- **SID (Subpacket ID)**: 9位，每个 T0 拆分为多个小包（默认 4 个）
- **FEB ID**: 5位，前端板 ID（使用 ringIndex）
- **TPX4 ID**: 2位，芯片 ID（默认 0）

### 数据生成逻辑

1. **全局 PID 计数器**: 所有 ring 共享同一个 PID 计数器
2. **每个 ring 独立 SID**: 每个 ring 维护独立的 SID 计数（0-3）
3. **T0 同步**: 当所有 ring 完成当前 PID 的最后一个小包后，PID 递增

## 注意事项

### 1. 启动时序

- **推荐**: 在调用 `pDma->start()` **之前**设置模拟模式
- **原因**: 避免线程启动后切换模式可能导致的数据混乱
- **示例**:
  ```cpp
  pDma->setSimulationEnabled(true);
  pDma->setSimulationPacketIntervalUs(1000);
  pDma->start();
  ```

### 2. 运行时切换

- 支持运行时动态切换，但可能导致短暂的数据不连续
- 切换后会重置 PID 和 SID 计数器

### 3. 性能影响

- **模拟模式**: 数据速率受 `simPacketIntervalUs` 控制
- **DMA模式**: 数据速率由硬件和 DMA 读取效率决定
- 过低的间隔值（如 `0`）可能导致 CPU 100% 占用

### 4. 数据验证

- 模拟数据包符合 dataPacker 和 eventBuild 的解析要求
- 可用于完整的数据处理流程测试
- PID/SID 计数器逻辑与实际硬件行为一致

## 错误处理

### 常见错误

1. **DMAClient 未初始化**
   ```json
   {
     "status": "error",
     "message": "DMAClient is not initialized."
   }
   ```
   **解决**: 确保 rosMonitor 已正确初始化

2. **无效的间隔值**
   ```json
   {
     "status": "error",
     "message": "Invalid interval format. Expected: simctrl=interval <value_us>"
   }
   ```
   **解决**: 检查间隔参数是否为有效的 uint64_t 整数

3. **未知的子命令**
   ```json
   {
     "status": "error",
     "message": "Unknown simulation command. Use: enable/disable/status/interval <value>"
   }
   ```
   **解决**: 检查子命令拼写是否正确

## 调试技巧

### 1. 启用详细日志

查看控制台输出：
```
[rosMonitor] Simulation control command: enable
[rosMonitor] Simulation mode enabled.
Ring[0] 写入速度: 25.34 MB/s (SIM)
Ring[1] 写入速度: 25.30 MB/s (SIM)
```

标记 `(SIM)` 表示正在使用模拟数据源。

### 2. 验证数据包格式

在 dataPacker 或 eventBuild 中添加日志验证：
- 检查 Header 魔数
- 验证 PID/SID 单调性
- 确认包尾魔数存在

### 3. 性能监控

```bash
# 监控写入速率
watch -n 1 'grep "写入速度" /path/to/logfile | tail -10'
```

## 与现有命令的集成

模拟控制命令与其他命令完全兼容：

```bash
# 1. 初始化系统
runctrl=init

# 2. 启用模拟模式
simctrl=enable

# 3. 设置间隔
simctrl=interval 1000

# 4. 启动数据采集
runctrl=start

# 5. 查询状态
simctrl=status

# 6. 停止数据采集
runctrl=stop

# 7. 禁用模拟模式
simctrl=disable
```

## 未来扩展

可能的增强功能：

1. **可配置数据内容**: 支持自定义 TPX4 数据字段
2. **错误注入**: 故意生成格式错误的数据包用于测试
3. **回放模式**: 从文件读取并回放真实捕获的数据
4. **速率控制**: 基于时间戳的精确速率控制
5. **多模式混合**: 部分 ring 使用 DMA，部分使用模拟

## 参考资料

- **DMAClient 实现**: `monitorROSApp/src/DMAClient.cpp:38-166`
- **命令处理**: `monitorROSApp/src/rosMonitor.cpp:482-523`
- **数据包格式定义**: `monitorROSApp/src/dataPacker.cpp`（魔数定义）
- **ConfigParser 集成**: 需要确保 ConfigParser 支持转发 `simctrl` 命令到 rosMonitor

---

**版本**: 1.0
**日期**: 2025-01-21
**作者**: Claude Code
