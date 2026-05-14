# 后端-客户端集成完整文档

## 概述
本文档详细说明了客户端（Python GUI）与后端（monitorROSApp）之间的命令通信接口和改进。

## 后端改进（monitorROSApp/src/rosMonitor.cpp）

### 1. 新增 CommandKey 枚举定义

```cpp
enum class CommandKey {
    RUN_CTRL,      // runctrl=xxx
    SEQ_COMMAND,   // seq_command=xxx
    W_PARAM,       // w_param=xxx
    R_PARAM,       // r_param=xxx
    CONFIG_LOAD,   // config=loadConfig xxx (新增)
    UNKNOWN        // 未知命令
};
```

### 2. 新增命令转换函数

```cpp
inline CommandKey stringToCommandKey(const std::string& key) {
    if (key == "runctrl") return CommandKey::RUN_CTRL;
    else if (key == "seq_command") return CommandKey::SEQ_COMMAND;
    else if (key == "w_param") return CommandKey::W_PARAM;
    else if (key == "r_param") return CommandKey::R_PARAM;
    else if (key == "config") return CommandKey::CONFIG_LOAD;  // 新增
    else return CommandKey::UNKNOWN;
}
```

### 3. 新增配置加载命令处理

将原来在 `W_PARAM` 中的 `loadConfigJson` 逻辑单独提取出来，作为第五种命令类型：

```cpp
case CommandKey::CONFIG_LOAD: {
    // 处理 config=loadConfig <filename> [deviceId]
    // 从 W_PARAM 中移除，成为独立命令类型
}
```

## 后端支持的命令格式总结

### 1. FSM 状态机控制命令
```
runctrl=init      # 初始化系统
runctrl=start     # 开始数据采集
runctrl=stop      # 停止数据采集
```

### 2. 执行配置段命令
```
seq_command=Device1.TPX.Init    # 执行指定的配置段
```

### 3. 写参数命令
```
w_param=writeReg <registerName> <value> [deviceId]           # 写普通寄存器
w_param=writeTPX4Reg <registerName> <value> [deviceId]       # 写TPX4寄存器
w_param=variable <paramPath> <value>                         # 写configManager参数
```

### 4. 读参数命令
```
r_param=readReg <registerName> [deviceId]                    # 读普通寄存器
r_param=readTPX4Reg <registerName> [deviceId]                # 读TPX4寄存器
r_param=variable <paramPath>                                 # 读configManager参数
```

### 5. 配置文件加载命令（新增独立命令）
```
config=loadConfig <filename> [deviceId]                      # 加载配置文件
```

## 客户端改进（control_communicator.py）

### 1. 更新 `_execute_configure` 方法

支持三种配置方式：
- **配置段执行**: 使用 `seq_command`
- **配置文件加载**: 使用新的 `config=loadConfig` 格式（替代原来的 `w_param=loadConfigJson`）
- **动态PV写入**: 使用 ConfigParser 元命令

```python
def _execute_configure(self, command: Command) -> bool:
    if 'config_path' in command.parameters:
        # 使用 seq_command 执行配置段
        command_str = f"seq_command={config_path}"
    elif 'config_file' in command.parameters:
        # 使用新的 config=loadConfig 命令
        command_str = f"config=loadConfig {config_file} {device_id}"
    else:
        # 使用 ConfigParser 元命令写入动态PV
        ...
```

### 2. 新增辅助方法

#### 2.1 `read_variable(param_path, callback)`
从 configManager 读取变量值

```python
# 示例
comm.read_variable("Device1.TPX.Threshold", lambda success, value: print(value))
```

#### 2.2 `write_variable(param_path, value, callback)`
写入变量值到 configManager

```python
# 示例
comm.write_variable("Device1.TPX.Threshold", 100)
```

#### 2.3 `execute_sequence(sequence_path, callback)`
执行配置段

```python
# 示例
comm.execute_sequence("Device1.TPX.Init")
```

#### 2.4 `load_config_file(config_file, device_id, callback)`
加载配置文件（使用新的 config=loadConfig 命令）

```python
# 示例
comm.load_config_file("TPX_Init.json", "Device1")
```

### 3. 保持兼容的现有方法

- `read_register(device_id, register_address, callback)` - 读取寄存器
- `write_register(device_id, register_address, value, callback)` - 写入寄存器
- `initialize_device(device_id, function)` - 初始化设备
- `start_acquisition()` - 开始采集
- `stop_acquisition()` - 停止采集
- `reset_device(device_id)` - 重置设备

## 命令映射表

| 客户端方法 | 后端命令格式 | 命令类型 | 说明 |
|-----------|------------|---------|------|
| `initialize_device()` | `runctrl=init` | RUN_CTRL | FSM初始化 |
| `start_acquisition()` | `runctrl=start` | RUN_CTRL | FSM启动 |
| `stop_acquisition()` | `runctrl=stop` | RUN_CTRL | FSM停止 |
| `execute_sequence()` | `seq_command=<path>` | SEQ_COMMAND | 执行配置段 |
| `read_register()` | `r_param=readReg <reg> [device]` | R_PARAM | 读寄存器 |
| `write_register()` | `w_param=writeReg <reg> <value> [device]` | W_PARAM | 写寄存器 |
| `read_variable()` | `r_param=variable <path>` | R_PARAM | 读变量 |
| `write_variable()` | `w_param=variable <path> <value>` | W_PARAM | 写变量 |
| `load_config_file()` | `config=loadConfig <file> [device]` | CONFIG_LOAD | 加载配置文件 |

## 使用示例

### Python 客户端示例

```python
from control_communicator import ControlCommunicator
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient

# 初始化
config_manager = ConfigManager('tpx4gui.json')
pv_client = PvAccessClient(config_manager)
control_comm = ControlCommunicator(config_manager, pv_client)

# 1. 加载配置文件
control_comm.load_config_file("TPX_Init.json", "Device1")

# 2. 执行配置段
control_comm.execute_sequence("Device1.TPX.Init")

# 3. 初始化系统
control_comm.initialize_device("Device1", "DCS")

# 4. 写入变量
control_comm.write_variable("Device1.TPX.Threshold", 100)

# 5. 读取变量
def on_read(success, value):
    if success:
        print(f"读取到的值: {value}")

control_comm.read_variable("Device1.TPX.Threshold", on_read)

# 6. 写入寄存器
control_comm.write_register("Device1", "CTRL_REG", 0x1234)

# 7. 读取寄存器
control_comm.read_register("Device1", "STATUS_REG", on_read)

# 8. 启动采集
control_comm.start_acquisition()

# 9. 停止采集
control_comm.stop_acquisition()
```

## 通信流程

### 1. 命令发送流程
```
Python客户端
    ↓
ControlCommunicator.方法调用()
    ↓
_send_control_string("命令字符串")
    ↓
PvAccessClient.send_control_request()
    ↓
EPICS PV (TPX4:DAQ:Control)
    ↓
后端 CommandHandler/ConfigParser
    ↓
rosMonitor.deviceCtrl()
    ↓
stringToCommandKey() → CommandKey枚举
    ↓
switch(CommandKey) → 执行对应处理
    ↓
返回JSON响应
```

### 2. 响应格式

**成功响应示例**:
```json
{
    "status": "success",
    "message": "Config file 'TPX_Init.json' loaded for device 'Device1'."
}
```

**错误响应示例**:
```json
{
    "status": "error",
    "message": "configManager is not initialized."
}
```

**读取响应示例**:
```json
{
    "status": "success",
    "command": "read",
    "param": "CTRL_REG.ENABLE",
    "value": 1
}
```

## ConfigParser 元命令（JSON格式）

除了上述字符串命令外，ConfigParser 还支持以下 JSON 格式的元命令：

### 1. 创建动态PV
```json
{
    "command": "create_pvs",
    "params": [
        {"name": "GUI:Config", "type": "string"}
    ]
}
```

### 2. 写入PV
```json
{
    "command": "write_pv",
    "params": {
        "name": "Temperature",
        "value": 25.5
    }
}
```

### 3. 读取PV
```json
{
    "command": "read_pv",
    "params": {
        "name": "CTRL_REG"
    }
}
```

### 4. 开始监控
```json
{
    "command": "start_monitoring",
    "params": {
        "pvs": ["CTRL_REG", "Temperature"],
        "interval": 1.0
    }
}
```

### 5. 停止监控
```json
{
    "command": "stop_monitoring",
    "params": {
        "pvs": ["Temperature"]
    }
}
```

## 注意事项

1. **命令超时**: 默认命令超时为 30 秒，可通过 `command_timeout` 属性调整
2. **回调机制**: 读取命令支持异步回调，避免阻塞主线程
3. **错误处理**: 所有命令都应检查响应状态，处理可能的错误
4. **设备ID**: 如果不指定设备ID，默认为 "Device1"
5. **文件路径**: 后端配置文件默认路径为 `/home/egcs/scratch0/work/daq-v01/asynROS_monitor_conf/monitorROSApp/src/`

## 调试建议

1. **启用详细日志**:
```python
import logging
logging.basicConfig(level=logging.DEBUG)
```

2. **检查PV连接状态**:
```python
if not pv_client.is_connected():
    print("PV未连接，请检查EPICS服务器")
```

3. **后端日志**: 查看后端输出中的 `[rosMonitor]` 标签信息

## 版本信息

- **后端改进**: monitorROSApp/src/rosMonitor.cpp
- **客户端改进**: EPICS GUI/control_communicator.py
- **更新日期**: 2025-10-29
- **主要变更**: 
  - 新增 CommandKey 枚举和转换函数
  - 新增 CONFIG_LOAD 独立命令类型
  - 客户端新增 4 个辅助方法
  - 完善命令格式和文档

## 兼容性说明

- ✅ 向后兼容: 原有的 `w_param=loadConfigJson` 格式已移除，建议使用新的 `config=loadConfig` 格式
- ✅ 所有现有的 read/write register 方法保持不变
- ✅ FSM 状态机控制命令保持不变
- ✅ ConfigParser 元命令保持不变












