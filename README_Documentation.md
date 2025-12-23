# ConfigParser 文档索引

本目录包含 ConfigParser 系统的完整文档。

---

## 📚 主要文档

### 1. ConfigParser 命令参考（完整版）
**文件**: `ConfigParser_Command_Reference.md`

**内容**:
- PV 配置（从 JSON 文件创建 PV）
- 元命令（write_pv, read_pv, 监控命令）
- 业务命令（运行控制、序列命令、参数读写、寄存器操作）
- 完整示例和错误处理

**适用人群**: 需要详细了解所有功能的用户

---

### 2. ConfigParser 快速参考
**文件**: `ConfigParser_Quick_Reference.md`

**内容**:
- 命令速查表
- 常用场景示例
- 简明语法说明

**适用人群**: 已熟悉 ConfigParser，需要快速查询命令格式的用户

---

### 3. 位字段提取功能指南
**文件**: `Bitfield_Extraction_Guide.md`

**内容**:
- 位提取功能详细说明
- 单位提取和位范围提取
- 完整配置示例
- 位操作算法说明
- 故障排查指南

**适用人群**: 需要处理位字段寄存器（如 `0xffff`）的用户

---

### 4. Variable 命令总结
**文件**: `Variable_Command_Summary.md`

**内容**:
- `variable` 命令详细说明
- 运行时参数读写
- 自动类型识别
- 使用示例

**适用人群**: 需要直接操作 configManager 运行时参数的用户

---

### 5. 位字段功能实现总结
**文件**: `Bitfield_Feature_Summary.md`

**内容**:
- 位提取功能的代码实现细节
- 修改的文件和函数
- 测试建议
- 性能分析

**适用人群**: 开发人员和维护人员

---

## 📁 示例配置文件

### PV 配置示例
**目录**: `examples/`

- **`bitfield_pv_config.json`**: 位字段 PV 定义示例
- **`bitfield_pv_mapping.json`**: 位字段映射配置示例

---

## 🎯 快速导航

### 我想...

#### 创建新的 PV
→ 阅读 `ConfigParser_Command_Reference.md` - "PV 配置 (从JSON文件)"

#### 从寄存器位字段创建 PV
→ 阅读 `Bitfield_Extraction_Guide.md`  
→ 参考 `examples/bitfield_pv_config.json`

#### 读写寄存器
→ 阅读 `ConfigParser_Quick_Reference.md` - "写命令" 和 "读命令"

#### 操作 configManager 运行时参数
→ 阅读 `Variable_Command_Summary.md`

#### 了解所有可用命令
→ 阅读 `ConfigParser_Command_Reference.md`

#### 快速查询命令格式
→ 使用 `ConfigParser_Quick_Reference.md`

---

## 📖 使用流程

### 新手入门

1. **第一步**: 阅读 `ConfigParser_Command_Reference.md` 的"概述"部分
2. **第二步**: 查看 `ConfigParser_Quick_Reference.md` 了解命令格式
3. **第三步**: 根据需求选择相应的功能文档

### 配置 PV

1. **标准 PV**: 
   - 创建 PV 定义文件（参考 `ConfigParser_Command_Reference.md` 中的示例）
   - 创建 PV 映射文件
   - 在 ConfigParser 构造时指定文件路径

2. **位字段 PV**:
   - 阅读 `Bitfield_Extraction_Guide.md`
   - 参考 `examples/bitfield_pv_config.json` 和 `examples/bitfield_pv_mapping.json`
   - 在映射文件中添加 `bit_index` 或 `bit_range` 参数

### 发送命令

1. **JSON 格式命令**（元命令）:
   ```json
   {"command":"write_pv","params":{"name":"PV名","value":值}}
   ```

2. **键值对格式命令**（业务命令）:
   ```
   w_param=variable Device1.Temperature 25.5
   r_param=readReg TEST_REG
   ```

---

## 🔍 功能特性

### ✅ PV 管理
- 从 JSON 文件自动创建 PV
- 支持标量和结构体类型
- 自动映射到 configManager

### ✅ 位字段提取
- 单位提取（`bit_index`）
- 位范围提取（`bit_range`）
- 支持十六进制和十进制输入

### ✅ 寄存器操作
- 写普通寄存器（`writeReg`）
- 读普通寄存器（`readReg`）
- 写 TPX4 寄存器（`writeTPX4Reg`）
- 读 TPX4 寄存器（`readTPX4Reg`）

### ✅ 运行时参数
- 读写 configManager 参数（`variable`）
- 自动类型识别
- 支持多种数据类型

### ✅ 监控功能
- 开始/停止 PV 监控
- 自定义监控间隔
- 后台自动更新

---

## 📝 配置文件格式

### PV 定义文件格式
```json
{
  "pvs": [
    {
      "name": "PV名称",
      "type": "scalar|structure",
      "scalar_type": "类型",
      "fields": {"字段名": "类型"}
    }
  ]
}
```

### PV 映射文件格式
```json
{
  "mappings": [
    {
      "pv_name": "PV名称",
      "config_path": "configManager路径",
      "update_interval": 1.0,
      "fields": [
        {
          "field_name": "字段名",
          "config_path": "路径",
          "bit_index": 0,
          "bit_range": [0, 3],
          "update_interval": 0.5
        }
      ]
    }
  ]
}
```

---

## 🆘 故障排查

### PV 未创建
1. 检查日志：`grep "ConfigParser" /path/to/logfile`
2. 验证 JSON 文件格式
3. 确认文件路径正确

### 位提取值不对
1. 验证 configManager 中的值：`r_param=variable <path>`
2. 检查 `bit_index` 或 `bit_range` 参数
3. 确认位编号（0-31）

### 命令执行失败
1. 检查命令格式
2. 验证参数名称和路径
3. 查看响应消息中的错误信息

---

## 📞 联系与反馈

如有问题或建议，请联系开发团队。

---

**最后更新**: 2025-10-16  
**版本**: 1.0



