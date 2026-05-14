# pvAccess 接入指南

## 📋 概述

本指南帮助你将客户端GUI从模拟模式切换到真实的pvAccess后端连接。

## 🔧 接入步骤

### 步骤 1: 安装 pvAccess Python 模块

pvAccess 有两个主要的Python实现：

#### 方案 A: pvaPy (推荐)

```bash
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate

# 安装 pvaPy
pip install pvaPy

# 或者从源码安装（如果需要）
# git clone https://github.com/epics-base/pvaPy.git
# cd pvaPy
# make configure EPICS_BASE=/path/to/epics/base
# make
```

#### 方案 B: p4p (另一个选择)

```bash
pip install p4p
```

### 步骤 2: 配置 EPICS 环境变量

创建或编辑环境配置文件：

```bash
# 创建 EPICS 环境配置
cat > ~/epics_env.sh << 'EOF'
#!/bin/bash

# EPICS Base 路径
export EPICS_BASE=/path/to/epics/base
export EPICS_HOST_ARCH=$(${EPICS_BASE}/startup/EpicsHostArch)

# 添加 EPICS 库到路径
export PATH=${EPICS_BASE}/bin/${EPICS_HOST_ARCH}:${PATH}
export LD_LIBRARY_PATH=${EPICS_BASE}/lib/${EPICS_HOST_ARCH}:${LD_LIBRARY_PATH}

# pvAccess 配置
export EPICS_PVA_ADDR_LIST="localhost"  # 或后端服务器IP
export EPICS_PVA_AUTO_ADDR_LIST=YES
export EPICS_PVA_BROADCAST_PORT=5076
export EPICS_PVA_SERVER_PORT=5075

# pvAccess 调试（可选）
# export EPICS_PVA_DEBUG=1

echo "EPICS 环境配置完成"
echo "EPICS_BASE: $EPICS_BASE"
echo "EPICS_HOST_ARCH: $EPICS_HOST_ARCH"
EOF

# 使配置生效
source ~/epics_env.sh
```

### 步骤 3: 验证 pvAccess 安装

```bash
# 在虚拟环境中测试
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate

# 测试 pvAccess 导入
python << 'EOF'
try:
    import pvaccess as pva
    print("✅ pvAccess 导入成功")
    print(f"版本: {pva.__version__ if hasattr(pva, '__version__') else '未知'}")
except ImportError as e:
    print(f"❌ pvAccess 导入失败: {e}")
    print("请安装 pvaPy 或 p4p")
EOF
```

### 步骤 4: 启动后端 IOC

在后端服务器上（或本地）启动 monitorROS IOC：

```bash
# 在后端目录
cd /Users/ming/program/daq_gui/daq_v1029/iocBoot/iocmonitorDAQ

# 确保 EPICS 环境已配置
source ~/epics_env.sh

# 启动 IOC
./start.sh

# 或者调试模式启动
./start_debug.sh
```

### 步骤 5: 验证后端 PV 可用

在另一个终端验证PV：

```bash
source ~/epics_env.sh

# 使用 pvget 测试（如果有 pvaPy）
pvget TPX4:DAQ:Control

# 或使用 pvinfo
pvinfo TPX4:DAQ:Control

# 或使用 Python 测试
python << 'EOF'
import pvaccess as pva

try:
    # 尝试连接
    channel = pva.Channel('TPX4:DAQ:Control')
    print("✅ 成功连接到 TPX4:DAQ:Control")
    
    # 获取PV信息
    value = channel.get()
    print(f"PV值: {value}")
except Exception as e:
    print(f"❌ 连接失败: {e}")
EOF
```

### 步骤 6: 配置客户端连接真实后端

编辑 `tpx4gui.json` 配置文件：

```json
{
  "network": {
    "daq_host": "localhost",        // 改为后端服务器IP或hostname
    "daq_port": 5075,               // pvAccess默认端口
    "pv_prefix": "TPX4",
    "timeout": 5,
    "channels": {
      "config": "TPX4:CONFIG",
      "status": "TPX4:STATUS",
      "data": "TPX4:DATA",
      "control": "TPX4:DAQ:Control"  // 统一控制PV
    }
  }
}
```

### 步骤 7: 启动客户端（连接真实后端）

```bash
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate
source ~/epics_env.sh  # 加载 EPICS 环境

# 不使用 --no-pva 参数，连接真实后端
python run_gui.py --debug

# 或指定服务器
python run_gui.py --host 192.168.1.100 --debug
```

## 🔍 故障排查

### 问题 1: pvAccess 模块导入失败

**现象**:
```
WARNING:pvaccess_client:pvAccess模块不可用，使用模拟模式
```

**解决方案**:
```bash
# 确保在虚拟环境中
source venv/bin/activate

# 安装 pvaPy
pip install pvaPy

# 或安装 p4p
pip install p4p

# 验证安装
python -c "import pvaccess; print('成功')"
```

### 问题 2: 无法连接到后端

**现象**:
```
ERROR: Channel connect timed out
```

**检查清单**:

1. **后端IOC是否运行**:
```bash
# 在后端服务器检查
ps aux | grep monitorROS
```

2. **网络连通性**:
```bash
# ping 后端服务器
ping <backend_host>

# 检查端口
telnet <backend_host> 5075
```

3. **EPICS环境变量**:
```bash
echo $EPICS_PVA_ADDR_LIST
echo $EPICS_PVA_SERVER_PORT
```

4. **防火墙设置**:
```bash
# 确保端口5075和5076开放
sudo ufw allow 5075/tcp
sudo ufw allow 5076/udp
```

### 问题 3: PV 名称不匹配

**现象**:
```
ERROR: PV not found: TPX4:Control
```

**解决方案**:

1. 检查后端实际的PV名称：
```bash
# 列出所有PV
pvlist

# 或搜索特定前缀
pvlist | grep TPX4
```

2. 修改客户端配置 `tpx4gui.json`，使用正确的PV名称

### 问题 4: 权限问题

**现象**:
```
ERROR: Put operation not permitted
```

**解决方案**:

检查后端 IOC 的访问控制配置（如果有）。

## 📊 验证连接成功

### 方法 1: 查看客户端日志

启动GUI后，查看日志输出：

```
INFO:pvaccess_client:pvAccess模块加载成功          ← pvAccess可用
INFO:pvaccess_client:成功连接到pvAccess服务器      ← 连接成功
INFO:pvaccess_client:订阅数据通道: TPX4:DATA        ← 订阅数据
INFO:control_communicator:控制通讯器初始化完成      ← 控制通道就绪
```

### 方法 2: 发送测试命令

在GUI中或使用测试脚本：

```python
# test_connection.py
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient
from control_communicator import ControlCommunicator

config_manager = ConfigManager()
pv_client = PvAccessClient(host='localhost', port=5075)
pv_client.connect()

if pv_client.is_connected():
    print("✅ pvAccess 连接成功")
    
    comm = ControlCommunicator(config_manager, pv_client)
    
    # 发送测试命令
    response = comm._send_control_string("runctrl=init")
    print(f"响应: {response}")
else:
    print("❌ pvAccess 连接失败")
```

### 方法 3: 监控后端日志

在后端服务器查看日志：

```bash
cd /Users/ming/program/daq_gui/daq_v1029/iocBoot/iocmonitorDAQ
tail -f console.log

# 应该看到类似输出：
# [rosMonitor] Executing deviceCtrl with command: "runctrl=init"
# [rosMonitor] FSM command: init
```

## 🔐 安全配置（可选）

### 1. 配置访问控制

创建 `pvAccess.acf` 文件：

```
# pvAccess Access Control File
ALLOW ALL FROM localhost
ALLOW ALL FROM 192.168.1.0/24
DENY ALL FROM *
```

### 2. 使用 SSL/TLS（如果需要）

参考 EPICS pvAccess 文档配置加密连接。

## 📝 配置文件示例

### 完整的 tpx4gui.json (连接真实后端)

```json
{
  "network": {
    "daq_host": "192.168.1.100",
    "daq_port": 5075,
    "pv_prefix": "TPX4",
    "timeout": 10,
    "channels": {
      "config": "TPX4:CONFIG",
      "status": "TPX4:STATUS",
      "data": "TPX4:DATA",
      "control": "TPX4:DAQ:Control"
    }
  }
}
```

### 启动脚本示例

创建 `start_gui_with_backend.sh`:

```bash
#!/bin/bash

# 设置EPICS环境
export EPICS_BASE=/opt/epics/base
export EPICS_HOST_ARCH=$(${EPICS_BASE}/startup/EpicsHostArch)
export PATH=${EPICS_BASE}/bin/${EPICS_HOST_ARCH}:${PATH}
export LD_LIBRARY_PATH=${EPICS_BASE}/lib/${EPICS_HOST_ARCH}:${LD_LIBRARY_PATH}

# pvAccess配置
export EPICS_PVA_ADDR_LIST="192.168.1.100"
export EPICS_PVA_AUTO_ADDR_LIST=NO
export EPICS_PVA_BROADCAST_PORT=5076
export EPICS_PVA_SERVER_PORT=5075

# 切换到GUI目录
cd "/Users/ming/program/daq_gui/EPICS GUI"

# 激活虚拟环境
source venv/bin/activate

# 启动GUI
python run_gui.py --host 192.168.1.100 --debug
```

## 🚀 快速启动命令

### 本地测试（后端和客户端在同一台机器）

```bash
# 终端1: 启动后端
cd /Users/ming/program/daq_gui/daq_v1029/iocBoot/iocmonitorDAQ
source ~/epics_env.sh
./start.sh

# 终端2: 启动客户端
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate
source ~/epics_env.sh
python run_gui.py --debug
```

### 远程连接

```bash
# 客户端连接到远程后端
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate
source ~/epics_env.sh

# 设置远程服务器地址
export EPICS_PVA_ADDR_LIST="192.168.1.100"

python run_gui.py --host 192.168.1.100 --debug
```

## 📚 相关文档

- [EPICS pvAccess 官方文档](https://epics-controls.org/resources-and-support/documents/pvaccess/)
- [pvaPy 文档](https://github.com/epics-base/pvaPy)
- [p4p 文档](https://mdavidsaver.github.io/p4p/)
- 后端配置: `daq_v1029/iocBoot/iocmonitorDAQ/MODIFICATION_GUIDE.md`

## ✅ 成功连接的标志

当一切配置正确，你会看到：

1. **客户端启动日志**:
```
INFO:pvaccess_client:pvAccess模块加载成功
INFO:pvaccess_client:成功连接到pvAccess服务器: 192.168.1.100:5075
INFO:pvaccess_client:订阅数据通道: TPX4:DATA
INFO:pvaccess_client:订阅数据通道: TPX4:HIST
INFO:pvaccess_client:订阅数据通道: TPX4:STATUS
INFO:control_communicator:控制通讯器初始化完成
```

2. **后端日志**:
```
[CommandHandler] received command: "runctrl=init"
[rosMonitor] Executing deviceCtrl with command: "runctrl=init"
[rosMonitor] FSM command: init
```

3. **GUI界面**:
   - 状态栏显示"已连接"
   - 能够发送命令并收到响应
   - 能够接收和显示数据

---

**版本**: 1.0.0  
**更新日期**: 2025-10-30  
**适用于**: TPX4 DAQ系统












