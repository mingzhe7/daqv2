# ConfigParser 快速参考

---

## 📋 PV 配置文件 (启动时加载)

### PV 定义文件 (pv_config.json)
```json
{
  "pvs": [
    {"name": "Temperature", "type": "scalar", "scalar_type": "double"},
    {"name": "Status", "type": "structure", "fields": {"running": "int", "count": "long"}}
  ]
}
```

### PV 映射文件 (pv_mapping.json)
```json
{
  "mappings": [
    {"pv_name": "Temperature", "config_path": "Device1.Temp", "update_interval": 1.0},
    {"pv_name": "Status", "fields": [
      {"field_name": "running", "config_path": "Device1.Running", "update_interval": 0.5}
    ]}
  ]
}
```

### 位字段提取 (Bitfield Extraction)
```json
{
  "mappings": [
    {"pv_name": "Bits", "fields": [
      {"field_name": "bit0", "config_path": "Device1.Reg.ALL", "bit_index": 0},
      {"field_name": "group0", "config_path": "Device1.Reg.ALL", "bit_range": [0, 3]}
    ]}
  ]
}
```

**说明**: 
- ConfigParser 启动时自动从这些文件创建 PV 并建立与 configManager 的映射
- 支持从整数值（如 `0xffff`）中提取特定的位或位段

**详细文档**: 
- PV 配置: `ConfigParser_Command_Reference.md` - "PV 配置 (从JSON文件)"
- 位提取: `Bitfield_Extraction_Guide.md`

---

## 命令速查表

### 元命令 (JSON 格式)

| 命令 | 格式 | 说明 |
|------|------|------|
| **write_pv** | `{"command":"write_pv","params":{"name":"PV名","value":值}}` | 写PV值 |
| **read_pv** | `{"command":"read_pv","params":{"name":"PV名"}}` | 读PV值 |
| **start_monitoring** | `{"command":"start_monitoring","params":{"pv_name":"PV名","interval":秒}}` | 开始监控 |
| **stop_monitoring** | `{"command":"stop_monitoring","params":{"pv_name":"PV名"}}` | 停止监控 |

---

### 业务命令 (键值对格式)

#### 1. 运行控制 (runctrl)

```bash
runctrl=init    # 初始化系统
runctrl=start   # 启动采集
runctrl=stop    # 停止采集
```

#### 2. 序列命令 (seq_command)

```bash
seq_command=序列名称
```

#### 3. 写命令 (w_param)

| 子命令 | 格式 | 示例 |
|--------|------|------|
| **写运行时参数** | `w_param=variable <参数名> <值>` | `w_param=variable Threshold 100` |
| **加载配置** | `w_param=loadConfigJson <文件名> [设备ID]` | `w_param=loadConfigJson TPX_Init.json Device1` |
| **写普通寄存器** | `w_param=writeReg <寄存器名> <值> [设备ID]` | `w_param=writeReg CONTROL_REG 0x1234` |
| **写TPX4寄存器** | `w_param=writeTPX4Reg <寄存器名> <值> [设备ID]` | `w_param=writeTPX4Reg PixelConfig 0xABCD` |

#### 4. 读命令 (r_param) - 异步操作

| 子命令 | 格式 | 示例 |
|--------|------|------|
| **读运行时参数** | `r_param=variable <参数名>` | `r_param=variable Threshold` |
| **读普通寄存器** | `r_param=readReg <寄存器名> [设备ID]` | `r_param=readReg STATUS_REG` |
| **读TPX4寄存器** | `r_param=readTPX4Reg <寄存器名> [设备ID]` | `r_param=readTPX4Reg ChipStatus` |
| **读配置参数** | `r_param=<配置路径>` | `r_param=Device1.TPX4.threshold` |

---

## 典型使用场景

### 场景 1: 启动系统

```bash
# 步骤 1: 初始化
runctrl=init

# 步骤 2: 加载配置
w_param=loadConfigJson TPX_Init.json Device1

# 步骤 3: 启动
runctrl=start
```

### 场景 2: 配置寄存器

```bash
# 写入阈值
w_param=writeReg THRESHOLD 0x64

# 写入控制寄存器
w_param=writeReg CONTROL_REG 0xFF

# 配置TPX4像素
w_param=writeTPX4Reg PixelConfig 0xABCD1234
```

### 场景 3: 读取状态

```bash
# 读取版本号
r_param=readReg VERSION_REG
# 响应: {"status":"success","param":"VERSION_REG","value":"0x00010002"}

# 读取芯片状态
r_param=readTPX4Reg ChipStatus
# 响应: {"status":"success","param":"ChipStatus","value":"0x12345678"}
```

### 场景 4: 运行时参数调整

```bash
# 前提：参数已在代码中注册

# 修改整数参数
w_param=variable Threshold 150
# 响应: {"status":"success","message":"Parameter 'Threshold' set to 150"}

# 读取当前值
r_param=variable Threshold
# 响应: {"status":"success","param":"Threshold","value":150,"type":"int32"}

# 修改浮点数参数
w_param=variable Voltage 3.3

# 修改字符串参数
w_param=variable Mode Debug

# 使用十六进制
w_param=variable Config 0xFF
```

### 场景 5: PV 监控

```bash
# 开始监控温度 (每0.5秒)
{"command":"start_monitoring","params":{"pv_name":"Temperature","interval":0.5}}

# 读取当前值
{"command":"read_pv","params":{"name":"Temperature"}}

# 停止监控
{"command":"stop_monitoring","params":{"pv_name":"Temperature"}}
```

---

## 响应格式

### 成功响应

```json
{
  "status": "success",
  "message": "操作描述"
}
```

### 读取成功响应 (带数据)

```json
{
  "status": "success",
  "param": "参数名",
  "value": "读取的值"
}
```

### 错误响应

```json
{
  "status": "error",
  "message": "错误描述"
}
```

### 异步操作响应

```json
{
  "status": "success",
  "message": "命令已发送，结果将通过回调返回"
}
```

---

## 注意事项

### ⚠️ 重要提示

1. **异步读取**: 所有读寄存器命令都是异步的，需等待 UDP 响应
2. **寄存器定义**: 寄存器名称必须在 `registersMap` 中预先定义
3. **设备ID默认值**: 如不指定，默认为 `Device1`
4. **值格式**: 支持十进制和十六进制 (0x前缀)
5. **单次读取**: 当前版本一次只支持一个读取请求

### ✅ 最佳实践

- 写操作后建议读回验证
- 异步读取时注意等待响应
- 配置文件加载后等待确认再执行后续操作
- 关键操作前先检查系统状态

---

## 错误码速查

| 错误信息 | 原因 | 解决方法 |
|----------|------|----------|
| Invalid command format | 命令格式不正确 | 检查 key=value 格式 |
| Unknown command key | 命令键不存在 | 使用正确的命令键 |
| Parameter not found | 寄存器/参数未定义 | 检查 registersMap 配置 |
| configManager not initialized | 配置管理器未初始化 | 先执行 init 命令 |
| rbcpConfig not initialized | RBCP未初始化 | 检查系统初始化流程 |
| Failed to send command | UDP发送失败 | 检查网络连接 |

---

## 配置要求

### registersMap 示例

```json
{
  "registersMap": {
    "CONTROL_REG": {
      "address": "0x1000",
      "description": "Control register"
    },
    "STATUS_REG": {
      "address": "0x1004",
      "description": "Status register"
    },
    "PixelConfig": {
      "address": "0x2000",
      "size_bits": 128,
      "description": "TPX4 pixel configuration"
    }
  }
}
```

### 必需字段

- **普通寄存器**: `address`
- **TPX4寄存器**: `address`, `size_bits`

---

## 命令优先级

1. **元命令** (JSON格式) - ConfigParser 直接处理
2. **业务命令** (键值对) - 转发给 rosMonitor
   - `runctrl` - 运行控制
   - `seq_command` - 序列命令
   - `w_param` - 写操作
   - `r_param` - 读操作

---

**快速参考版本**: 1.0  
**完整文档**: 请参阅 `ConfigParser_Command_Reference.md`

