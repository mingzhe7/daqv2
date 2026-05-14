# pvAccess 快速入门指南

## 🚀 3步快速接入

### 步骤 1: 安装 pvAccess (2分钟)

```bash
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate
pip install pvaPy
```

### 步骤 2: 启动后端 IOC (1分钟)

```bash
# 在另一个终端
cd /Users/ming/program/daq_gui/daq_v1029/iocBoot/iocmonitorDAQ
./start.sh
```

### 步骤 3: 启动客户端 GUI (1分钟)

```bash
cd "/Users/ming/program/daq_gui/EPICS GUI"
source venv/bin/activate
python run_gui.py --debug
```

## ✅ 验证连接

运行测试脚本：

```bash
python test_pvaccess_connection.py
```

期望输出：
```
✅ pvAccess 模块导入成功
✅ 成功连接到 TPX4:DAQ:Control
✅ 客户端连接成功
🎉 所有测试通过！
```

## 🔧 如果遇到问题

### 问题: pvAccess 导入失败

```bash
pip install pvaPy
# 或
pip install p4p
```

### 问题: 无法连接到后端

1. 检查后端是否运行:
```bash
ps aux | grep monitorROS
```

2. 检查端口:
```bash
lsof -i :5075
```

3. 设置环境变量:
```bash
export EPICS_PVA_ADDR_LIST="localhost"
```

## 📚 详细文档

- 完整设置指南: `PVACCESS_SETUP_GUIDE.md`
- 后端配置: `../daq_v1029/iocBoot/iocmonitorDAQ/MODIFICATION_GUIDE.md`
- 客户端API: `BACKEND_CLIENT_INTEGRATION.md`

## 🎯 测试命令通信

启动GUI后，可以测试发送命令：

```python
# 在Python控制台或测试脚本中
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient
from control_communicator import ControlCommunicator

config_mgr = ConfigManager()
pv_client = PvAccessClient()
pv_client.connect()

comm = ControlCommunicator(config_mgr, pv_client)

# 测试命令
comm._send_control_string("runctrl=init")
# 期望: {'status': 'success', 'message': "FSM command 'init' executed."}
```

## 📞 需要帮助?

参考详细文档或检查日志：
```bash
# 客户端日志
tail -f ~/.pydm/pydm.log

# 后端日志
tail -f /path/to/ioc/console.log
```

---

**快速参考**: 
- 控制PV: `TPX4:DAQ:Control`
- 数据PV: `TPX4:DATA`, `TPX4:STATUS`, `TPX4:HIST`
- 默认端口: 5075




