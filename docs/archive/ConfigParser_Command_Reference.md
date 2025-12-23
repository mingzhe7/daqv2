# ConfigParser 命令参考文档

**版本**: 1.0  
**更新日期**: 2025-10-15

---

## 目录

1. [概述](#概述)
2. [命令格式](#命令格式)
3. [PV 配置 (从JSON文件)](#pv-配置-从json文件)
4. [元命令 (Meta Commands)](#元命令-meta-commands)
5. [业务命令 (Business Commands)](#业务命令-business-commands)
6. [完整示例](#完整示例)
7. [错误处理](#错误处理)

---

## 概述

ConfigParser 是一个基于 EPICS pvDatabase 的网络命令处理器，用于接收和处理来自独立客户端的控制命令。它支持两类命令：

- **元命令 (Meta Commands)**: 由 ConfigParser 直接处理的 PV 管理命令
- **业务命令 (Business Commands)**: 转发给 rosMonitor 处理的设备控制命令

### PV 字段

ConfigParser 提供三个主要 PV 字段：

| 字段名 | 类型 | 说明 |
|--------|------|------|
| `Request` | String | 客户端发送的命令 (输入) |
| `Response` | String | 命令执行结果 (输出) |
| `MonitorStream` | String | 后台监控数据流 (输出) |

---

## 命令格式

### JSON 格式命令（元命令）

```json
{
  "command": "命令名称",
  "params": {
    "参数1": "值1",
    "参数2": "值2"
  }
}
```

### 键值对格式命令（业务命令）

```
key=value
```

例如：
```
runctrl=start
w_param=writeReg TEST_REG 0x1234
r_param=readReg TEST_REG
```

---

## PV 配置 (从JSON文件)

ConfigParser 支持在启动时从 JSON 配置文件自动创建 PV (Process Variables) 并建立与 configManager 的映射关系。

### 配置文件类型

#### 1. PV 定义文件 (PV Config File)

**用途**: 定义要创建哪些 PV 及其结构

**文件格式**:
```json
{
  "pvs": [
    {
      "name": "PV名称",
      "type": "scalar|structure",
      "scalar_type": "类型",      // 仅 scalar 类型需要
      "fields": {                 // 仅 structure 类型需要
        "字段名1": "类型1",
        "字段名2": "类型2"
      }
    }
  ]
}
```

**支持的数据类型**:
- `double`: 双精度浮点数
- `float`: 单精度浮点数
- `int`: 32位整数
- `long`: 64位整数
- `short`: 16位整数
- `byte`: 8位整数
- `string`: 字符串

**示例 1: 创建标量类型 PV**
```json
{
  "pvs": [
    {
      "name": "Temperature",
      "type": "scalar",
      "scalar_type": "double"
    },
    {
      "name": "EventCount",
      "type": "scalar",
      "scalar_type": "long"
    },
    {
      "name": "DeviceStatus",
      "type": "scalar",
      "scalar_type": "string"
    }
  ]
}
```

**示例 2: 创建结构体类型 PV**
```json
{
  "pvs": [
    {
      "name": "SensorData",
      "type": "structure",
      "fields": {
        "temperature": "double",
        "humidity": "double",
        "pressure": "double",
        "timestamp": "long"
      }
    },
    {
      "name": "SystemInfo",
      "type": "structure",
      "fields": {
        "cpu_usage": "float",
        "memory_usage": "float",
        "uptime": "long",
        "status": "string"
      }
    }
  ]
}
```

---

#### 2. PV 映射文件 (PV Mapping File)

**用途**: 定义 PV 如何从 configManager 自动更新数据

**文件格式**:
```json
{
  "mappings": [
    {
      "pv_name": "PV名称",
      "config_path": "configManager路径",  // 标量PV
      "update_interval": 1.0               // 更新间隔(秒)
    },
    {
      "pv_name": "PV名称",                 // 结构体PV
      "fields": [
        {
          "field_name": "字段名",
          "config_path": "configManager路径",
          "update_interval": 1.0
        }
      ]
    }
  ]
}
```

**示例 1: 标量 PV 映射**
```json
{
  "mappings": [
    {
      "pv_name": "Temperature",
      "config_path": "Device1.Sensors.Temperature",
      "update_interval": 0.5
    },
    {
      "pv_name": "EventCount",
      "config_path": "Device1.Status.EventCount",
      "update_interval": 1.0
    }
  ]
}
```

**示例 2: 结构体 PV 映射**
```json
{
  "mappings": [
    {
      "pv_name": "SensorData",
      "fields": [
        {
          "field_name": "temperature",
          "config_path": "Device1.Sensors.Temperature",
          "update_interval": 0.5
        },
        {
          "field_name": "humidity",
          "config_path": "Device1.Sensors.Humidity",
          "update_interval": 0.5
        },
        {
          "field_name": "pressure",
          "config_path": "Device1.Sensors.Pressure",
          "update_interval": 1.0
        }
      ]
    }
  ]
}
```

**示例 3: 位字段提取映射**

位提取功能允许从一个整数值（如 `0xffff`）中提取特定的位或位段到不同的 PV 字段。

```json
{
  "mappings": [
    {
      "pv_name": "TestPulseEnBottom0",
      "fields": [
        {
          "field_name": "bit0",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_index": 0,
          "update_interval": 0.5
        },
        {
          "field_name": "bit1",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_index": 1,
          "update_interval": 0.5
        },
        {
          "field_name": "channel_group0",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_range": [0, 3],
          "update_interval": 0.5
        }
      ]
    }
  ]
}
```

**位提取参数**:
- `bit_index`: 提取单个位（0-31），例如 `bit_index: 5` 提取第 5 位
- `bit_range`: 提取位范围，例如 `bit_range: [0, 3]` 提取第 0-3 位（4 位）

**详细说明**: 参见 `Bitfield_Extraction_Guide.md`

---

### 配置文件加载

**加载时机**: ConfigParser 构造函数中自动加载

**代码示例** (C++):
```cpp
ConfigParserPtr parser = ConfigParser::create(
    "ConfigParser",                    // PV 记录名
    pRosMonitor,                       // rosMonitor 指针
    "/path/to/pv_config.json",         // PV 定义文件
    "/path/to/pv_mapping.json"         // PV 映射文件
);
```

**加载流程**:
1. 读取 PV 定义文件 → 创建 PV 并注册到 EPICS 数据库
2. 读取 PV 映射文件 → 建立 PV 与 configManager 的映射
3. 启动后台监控线程 → 定期从 configManager 更新 PV 值

---

### 自动更新机制

#### 工作原理

1. **后台线程**: ConfigParser 启动时自动创建监控线程
2. **定期轮询**: 根据 `update_interval` 设置的间隔轮询
3. **数据同步**: 从 configManager 读取最新值并更新到 PV
4. **客户端通知**: PV 值变化时自动通知订阅的客户端

#### 更新频率控制

**全局默认间隔**: 1.0 秒  
**自定义间隔**: 在映射文件中为每个字段设置

```json
{
  "update_interval": 0.1    // 100ms 更新一次（高频）
}
```

```json
{
  "update_interval": 5.0    // 5秒 更新一次（低频）
}
```

---

### 使用流程

#### 步骤 1: 创建 PV 定义文件

**文件**: `pv_config.json`
```json
{
  "pvs": [
    {
      "name": "TPX4_Temperature",
      "type": "scalar",
      "scalar_type": "double"
    },
    {
      "name": "TPX4_Status",
      "type": "structure",
      "fields": {
        "running": "int",
        "events": "long",
        "rate": "double"
      }
    }
  ]
}
```

#### 步骤 2: 创建 PV 映射文件

**文件**: `pv_mapping.json`
```json
{
  "mappings": [
    {
      "pv_name": "TPX4_Temperature",
      "config_path": "Device1.TPX4.Temperature",
      "update_interval": 1.0
    },
    {
      "pv_name": "TPX4_Status",
      "fields": [
        {
          "field_name": "running",
          "config_path": "Device1.TPX4.Running",
          "update_interval": 0.5
        },
        {
          "field_name": "events",
          "config_path": "Device1.TPX4.EventCount",
          "update_interval": 0.5
        },
        {
          "field_name": "rate",
          "config_path": "Device1.TPX4.EventRate",
          "update_interval": 1.0
        }
      ]
    }
  ]
}
```

#### 步骤 3: 启动 ConfigParser

ConfigParser 会自动：
- ✅ 创建 2 个 PV (`TPX4_Temperature`, `TPX4_Status`)
- ✅ 建立与 configManager 的映射关系
- ✅ 启动后台更新线程
- ✅ 定期更新 PV 值

#### 步骤 4: 客户端访问

客户端可以通过 EPICS Channel Access 或 pvAccess 协议访问这些 PV：

```bash
# 使用 pvget 读取 PV 值
pvget TPX4_Temperature
pvget TPX4_Status

# 使用 pvmonitor 监控 PV 变化
pvmonitor TPX4_Temperature
pvmonitor TPX4_Status.running
```

---

### 注意事项

#### ⚠️ 重要提示

1. **文件路径**: 配置文件路径必须在创建 ConfigParser 时指定
2. **PV 名称唯一**: 同一个 PV 名称不能重复创建
3. **configManager 路径**: 映射的路径必须在 configManager 中存在
4. **类型匹配**: configManager 中的数据类型应与 PV 类型兼容
5. **更新频率**: 过高的更新频率可能影响性能

#### ✅ 最佳实践

1. **合理设置更新间隔**: 根据数据变化频率选择合适的 interval
2. **结构体分组**: 相关的数据可以组织成结构体 PV
3. **命名规范**: 使用清晰、描述性的 PV 名称
4. **错误检查**: 检查日志确认 PV 创建成功
5. **测试验证**: 创建后使用 pvget 验证 PV 可访问

---

### 日志输出

成功加载时的日志示例：

```
[ConfigParser] Loading PV configuration from: /path/to/pv_config.json
[ConfigParser] Created PV: TPX4_Temperature (type: scalar)
[ConfigParser] Created PV: TPX4_Status (type: structure)
[ConfigParser] Successfully created 2 PVs from configuration file

[ConfigParser] Loading PV mapping from: /path/to/pv_mapping.json
[ConfigParser] Loaded mapping for PV: TPX4_Temperature (type: scalar)
[ConfigParser] Loaded mapping for PV: TPX4_Status (type: structure)
[ConfigParser] Successfully loaded 2 PV mappings
```

---

## 元命令 (Meta Commands)

元命令由 ConfigParser 直接处理，用于管理动态创建的 PV。

### 1. write_pv - 写入PV值

**功能**: 更新指定 PV 的值

**命令格式**:
```json
{
  "command": "write_pv",
  "params": {
    "name": "PV名称",
    "value": 数值或字符串
  }
}
```

**示例**:
```json
{
  "command": "write_pv",
  "params": {
    "name": "Voltage_Monitor",
    "value": 3.3
  }
}
```

**响应**:
```json
{
  "status": "success",
  "message": "PV 'Voltage_Monitor' updated to 3.3"
}
```

---

### 2. read_pv - 读取PV值

**功能**: 读取指定 PV 的当前值

**命令格式**:
```json
{
  "command": "read_pv",
  "params": {
    "name": "PV名称"
  }
}
```

**示例**:
```json
{
  "command": "read_pv",
  "params": {
    "name": "Temperature_Sensor"
  }
}
```

**响应**:
```json
{
  "status": "success",
  "pv_name": "Temperature_Sensor",
  "value": 25.6
}
```

---

### 3. start_monitoring - 启动监控

**功能**: 启动对指定 PV 的后台监控，定期更新其值

**命令格式**:
```json
{
  "command": "start_monitoring",
  "params": {
    "pv_name": "PV名称",
    "interval": 更新间隔(秒)
  }
}
```

**示例**:
```json
{
  "command": "start_monitoring",
  "params": {
    "pv_name": "Current_Monitor",
    "interval": 0.5
  }
}
```

**响应**:
```json
{
  "status": "success",
  "message": "Started monitoring PV 'Current_Monitor'"
}
```

**说明**: 监控的数据会周期性地通过 `MonitorStream` PV 字段推送。

---

### 4. stop_monitoring - 停止监控

**功能**: 停止对指定 PV 的后台监控

**命令格式**:
```json
{
  "command": "stop_monitoring",
  "params": {
    "pv_name": "PV名称"
  }
}
```

**示例**:
```json
{
  "command": "stop_monitoring",
  "params": {
    "pv_name": "Current_Monitor"
  }
}
```

**响应**:
```json
{
  "status": "success",
  "message": "Stopped monitoring PV 'Current_Monitor'"
}
```

---

## 业务命令 (Business Commands)

业务命令会被转发给 rosMonitor 处理，用于设备控制和寄存器操作。

### 命令键 (Command Keys)

| 键名 | 说明 | 支持的值 |
|------|------|----------|
| `runctrl` | 运行控制 | init, start, stop |
| `seq_command` | 序列命令 | 序列名称 |
| `w_param` | 写参数/寄存器 | 见下文详细说明 |
| `r_param` | 读参数/寄存器 | 见下文详细说明 |

---

### 1. runctrl - 运行控制命令

**功能**: 控制系统的运行状态（FSM状态机）

#### 1.1 初始化 (init)

**命令**: `runctrl=init`

**操作**: 初始化系统，加载配置文件，初始化硬件

**响应**:
```json
{
  "status": "success",
  "message": "FSM command 'init' executed."
}
```

#### 1.2 启动 (start)

**命令**: `runctrl=start`

**操作**: 启动数据采集和处理流程

**响应**:
```json
{
  "status": "success",
  "message": "FSM command 'start' executed."
}
```

#### 1.3 停止 (stop)

**命令**: `runctrl=stop`

**操作**: 停止数据采集

**响应**:
```json
{
  "status": "success",
  "message": "FSM command 'stop' executed."
}
```

---

### 2. seq_command - 序列命令

**功能**: 执行预定义的命令序列

**命令格式**: `seq_command=序列名称`

**示例**: `seq_command=TPX4_Init_Sequence`

**操作**: 执行配置文件中定义的命令序列

**响应**:
```json
{
  "status": "success",
  "message": "Sequence 'TPX4_Init_Sequence' triggered."
}
```

**说明**: 序列必须在配置文件中预先定义。

---

### 3. w_param - 写参数/寄存器命令

写命令支持多种子命令格式：

#### 3.1 写 configManager 运行时参数 (variable)

**功能**: 直接写入存储在 configManager 中的运行时参数值

**命令格式**: `w_param=variable <paramName> <value>`

**参数**:
- `paramName`: configManager 中已注册的参数名
- `value`: 要设置的值（自动识别类型：int32, double, string）

**示例**:
```bash
w_param=variable Threshold 100           # 写入整数
w_param=variable Voltage 3.3             # 写入浮点数
w_param=variable Mode Continuous         # 写入字符串
w_param=variable HexValue 0xFF           # 写入十六进制整数
w_param=variable Config Some text value  # 字符串值可以包含空格
```

**操作**:
1. 自动识别值类型（整数、浮点数或字符串）
2. 调用对应的 configManager API（setParamInt32/setParamDouble/setParamString）
3. 直接修改运行时参数（如果参数绑定到变量指针，会立即生效）
4. 触发参数回调更新（callback=1）

**类型识别规则**:
- `0x...` 或 `0X...`: 十六进制整数 → int32
- 纯数字（如 `100`, `-50`）: 整数 → int32
- 包含小数点（如 `3.14`, `2.0`）: 浮点数 → double
- 其他: 字符串 → string

**响应**:
```json
{
  "status": "success",
  "message": "Parameter 'Threshold' set to 100"
}
```

```json
{
  "status": "success",
  "message": "Parameter 'Mode' set to 'Continuous'"
}
```

**错误响应**:
```json
{
  "status": "error",
  "message": "Failed to set parameter 'InvalidParam'. Parameter may not exist."
}
```

**注意**: 
- 参数必须预先通过 `addParamXXX()` 在 configManager 中注册
- 如果参数绑定到实际变量的指针，修改会立即反映到运行时变量
- 支持的类型：int32, int64, double, string, uint32
- 参数名区分大小写

**使用场景**:
```bash
# 在 init() 时注册参数（通常在代码中完成）
# pConfig->addParamInt32(0, "Threshold");
# pConfig->addParamDouble(0, "Voltage");
# pConfig->addParamString(0, "DeviceMode");

# 运行时修改参数
w_param=variable Threshold 200
w_param=variable Voltage 5.0
w_param=variable DeviceMode HighSpeed
```

---

#### 3.2 加载配置文件 (loadConfigJson)

**功能**: 动态加载新的 JSON 配置文件

**命令格式**: `w_param=loadConfigJson <filename> [deviceId]`

**参数**:
- `filename`: 配置文件名（位于默认配置目录）
- `deviceId`: 可选，目标设备ID（默认: Device1）

**示例**:
```
w_param=loadConfigJson TPX_Init.json Device1
w_param=loadConfigJson CLK.json
```

**响应**:
```json
{
  "status": "success",
  "message": "Config file 'TPX_Init.json' loaded for device 'Device1'."
}
```

**文件路径**: 自动拼接基础路径  
`/home/egcs/scratch0/work/daq-v01/asynROS_monitor_conf/monitorROSApp/src/`

---

#### 3.3 写普通寄存器 (writeReg)

**功能**: 通过寄存器名称写入普通寄存器

**命令格式**: `w_param=writeReg <registerName> <value> [deviceId]`

**参数**:
- `registerName`: 寄存器名称（必须在 registersMap 中定义）
- `value`: 要写入的值（支持十进制或十六进制 0x...）
- `deviceId`: 可选，目标设备ID（默认: Device1）

**示例**:
```
w_param=writeReg CONTROL_REG 0x12345678
w_param=writeReg STATUS_REG 1234 Device1
w_param=writeReg THRESHOLD 0xFF
```

**操作**:
1. 从 configManager 的 registersMap 查找寄存器地址
2. 构建 RegisterConfigCommand 数据包
3. 通过 UDP 发送到硬件

**响应**:
```json
{
  "status": "success",
  "message": "Register 'CONTROL_REG' written successfully."
}
```

**错误响应**:
```json
{
  "status": "error",
  "message": "Failed to write register 'CONTROL_REG'."
}
```

**注意**: 
- 寄存器名称必须在配置文件的 `registersMap` 中定义
- 写操作固定使用 `isRead=false`

---

#### 3.4 写TPX4寄存器 (writeTPX4Reg)

**功能**: 通过寄存器名称写入 TPX4 芯片寄存器

**命令格式**: `w_param=writeTPX4Reg <registerName> <value> [deviceId]`

**参数**:
- `registerName`: TPX4寄存器名称（必须在 registersMap 中定义）
- `value`: 要写入的值（十六进制字符串）
- `deviceId`: 可选，目标设备ID（默认: Device1）

**示例**:
```
w_param=writeTPX4Reg PixelConfig 0xABCD1234
w_param=writeTPX4Reg ChipControl 0xFF Device2
```

**操作**:
1. 从 configManager 的 registersMap 查找寄存器定义（地址和位宽）
2. 根据 size_bits 自动调整 payload 大小
3. 构建 TPX4ConfigCommand 数据包
4. 通过 UDP 发送

**响应**:
```json
{
  "status": "success",
  "message": "TPX4 register 'PixelConfig' written successfully."
}
```

**注意**:
- 需要寄存器定义中的 `address` 和 `size_bits` 字段
- payload 会自动补齐或截断到指定位宽
- 使用当前设置的 tpx4_id, sync_header, chip_id

---

### 4. r_param - 读参数/寄存器命令

读命令支持多种子命令格式，**支持异步回调机制**。

#### 4.1 读普通寄存器 (readReg)

**功能**: 通过寄存器名称读取普通寄存器的值

**命令格式**: `r_param=readReg <registerName> [deviceId]`

**参数**:
- `registerName`: 寄存器名称（必须在 registersMap 中定义）
- `deviceId`: 可选，目标设备ID（默认: Device1）

**示例**:
```
r_param=readReg STATUS_REG
r_param=readReg VERSION_REG Device1
```

**操作流程**:
1. 从 configManager 的 registersMap 查找寄存器地址
2. 构建读取命令（RegisterConfigCommand，op_type=1）
3. 通过 UDP 发送读命令
4. 立即返回 "pending" 状态
5. 等待 UDP 响应
6. 响应到达后通过回调函数传递给 ConfigParser
7. ConfigParser 更新 Response PV，客户端收到最终结果

**立即响应**:
```json
{
  "status": "success",
  "message": "Register 'STATUS_REG' read command sent. Result will be delivered via callback."
}
```

**最终响应** (通过回调):
```json
{
  "status": "success",
  "command": "read",
  "param": "STATUS_REG",
  "value": "0x12345678"
}
```

**注意**:
- 这是异步操作，需要等待硬件响应
- 读操作固定使用 `isRead=true`
- 实际数据通过 UDP 回调机制返回

---

#### 4.2 读TPX4寄存器 (readTPX4Reg)

**功能**: 通过寄存器名称读取 TPX4 芯片寄存器的值

**命令格式**: `r_param=readTPX4Reg <registerName> [deviceId]`

**参数**:
- `registerName`: TPX4寄存器名称
- `deviceId`: 可选，目标设备ID（默认: Device1）

**示例**:
```
r_param=readTPX4Reg PixelConfig
r_param=readTPX4Reg ChipStatus Device2
```

**操作流程**: 与 readReg 类似，使用 TPX4ConfigCommand

**立即响应**:
```json
{
  "status": "success",
  "message": "TPX4 register 'PixelConfig' read command sent. Result will be delivered via callback."
}
```

**最终响应** (通过回调):
```json
{
  "status": "success",
  "command": "read",
  "param": "PixelConfig",
  "value": "0xABCD1234EF567890"
}
```

---

#### 4.3 读 configManager 运行时参数 (variable)

**功能**: 从 configManager 读取运行时参数的当前值

**命令格式**: `r_param=variable <paramName>`

**参数**:
- `paramName`: configManager 中已注册的参数名

**示例**:
```bash
r_param=variable Threshold
r_param=variable Voltage
r_param=variable DeviceMode
```

**操作**: 
1. 尝试从 paramStore 按不同类型读取（string → int32 → double → int64 → uint32）
2. 直接从内存读取，无需硬件访问
3. 返回参数值及其类型信息
4. 如果参数绑定到变量指针，返回的是实时值

**响应（字符串参数）**:
```json
{
  "status": "success",
  "param": "DeviceMode",
  "value": "HighSpeed",
  "type": "string"
}
```

**响应（整数参数）**:
```json
{
  "status": "success",
  "param": "Threshold",
  "value": 100,
  "type": "int32"
}
```

**响应（浮点参数）**:
```json
{
  "status": "success",
  "param": "Voltage",
  "value": 3.3,
  "type": "double"
}
```

**错误响应**:
```json
{
  "status": "error",
  "message": "Parameter not found in configManager: InvalidParam"
}
```

**支持的类型**:
- `string`: 字符串参数
- `int32`: 32位整数参数
- `int64`: 64位整数参数
- `double`: 双精度浮点数参数
- `uint32`: 32位无符号整数参数

**注意**: 
- 参数必须预先注册
- 返回值会包含类型信息，便于客户端正确解析
- 参数名区分大小写

---

#### 4.4 读配置参数 (从 configManager)

**功能**: 从 configManager 读取配置值（非寄存器）

**命令格式**: `r_param=<配置路径>`

**示例**:
```
r_param=Device1.TPX4.threshold
r_param=Device1.Clock.frequency
```

**操作**: 直接从内存中的 configManager 读取，无需硬件访问

**响应**:
```json
{
  "status": "success",
  "path": "Device1.TPX4.threshold",
  "value": 100
}
```

**错误响应**:
```json
{
  "status": "error",
  "message": "Parameter not found in configManager: Device1.Invalid.Path"
}
```

---

## 完整示例

### 示例 1: 系统启动流程

```bash
# 1. 初始化系统
请求: runctrl=init
响应: {"status":"success", "message":"FSM command 'init' executed."}

# 2. 加载TPX4配置
请求: w_param=loadConfigJson TPX4_Init.json Device1
响应: {"status":"success", "message":"Config file 'TPX4_Init.json' loaded for device 'Device1'."}

# 3. 配置阈值寄存器
请求: w_param=writeReg THRESHOLD 0x64
响应: {"status":"success", "message":"Register 'THRESHOLD' written successfully."}

# 4. 启动采集
请求: runctrl=start
响应: {"status":"success", "message":"FSM command 'start' executed."}
```

---

### 示例 2: 寄存器读写操作

```bash
# 1. 写入控制寄存器
请求: w_param=writeReg CONTROL_REG 0x00FF
响应: {"status":"success", "message":"Register 'CONTROL_REG' written successfully."}

# 2. 读取状态寄存器
请求: r_param=readReg STATUS_REG
立即响应: {"status":"success", "message":"Register 'STATUS_REG' read command sent..."}
最终响应: {"status":"success", "param":"STATUS_REG", "value":"0x12345678"}

# 3. TPX4芯片配置
请求: w_param=writeTPX4Reg PixelConfig 0xABCD
响应: {"status":"success", "message":"TPX4 register 'PixelConfig' written successfully."}
```

---

### 示例 3: configManager 运行时参数读写

```bash
# 前提：在代码 init() 中注册参数（通常在 rosMonitor::init 中完成）
# pConfig->addParamInt32(0, "Threshold");
# pConfig->addParamDouble(0, "Voltage");
# pConfig->addParamString(0, "DeviceMode");

# 1. 写入整数参数
请求: w_param=variable Threshold 150
响应: {"status":"success","message":"Parameter 'Threshold' set to 150"}

# 2. 读取整数参数
请求: r_param=variable Threshold
响应: {"status":"success","param":"Threshold","value":150,"type":"int32"}

# 3. 写入浮点数参数
请求: w_param=variable Voltage 3.3
响应: {"status":"success","message":"Parameter 'Voltage' set to 3.300000"}

# 4. 读取浮点数参数
请求: r_param=variable Voltage
响应: {"status":"success","param":"Voltage","value":3.3,"type":"double"}

# 5. 写入字符串参数
请求: w_param=variable DeviceMode HighSpeed
响应: {"status":"success","message":"Parameter 'DeviceMode' set to 'HighSpeed'"}

# 6. 读取字符串参数
请求: r_param=variable DeviceMode
响应: {"status":"success","param":"DeviceMode","value":"HighSpeed","type":"string"}

# 7. 写入十六进制值
请求: w_param=variable HexValue 0xFF
响应: {"status":"success","message":"Parameter 'HexValue' set to 255 (hex)"}

# 8. 包含空格的字符串值
请求: w_param=variable Description This is a test
响应: {"status":"success","message":"Parameter 'Description' set to 'This is a test'"}
```

**关键特性**:
- 参数值实时更新，如果绑定到变量指针，修改立即生效
- 自动类型识别（整数、浮点数、字符串）
- 支持十六进制整数（0x前缀）
- 可用于运行时动态调整系统参数
- 无需重启系统或重新加载配置文件

**典型应用场景**:
```bash
# 场景1: 动态调整阈值
w_param=variable Threshold 200
# 系统立即使用新阈值进行数据处理

# 场景2: 切换运行模式
w_param=variable OperationMode Debug
# 系统切换到调试模式，输出详细日志

# 场景3: 监控参数值变化
r_param=variable EventCount
# 读取当前事件计数（实时值）
```

---

### 示例 4: PV 监控

```bash
# 1. 启动温度监控 (每秒更新)
请求: {"command":"start_monitoring","params":{"pv_name":"Temperature","interval":1.0}}
响应: {"status":"success","message":"Started monitoring PV 'Temperature'"}

# 监控数据会通过 MonitorStream 字段周期性推送
MonitorStream: {"pv":"Temperature","value":25.3,"timestamp":"2025-10-15T10:30:00"}

# 2. 读取当前PV值
请求: {"command":"read_pv","params":{"name":"Temperature"}}
响应: {"status":"success","pv_name":"Temperature","value":25.3}

# 3. 停止监控
请求: {"command":"stop_monitoring","params":{"pv_name":"Temperature"}}
响应: {"status":"success","message":"Stopped monitoring PV 'Temperature'"}
```

---

## 错误处理

### 常见错误类型

#### 1. 命令格式错误
```json
{
  "status": "error",
  "message": "Invalid command format. Expected key=value."
}
```

#### 2. 未知命令
```json
{
  "status": "error",
  "message": "Unknown command key: invalid_key"
}
```

#### 3. 寄存器未找到
```json
{
  "status": "error",
  "message": "在 'registersMap' 中找不到寄存器 'INVALID_REG'。"
}
```

#### 4. 参数不足
```json
{
  "status": "error",
  "message": "Invalid writeReg format. Expected: writeReg registerName value [deviceId]"
}
```

#### 5. configManager 未初始化
```json
{
  "status": "error",
  "message": "configManager is not initialized."
}
```

#### 6. UDP 发送失败
```json
{
  "status": "error",
  "message": "Failed to send read command for register 'TEST_REG'."
}
```

---

## 技术说明

### 异步读取机制

读寄存器命令采用异步回调机制：

1. **请求阶段**: 客户端发送读命令，立即收到 "pending" 响应
2. **等待阶段**: UDP 命令发送到硬件，rosMonitor 保存回调信息
3. **响应阶段**: UDP 响应到达，触发回调
4. **结果传递**: ConfigParser::handleReadResult() 构造 JSON 并更新 Response PV
5. **客户端接收**: 客户端通过监听 Response PV 获取最终结果

### 寄存器定义要求

在 `registersMap` 中，寄存器必须包含以下字段：

**普通寄存器**:
```json
{
  "CONTROL_REG": {
    "address": "0x1000",
    "description": "Control register"
  }
}
```

**TPX4寄存器**:
```json
{
  "PixelConfig": {
    "address": "0x2000",
    "size_bits": 128,
    "description": "Pixel configuration register"
  }
}
```

### 配置文件路径

所有通过 `loadConfigJson` 加载的文件都从以下基础路径加载：
```
/home/egcs/scratch0/work/daq-v01/asynROS_monitor_conf/monitorROSApp/src/
```

---

## 附录

### A. 支持的值格式

**十六进制**: `0x1234`, `0xABCD`, `0xFF`  
**十进制**: `1234`, `100`, `255`  
**字符串**: `"config_value"` (仅用于配置路径)

### B. 默认值

- **设备ID**: `Device1`
- **监控间隔**: `1.0` 秒
- **读操作标志**: `isRead = true`
- **写操作标志**: `isRead = false`

### C. 限制

1. **单次读取**: 当前实现一次只支持一个寄存器读取请求
2. **配置文件路径**: 仅支持预定义的配置目录
3. **寄存器定义**: 所有寄存器必须预先在 registersMap 中定义

---

## 联系与支持

如有问题或需要扩展功能，请联系开发团队。

**文档版本**: 1.0  
**最后更新**: 2025-10-15

