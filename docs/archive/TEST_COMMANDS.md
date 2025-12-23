# TPX4:Control 测试命令指南

**日期**: 2025-11-06  
**状态**: ✅ 已实现测试命令

---

## 🧪 测试命令：test / ping

### 功能
- **不需要 rosMonitor** 即可测试 PV 通信
- 直接由 ConfigParser 处理，立即返回响应
- 用于验证 pvAccess 通信是否正常

---

## 📋 测试步骤

### 1. 启动 IOC

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

**期望输出**：
```
[PVRecordWithCallback] Successfully created: TPX4:Control
✓ PV 'TPX4:Control' registered with callback.
```

---

### 2. 基础测试 - 简单 ping

```bash
# 在另一个终端
pvput TPX4:Control.Request '{"command":"test"}'
```

**期望 IOC 输出**：
```
[Control PV] process() called
[ConfigParser] TEST command received!
[ConfigParser] TEST response: {"status":"success","message":"ConfigParser is working!","timestamp":1699234567}
[Control PV] ConfigParser::process() completed
```

**读取响应**：
```bash
pvget TPX4:Control.Response
```

**期望结果**：
```json
TPX4:Control.Response {"status":"success","message":"ConfigParser is working!","timestamp":1699234567}
```

---

### 3. 高级测试 - 带参数的 ping

```bash
pvput TPX4:Control.Request '{"command":"ping","params":{"user":"test","value":123}}'
```

**期望响应**（包含回显）：
```json
{
  "status": "success",
  "message": "ConfigParser is working!",
  "timestamp": 1699234567,
  "echo": {
    "user": "test",
    "value": 123
  }
}
```

---

### 4. Python 测试脚本

```python
#!/usr/bin/env python3
from p4p.client.thread import Context
import json

# 配置连接
ctx = Context('pva')

# 测试 1: 简单 ping
print("Test 1: Simple ping")
request = json.dumps({"command": "test"})
ctx.put('TPX4:Control.Request', request)

# 等待并读取响应
import time
time.sleep(0.5)
response = ctx.get('TPX4:Control.Response')
print(f"Response: {response}")

# 测试 2: 带参数的 ping
print("\nTest 2: Ping with parameters")
request = json.dumps({
    "command": "ping",
    "params": {
        "test_id": "001",
        "data": [1, 2, 3]
    }
})
ctx.put('TPX4:Control.Request', request)
time.sleep(0.5)
response = ctx.get('TPX4:Control.Response')
print(f"Response: {response}")

# 解析 JSON
resp_data = json.loads(response)
print(f"\nStatus: {resp_data['status']}")
print(f"Message: {resp_data['message']}")
print(f"Timestamp: {resp_data['timestamp']}")
if 'echo' in resp_data:
    print(f"Echo: {resp_data['echo']}")

ctx.close()
```

---

## 🔄 命令处理流程

```
pvput TPX4:Control.Request '{"command":"test"}'
    ↓
PVRecordWithCallback 触发回调
    ↓
g_pConfigParser->process()
    ↓
ConfigParser::process() 解析 JSON
    ↓
检测到 command == "test" 或 "ping"
    ↓
生成测试响应（包含 status, message, timestamp, echo）
    ↓
写入 pvResponse 字段
    ↓
pvget TPX4:Control.Response 读取响应
```

---

## 📊 支持的命令类型

### 1. 测试命令（ConfigParser 处理）
```json
{"command": "test"}
{"command": "ping", "params": {...}}
```

### 2. PV 操作命令（ConfigParser 处理）
```json
{"command": "write_pv", "params": {"name": "Temperature", "value": 25.5}}
{"command": "read_pv", "params": {"name": "Temperature"}}
{"command": "start_monitoring", "params": {"pv_name": "Temperature", "interval": 1000}}
{"command": "stop_monitoring", "params": {"pv_name": "Temperature"}}
```

### 3. 业务命令（转发给 rosMonitor）
```json
{"cmd": "start"}
{"cmd": "stop"}
{"Devicectrl": "r", "addr": "0x1000"}
```

所有不是 ConfigParser "元命令"的请求都会转发给 rosMonitor。

---

## 🎯 预期结果

### ✅ 成功标志
1. `pvput` 不再 Timeout
2. IOC 日志显示 `[ConfigParser] TEST command received!`
3. `pvget Response` 能读取到 JSON 响应
4. 响应包含正确的 status、message、timestamp

### ❌ 如果失败
1. **Timeout**: 回调没有被触发
   - 检查 PVRecordWithCallback 是否正确初始化
   - 检查 g_pConfigParser 是否为 NULL

2. **无响应**: process() 没有执行
   - 查看 IOC 日志是否有错误
   - 检查 ConfigParser::process() 是否被调用

3. **JSON 解析错误**: 请求格式不正确
   - 确保使用双引号（不是单引号）
   - 使用 `json.dumps()` 生成正确的 JSON

---

## 🔧 调试技巧

### 查看 IOC 日志
```bash
# IOC 会输出详细的调试信息
[Control PV] process() called
[ConfigParser] TEST command received!
[ConfigParser] TEST response: {...}
```

### 使用 pvmonitor 监控响应
```bash
# 实时监控响应变化
pvmonitor TPX4:Control.Response
```

### 测试其他 PV
```bash
# 测试动态创建的 PV
pvput Temperature.value 25.5
pvget Temperature.value

pvput CTRL_REG.ENABLE 1
pvget CTRL_REG
```

---

## 📝 后续步骤

测试成功后，您可以：

1. **测试 rosMonitor 转发**：
   ```bash
   pvput TPX4:Control.Request '{"cmd":"yourCommand"}'
   ```

2. **测试 PV 操作**：
   ```bash
   pvput TPX4:Control.Request '{"command":"write_pv","params":{"name":"Temperature","value":30.0}}'
   pvput TPX4:Control.Request '{"command":"read_pv","params":{"name":"Temperature"}}'
   ```

3. **集成到实际应用**

---

**祝测试顺利！** 🎉


