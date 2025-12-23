# Variable 命令功能总结

**新增日期**: 2025-10-15  
**版本**: 1.0

---

## 概述

为 ConfigParser 添加了 `variable` 命令前缀，用于直接读写存储在 configManager 中的运行时参数。这些参数通常存储的是实际变量的指针，因此修改会立即反映到运行时系统。

---

## 核心功能

### 1. 写入运行时参数

**命令格式**: `w_param=variable <paramName> <value>`

**特性**:
- ✅ 自动类型识别（int32, double, string）
- ✅ 支持十六进制整数（0x前缀）
- ✅ 字符串值可以包含空格
- ✅ 修改立即生效（如果参数绑定到变量指针）
- ✅ 自动触发参数回调（callback=1）

**类型识别规则**:
```
0x... / 0X...        → int32 (十六进制)
纯数字 (100, -50)    → int32 (整数)
包含小数点 (3.14)    → double (浮点数)
其他                 → string (字符串)
```

---

### 2. 读取运行时参数

**命令格式**: `r_param=variable <paramName>`

**特性**:
- ✅ 自动检测参数类型
- ✅ 返回值包含类型信息
- ✅ 支持多种数据类型（string, int32, int64, double, uint32）
- ✅ 直接从内存读取，无需硬件访问
- ✅ 如果参数绑定到变量指针，返回实时值

**查找顺序**:
```
1. string
2. int32
3. double
4. int64
5. uint32
```

---

## 使用示例

### 基本操作

```bash
# 写入整数
w_param=variable Threshold 100
# 响应: {"status":"success","message":"Parameter 'Threshold' set to 100"}

# 读取整数
r_param=variable Threshold
# 响应: {"status":"success","param":"Threshold","value":100,"type":"int32"}

# 写入浮点数
w_param=variable Voltage 3.3

# 写入字符串
w_param=variable DeviceMode HighSpeed

# 写入十六进制
w_param=variable Config 0xFF
# 响应: {"status":"success","message":"Parameter 'Config' set to 255 (hex)"}

# 包含空格的字符串
w_param=variable Description This is a test value
```

---

## 与其他命令的区别

### variable vs. 直接配置路径

| 特性 | variable | 配置路径 (Device1.xxx) |
|------|----------|------------------------|
| **数据源** | configManager paramStore | configManager 配置树 |
| **修改方式** | 直接修改内存中的变量 | 修改配置树节点 |
| **是否立即生效** | 是（如果绑定指针） | 取决于实现 |
| **类型信息** | 返回明确类型 | 返回 JSON 值 |
| **参数注册** | 必须预先注册 | 从配置文件加载 |
| **用途** | 运行时参数调整 | 配置数据读取 |

### variable vs. 寄存器命令

| 特性 | variable | writeReg/readReg |
|------|----------|------------------|
| **目标** | 内存中的变量 | 硬件寄存器 |
| **访问方式** | 直接内存访问 | UDP 通信 |
| **速度** | 快速（纳秒级） | 慢速（毫秒级） |
| **是否异步** | 否 | 是（读操作） |
| **依赖硬件** | 否 | 是 |

---

## 实现细节

### 代码位置

**文件**: `monitorROSApp/src/rosMonitor.cpp`

**函数**: `rosMonitor::deviceCtrl()`

**写入逻辑** (W_PARAM 分支):
```cpp
if (value.find("variable ") == 0) {
    // 1. 解析参数名和值
    // 2. 自动识别类型
    // 3. 调用对应的 setParamXXX()
    // 4. 返回结果
}
```

**读取逻辑** (R_PARAM 分支):
```cpp
if (value.find("variable ") == 0) {
    // 1. 解析参数名
    // 2. 按顺序尝试不同类型的 getParamXXX()
    // 3. 返回值和类型信息
}
```

### 调用的 configManager API

**写入**:
- `setParamInt32(devIdx, paramKey, value, callback)`
- `setParamDouble(devIdx, paramKey, value, callback)`
- `setParamString(devIdx, paramKey, value, callback)`

**读取**:
- `getParamString(devIdx, paramKey, value)`
- `getParamInt32(devIdx, paramKey, value)`
- `getParamDouble(devIdx, paramKey, value)`
- `getParamInt64(devIdx, paramKey, value)`
- `getParamUInt32Digital(devIdx, paramKey, value, mask)`

**参数**:
- `devIdx`: 固定为 0
- `callback`: 固定为 1（自动触发回调）

---

## 使用前提

### 1. 参数必须预先注册

在 `rosMonitor::init()` 或其他初始化函数中注册：

```cpp
// 注册整数参数
pConfig->addParamInt32(0, "Threshold");

// 注册浮点数参数
pConfig->addParamDouble(0, "Voltage");

// 注册字符串参数
pConfig->addParamString(0, "DeviceMode");
```

### 2. 可选：绑定到实际变量

如果希望参数值与实际变量同步，需要在代码中建立绑定：

```cpp
// 示例（具体实现依赖于 asynPortDriver）
int threshold = 100;
pConfig->setParamInt32(0, "Threshold", threshold);

// 后续通过 variable 命令修改会立即反映到 threshold 变量
```

---

## 典型应用场景

### 场景 1: 动态调整算法参数

```bash
# 调整数据处理阈值
w_param=variable Threshold 200

# 系统立即使用新阈值，无需重启
```

### 场景 2: 切换运行模式

```bash
# 切换到调试模式
w_param=variable OperationMode Debug

# 系统输出详细日志
```

### 场景 3: 监控系统状态

```bash
# 读取事件计数
r_param=variable EventCount
# 响应: {"status":"success","param":"EventCount","value":12345,"type":"int32"}

# 读取当前状态
r_param=variable SystemStatus
# 响应: {"status":"success","param":"SystemStatus","value":"Running","type":"string"}
```

### 场景 4: 批量参数配置

```bash
# 设置一组参数
w_param=variable Threshold 150
w_param=variable Voltage 3.3
w_param=variable DeviceMode Continuous
w_param=variable EnableFilter true

# 验证设置
r_param=variable Threshold
r_param=variable Voltage
```

---

## 错误处理

### 常见错误

1. **参数未注册**
```json
{
  "status": "error",
  "message": "Failed to set parameter 'UnknownParam'. Parameter may not exist."
}
```

2. **参数名错误**
```json
{
  "status": "error",
  "message": "Parameter not found in configManager: WrongName"
}
```

3. **格式错误**
```json
{
  "status": "error",
  "message": "Invalid variable format. Expected: variable <paramPath> <value>"
}
```

---

## 注意事项

### ⚠️ 重要提示

1. **参数名区分大小写**: `Threshold` ≠ `threshold`
2. **必须预先注册**: 使用前必须调用 `addParamXXX()`
3. **类型自动识别**: 写入时自动判断，可能与预期类型不同
4. **字符串包含空格**: 无需引号，值后的所有内容都是字符串
5. **设备索引固定**: 当前实现固定使用 `devIdx = 0`

### ✅ 最佳实践

1. **命名规范**: 使用清晰、描述性的参数名
2. **类型一致**: 确保读写使用相同的类型
3. **验证修改**: 写入后立即读取验证
4. **错误检查**: 始终检查响应状态
5. **文档记录**: 记录所有注册的参数及其用途

---

## 性能特性

### 优势

- ✅ **快速**: 直接内存访问，无需硬件通信
- ✅ **实时**: 修改立即生效（如果绑定指针）
- ✅ **简单**: 无需加载配置文件或操作寄存器
- ✅ **类型安全**: 返回明确的类型信息

### 限制

- ❌ 仅支持单一设备索引（devIdx=0）
- ❌ 参数必须预先注册，无法动态创建
- ❌ 不支持复杂数据结构（数组、对象等）
- ❌ 字符串值长度受限（取决于 configManager 实现）

---

## 扩展可能性

### 未来改进方向

1. **多设备支持**: 允许指定 deviceId
```bash
w_param=variable Device2.Threshold 100
```

2. **批量操作**: 一次设置多个参数
```json
{
  "command": "set_variables",
  "params": {
    "Threshold": 100,
    "Voltage": 3.3,
    "Mode": "HighSpeed"
  }
}
```

3. **参数订阅**: 监控参数变化并推送
```bash
subscribe_variable Threshold
# 参数变化时自动推送通知
```

4. **类型强制**: 指定期望的类型
```bash
w_param=variable:int32 Threshold 100
```

---

## 总结

`variable` 命令提供了一种简单、快速的方式来读写 configManager 中的运行时参数，特别适合：

- 🎯 动态调整系统参数
- 🎯 监控运行时状态
- 🎯 快速配置测试
- 🎯 无需重启的参数修改

与寄存器命令和配置文件命令配合使用，可以实现灵活的系统控制和监控。

---

**文档版本**: 1.0  
**最后更新**: 2025-10-15




