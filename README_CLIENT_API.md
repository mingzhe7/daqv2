# TPX4 客户端 API 文档索引

**TPX4 数据采集系统 - 客户端接口完整文档**

---

## 📚 文档目录

### 1. 快速开始

**文件**: [`QUICK_REFERENCE.md`](QUICK_REFERENCE.md)

**适用于**: 有经验的用户，需要快速查找命令语法

**包含内容**:
- 连接信息速查
- 命令格式速查表
- 常用命令示例
- Python 最小示例
- 调试技巧

---

### 2. 完整 API 文档

**文件**: [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md)

**适用于**: 需要全面了解接口的开发者

**包含内容**:
- 系统架构概述
- 网络配置详解
- 客户端工具安装指南
- PV 接口完整说明
- 5 种命令类型详解
- Python/C++ 编程接口
- 故障排查指南

---

### 3. GUI 兼容性说明

**文件**: [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md)

**适用于**: 使用现有 EPICS GUI 的开发者

**包含内容**:
- 与现有 GUI 客户端的兼容性对比
- 方法映射表
- 代码迁移指南
- 集成方案
- 常见问题解答

---

### 4. Python 客户端示例

**文件**: [`examples/tpx4_client.py`](examples/tpx4_client.py)

**适用于**: Python 开发者

**功能**:
- 完整的 TPX4Client 类实现
- 命令行接口
- 所有 5 种命令的封装
- 异步消息监控
- 详细的使用示例

**快速使用**:
```bash
# 查看帮助
python examples/tpx4_client.py --help

# 运行完整工作流程
python examples/tpx4_client.py --workflow

# 发送单个命令
python examples/tpx4_client.py --init
python examples/tpx4_client.py --command "runctrl=start"
```

---

## 🚀 快速开始（30 秒）

### 命令行方式

```bash
# 1. 查看 PV
pvinfo TPX4:Control

# 2. 发送命令
pvput TPX4:Control Request='runctrl=init'

# 3. 查看响应
pvget TPX4:Control.Response
```

### Python 方式

```python
from p4p.client.thread import Context
ctx = Context('pva')

# 发送命令
ctx.put('TPX4:Control', {'Request': 'runctrl=init'})

# 获取响应
response = ctx.get('TPX4:Control.Response')
print(response)
```

---

## 📖 学习路径

### 初学者

1. 阅读 [`QUICK_REFERENCE.md`](QUICK_REFERENCE.md) - 了解基本概念
2. 尝试命令行工具 (`pvput`, `pvget`)
3. 运行 Python 示例：`python examples/tpx4_client.py --workflow`

### 中级用户

1. 阅读 [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md) - 理解完整接口
2. 学习 5 种命令类型的详细用法
3. 编写自己的 Python 脚本

### 高级用户

1. 阅读 [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md) - 了解架构
2. 集成到现有系统
3. 扩展功能或贡献代码

---

## 🎯 按任务查找文档

### 我想...

#### 发送一个简单的命令
→ [`QUICK_REFERENCE.md`](QUICK_REFERENCE.md) - 命令速查表

#### 理解所有命令类型
→ [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md) - 命令参考章节

#### 用 Python 编程
→ [`examples/tpx4_client.py`](examples/tpx4_client.py) - 完整示例

#### 集成到现有 GUI
→ [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md) - 集成方案

#### 解决连接问题
→ [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md) - 故障排查章节

#### 了解与后端的兼容性
→ [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md) - 兼容性对比

---

## 📋 命令类型一览

### 1. 运行控制 (`runctrl`)
```bash
pvput TPX4:Control Request='runctrl=init'
pvput TPX4:Control Request='runctrl=start'
pvput TPX4:Control Request='runctrl=stop'
```

### 2. 序列执行 (`seq_command`)
```bash
pvput TPX4:Control Request='seq_command=Device1.TPX.Init'
```

### 3. 写参数 (`w_param`)
```bash
# 写寄存器
pvput TPX4:Control Request='w_param=write CTRL_REG 0x0001'

# 写变量
pvput TPX4:Control Request='w_param=variable Device1.threshold 100'
```

### 4. 读参数 (`r_param`) - 异步
```bash
# 读寄存器
pvput TPX4:Control Request='r_param=read CTRL_REG'

# 读变量
pvput TPX4:Control Request='r_param=variable Device1.threshold'

# 监控结果
pvmonitor TPX4:Control.MonitorStream
```

### 5. 加载配置 (`config`)
```bash
pvput TPX4:Control Request='config=loadConfig device_config.json Device1'
```

---

## 🔧 依赖安装

### EPICS Base 命令行工具

```bash
# Ubuntu/Debian
sudo apt-get install epics-dev

# 或从源码编译
wget https://epics-controls.org/download/base/base-7.0.9.tar.gz
tar -xzf base-7.0.9.tar.gz
cd base-7.0.9 && make
export PATH=$PATH:$(pwd)/bin/$(uname -m)-linux
```

### Python p4p 库

```bash
# 使用 pip
pip install p4p

# 或使用 conda
conda install -c conda-forge p4p
```

---

## 📊 系统架构

```
┌─────────────────────┐
│  客户端应用         │
│  - 命令行工具       │
│  - Python 脚本      │
│  - GUI 界面         │
└──────────┬──────────┘
           │ pvAccess (端口 5075)
           ↓
┌─────────────────────┐
│  EPICS IOC          │
│  - TPX4:Control PV  │
│  - ConfigParser     │
└──────────┬──────────┘
           │
           ↓
┌─────────────────────┐
│  rosMonitor         │
│  - deviceCtrl()     │
│  - 5种命令处理      │
└──────────┬──────────┘
           │
           ↓
┌─────────────────────┐
│  硬件设备 (TPX4)    │
└─────────────────────┘
```

---

## ⚠️ 重要提示

### pvput 语法注意事项

❌ **错误** （会超时）:
```bash
pvput TPX4:Control.Request 'command'
```

✅ **正确**:
```bash
pvput TPX4:Control Request='command'
```

### 异步命令

读取命令（`r_param`）是异步的，结果通过 `MonitorStream` 返回：

```bash
# 1. 发送读取命令
pvput TPX4:Control Request='r_param=read CTRL_REG'

# 2. 监控结果
pvmonitor TPX4:Control.MonitorStream
```

---

## 🔗 相关资源

### 官方文档

- [EPICS 官网](https://epics-controls.org/)
- [pvAccess 协议](https://epics-controls.org/resources-and-support/base/pvaccess/)
- [p4p Python 库](https://mdavidsaver.github.io/p4p/)

### 项目文件

- **后端代码**: `/home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src/`
- **IOC 启动**: `/home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ/`
- **配置文件**: `/home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src/pv_config.json`

---

## 📞 技术支持

如有问题，请参考：

1. **故障排查**: [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md) - 故障排查章节
2. **常见问题**: [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md) - 常见问题章节
3. **后端日志**: 查看 IOC 终端输出

---

## 📝 版本信息

- **客户端 API 版本**: 1.0
- **后端版本**: monitorROSApp (支持 5 种命令类型)
- **EPICS Base**: 7.0.9
- **协议**: pvAccess (PVA)
- **最后更新**: 2025-11-06

---

## ✅ 文档完整性检查

| 文档 | 状态 | 描述 |
|------|------|------|
| [`QUICK_REFERENCE.md`](QUICK_REFERENCE.md) | ✅ | 快速参考卡片 |
| [`CLIENT_API_DOCUMENTATION.md`](CLIENT_API_DOCUMENTATION.md) | ✅ | 完整 API 文档 |
| [`GUI_BACKEND_COMPATIBILITY.md`](GUI_BACKEND_COMPATIBILITY.md) | ✅ | 兼容性说明 |
| [`examples/tpx4_client.py`](examples/tpx4_client.py) | ✅ | Python 示例 |
| [`README_CLIENT_API.md`](README_CLIENT_API.md) | ✅ | 本文档（索引） |

---

**开始使用**: 建议从 [`QUICK_REFERENCE.md`](QUICK_REFERENCE.md) 开始！ 🚀




