# 位字段提取功能指南

**版本**: 1.0  
**更新日期**: 2025-10-16

---

## 概述

ConfigParser 支持从 configManager 中的整数值（如 `0xffff`）提取特定的位（bit）或位段（bit range），并将其映射到不同的 PV 字段。这对于处理位字段寄存器特别有用。

---

## 使用场景

### 典型问题

configManager 中存储的数据：
```json
{
  "TestPulseEnBottom0": {
    "ALL": "0xffff"
  }
}
```

**问题**: `0xffff` 是一个 16 位的值，但我们需要：
- 每个位对应一个独立的 PV 字段（如 `bit0`, `bit1`, ..., `bit15`）
- 或者每 4 位对应一个 PV 字段（如 `channel_group0`, `channel_group1`, ...）

**解决方案**: 使用位提取功能！

---

## 位提取方式

### 方式 1: 单位提取 (`bit_index`)

从整数值中提取单个位。

**语法**:
```json
{
  "field_name": "bit5",
  "config_path": "Device1.Register.ALL",
  "bit_index": 5
}
```

**示例**: 
- 原始值: `0xffff` (二进制: `1111111111111111`)
- 提取 bit 5: `(0xffff >> 5) & 0x1` = `1`

---

### 方式 2: 位范围提取 (`bit_range`)

从整数值中提取连续的多个位。

**语法**:
```json
{
  "field_name": "channel_group0",
  "config_path": "Device1.Register.ALL",
  "bit_range": [0, 3]
}
```

**示例**:
- 原始值: `0xABCD` (二进制: `1010101111001101`)
- 提取 bits [0:3]: `(0xABCD >> 0) & 0xF` = `0xD` = `13`
- 提取 bits [4:7]: `(0xABCD >> 4) & 0xF` = `0xC` = `12`
- 提取 bits [8:11]: `(0xABCD >> 8) & 0xF` = `0xB` = `11`
- 提取 bits [12:15]: `(0xABCD >> 12) & 0xF` = `0xA` = `10`

---

## 完整示例

### 场景: TestPulseEnBottom0

configManager 中的数据：
```json
{
  "Device1": {
    "Pulse": {
      "index5": {
        "TestPulseEnBottom0": {
          "ALL": "0xffff"
        }
      }
    }
  }
}
```

---

### 示例 1: 提取每个位到独立字段

#### 步骤 1: 定义 PV 结构

**文件**: `bitfield_pv_config.json`
```json
{
  "pvs": [
    {
      "name": "TestPulseEnBottom0",
      "type": "structure",
      "fields": {
        "bit0": "int",
        "bit1": "int",
        "bit2": "int",
        "bit3": "int",
        "bit4": "int",
        "bit5": "int",
        "bit6": "int",
        "bit7": "int",
        "bit8": "int",
        "bit9": "int",
        "bit10": "int",
        "bit11": "int",
        "bit12": "int",
        "bit13": "int",
        "bit14": "int",
        "bit15": "int"
      }
    }
  ]
}
```

#### 步骤 2: 定义位映射

**文件**: `bitfield_pv_mapping.json`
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
        // ... 其他 14 个位
        {
          "field_name": "bit15",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_index": 15,
          "update_interval": 0.5
        }
      ]
    }
  ]
}
```

#### 结果

当 configManager 中 `TestPulseEnBottom0.ALL = 0xffff` 时：
```bash
pvget TestPulseEnBottom0
# 输出:
# TestPulseEnBottom0
#   bit0: 1
#   bit1: 1
#   bit2: 1
#   bit3: 1
#   bit4: 1
#   bit5: 1
#   bit6: 1
#   bit7: 1
#   bit8: 1
#   bit9: 1
#   bit10: 1
#   bit11: 1
#   bit12: 1
#   bit13: 1
#   bit14: 1
#   bit15: 1
```

当 configManager 中 `TestPulseEnBottom0.ALL = 0x00F0` 时：
```bash
pvget TestPulseEnBottom0
# 输出:
# TestPulseEnBottom0
#   bit0: 0
#   bit1: 0
#   bit2: 0
#   bit3: 0
#   bit4: 1  ← bits 4-7 = 0xF
#   bit5: 1
#   bit6: 1
#   bit7: 1
#   bit8: 0
#   ...
```

---

### 示例 2: 按组提取位（每 4 位一组）

#### 步骤 1: 定义 PV 结构

**文件**: `bitfield_pv_config.json`
```json
{
  "pvs": [
    {
      "name": "TestPulseEnBottom0_Grouped",
      "type": "structure",
      "fields": {
        "channel_group0": "int",
        "channel_group1": "int",
        "channel_group2": "int",
        "channel_group3": "int"
      }
    }
  ]
}
```

#### 步骤 2: 定义位范围映射

**文件**: `bitfield_pv_mapping.json`
```json
{
  "mappings": [
    {
      "pv_name": "TestPulseEnBottom0_Grouped",
      "fields": [
        {
          "field_name": "channel_group0",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_range": [0, 3],
          "update_interval": 0.5
        },
        {
          "field_name": "channel_group1",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_range": [4, 7],
          "update_interval": 0.5
        },
        {
          "field_name": "channel_group2",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_range": [8, 11],
          "update_interval": 0.5
        },
        {
          "field_name": "channel_group3",
          "config_path": "Device1.Pulse.index5.TestPulseEnBottom0.ALL",
          "bit_range": [12, 15],
          "update_interval": 0.5
        }
      ]
    }
  ]
}
```

#### 结果

当 configManager 中 `TestPulseEnBottom0.ALL = 0xABCD` 时：
```bash
pvget TestPulseEnBottom0_Grouped
# 输出:
# TestPulseEnBottom0_Grouped
#   channel_group0: 13  (0xD, bits 0-3)
#   channel_group1: 12  (0xC, bits 4-7)
#   channel_group2: 11  (0xB, bits 8-11)
#   channel_group3: 10  (0xA, bits 12-15)
```

---

## 配置参数说明

### `bit_index` (整数)

**含义**: 要提取的单个位的索引（0-31）

**用法**:
```json
{
  "field_name": "enable_flag",
  "config_path": "Device1.Control.Flags",
  "bit_index": 3
}
```

**提取算法**:
```
extracted_value = (raw_value >> bit_index) & 0x1
```

---

### `bit_range` (数组 [start, end])

**含义**: 要提取的连续位范围

**参数**:
- `start`: 起始位索引（包含，0-31）
- `end`: 结束位索引（包含，0-31）

**用法**:
```json
{
  "field_name": "channel_id",
  "config_path": "Device1.Control.Config",
  "bit_range": [8, 15]
}
```

**提取算法**:
```
num_bits = end - start + 1
mask = (1 << num_bits) - 1
extracted_value = (raw_value >> start) & mask
```

---

## 位编号规则

### 小端序（LSB First）

位编号从右到左（从低位到高位）：

```
十六进制:  0xABCD
二进制:    1010 1011 1100 1101
位索引:    ↑              ↑
          15              0

bit 0:     1  (最低位, LSB)
bit 1:     0
bit 2:     1
bit 3:     1
...
bit 12:    1
bit 13:    0
bit 14:    1
bit 15:    0  (最高位, MSB)
```

### 位范围示例

对于 `0xABCD`:
- `bit_range: [0, 3]` → `1101` = `0xD` = `13`
- `bit_range: [4, 7]` → `1100` = `0xC` = `12`
- `bit_range: [8, 11]` → `1011` = `0xB` = `11`
- `bit_range: [12, 15]` → `1010` = `0xA` = `10`

---

## 高级用法

### 混合使用位提取和普通映射

在同一个 PV 中，可以混合使用位提取字段和普通映射字段：

```json
{
  "pv_name": "DeviceStatus",
  "fields": [
    {
      "field_name": "enable_bit",
      "config_path": "Device1.Control.Flags",
      "bit_index": 0
    },
    {
      "field_name": "ready_bit",
      "config_path": "Device1.Control.Flags",
      "bit_index": 1
    },
    {
      "field_name": "temperature",
      "config_path": "Device1.Sensors.Temperature",
      "update_interval": 1.0
    },
    {
      "field_name": "voltage",
      "config_path": "Device1.Sensors.Voltage",
      "update_interval": 1.0
    }
  ]
}
```

---

### 多源位提取

不同字段可以从不同的 configManager 路径提取位：

```json
{
  "pv_name": "SystemFlags",
  "fields": [
    {
      "field_name": "device1_enable",
      "config_path": "Device1.Control.Flags",
      "bit_index": 0
    },
    {
      "field_name": "device2_enable",
      "config_path": "Device2.Control.Flags",
      "bit_index": 0
    },
    {
      "field_name": "master_enable",
      "config_path": "System.Control.Flags",
      "bit_index": 0
    }
  ]
}
```

---

## 支持的数据格式

### 输入格式（configManager 中）

位提取功能支持以下格式的输入：

1. **十六进制字符串**: `"0xffff"`, `"0xABCD"`, `"0X1234"`
2. **十进制字符串**: `"65535"`, `"43981"`, `"4660"`

### 输出类型（PV 字段）

提取的位值可以存储为：

- `int`: 整数类型（推荐用于位和小位范围）
- `long`: 长整数类型（用于大位范围）
- `double`: 浮点数类型（自动转换）
- `string`: 字符串类型（自动转换为字符串）

---

## 性能考虑

### 更新频率

位提取是在后台线程中进行的，对性能影响很小：

```json
{
  "update_interval": 0.1  // 100ms，适合快速变化的位字段
}
```

```json
{
  "update_interval": 2.0  // 2秒，适合慢速变化的配置位
}
```

### 优化建议

1. **共享相同路径**: 多个字段从同一路径提取位时，只读取一次
2. **合理分组**: 使用 `bit_range` 可以减少字段数量
3. **适当间隔**: 根据实际变化频率设置 `update_interval`

---

## 故障排查

### 问题 1: 提取的位值始终为 0

**可能原因**:
- configManager 路径错误
- 值格式不正确（非数字）
- bit_index 超出范围

**解决方法**:
```bash
# 检查日志
grep "ConfigParser" /path/to/logfile

# 验证 configManager 中的值
r_param=variable Device1.Pulse.index5.TestPulseEnBottom0.ALL
```

---

### 问题 2: bit_range 提取值不对

**可能原因**:
- bit_start 和 bit_end 顺序错误
- 位范围超出 32 位

**解决方法**:
- 确保 `bit_start <= bit_end`
- 确保 `bit_end <= 31`

---

## 日志示例

成功加载位映射时的日志：

```
[ConfigParser] Loading PV mapping from: /path/to/bitfield_pv_mapping.json
[ConfigParser] Field 'bit0' uses bit extraction: bit 0
[ConfigParser] Field 'bit1' uses bit extraction: bit 1
[ConfigParser] Field 'channel_group0' uses bit extraction: bits [0:3]
[ConfigParser] Field 'channel_group1' uses bit extraction: bits [4:7]
[ConfigParser] Loaded mapping for PV: TestPulseEnBottom0 (type: structure)
[ConfigParser] Successfully loaded 2 PV mappings
```

---

## 参考资料

### 位操作基础

```cpp
// 提取单个位
value = (raw_value >> bit_index) & 0x1;

// 提取位范围
int num_bits = end - start + 1;
uint32_t mask = (1U << num_bits) - 1;
value = (raw_value >> start) & mask;
```

### 示例配置文件位置

- `examples/bitfield_pv_config.json` - PV 定义示例
- `examples/bitfield_pv_mapping.json` - 位映射示例

---

## 总结

✅ **支持两种提取方式**: 单位提取（`bit_index`）和位范围提取（`bit_range`）  
✅ **自动类型转换**: 支持十六进制和十进制输入  
✅ **灵活映射**: 可以将多个位映射到不同的 PV 字段  
✅ **高性能**: 后台自动更新，不阻塞主线程  
✅ **易于使用**: 只需在 JSON 配置文件中添加位提取参数

位提取功能使得处理寄存器位字段变得简单直观，无需编写额外的代码！



