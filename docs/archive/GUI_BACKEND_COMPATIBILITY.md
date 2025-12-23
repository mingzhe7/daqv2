# GUI 客户端与后端兼容性说明

## ✅ 完全兼容确认

经过代码对比，**新创建的客户端 API 与现有 GUI 客户端完全兼容**！

---

## 📊 兼容性对比

### 1. PV 名称和结构

| 组件 | 现有 GUI | 新 API | 状态 |
|------|---------|--------|------|
| Control PV | `TPX4:Control` 或 `TPX4:DAQ:Control` | `TPX4:Control` (可配置) | ✅ 兼容 |
| Request 字段 | `Request` | `Request` | ✅ 一致 |
| Response 字段 | `Response` | `Response` | ✅ 一致 |
| MonitorStream 字段 | `MonitorStream` | `MonitorStream` | ✅ 一致 |

### 2. 命令格式

| 命令类型 | 现有 GUI 格式 | 新 API 格式 | 状态 |
|---------|-------------|-----------|------|
| FSM 控制 | `runctrl=init/start/stop` | 同左 | ✅ 一致 |
| 序列执行 | `seq_command=<path>` | 同左 | ✅ 一致 |
| 写参数 | `w_param=write <REG> <VAL>` | 同左 | ✅ 一致 |
| 读参数 | `r_param=read <REG>` | 同左 | ✅ 一致 |
| 加载配置 | `config=loadConfig <file>` | 同左 | ✅ 一致 |
| 写变量 | `w_param=variable <path> <val>` | 同左 | ✅ 一致 |
| 读变量 | `r_param=variable <path>` | 同左 | ✅ 一致 |

### 3. 通信方式

**现有 GUI (pvaccess_client.py)**:
```python
payload = {self.control_request_field: request}
self.client.put(self.control_pv, payload)
```

**新 API (tpx4_client.py)**:
```python
self.ctx.put(f'{self.pv_prefix}:Control', {'Request': command})
```

✅ **完全等价！**

---

## 🔄 现有 GUI 到新 API 的迁移

### 方法映射表

| 现有 GUI 方法 | 新 API 方法 | 说明 |
|-------------|-----------|------|
| `control_comm.initialize_device()` | `client.init()` | 初始化系统 |
| `control_comm.start_acquisition()` | `client.start()` | 启动采集 |
| `control_comm.stop_acquisition()` | `client.stop()` | 停止采集 |
| `control_comm.load_config_file()` | `client.load_config()` | 加载配置文件 |
| `control_comm.write_register()` | `client.write_register()` | 写寄存器 |
| `control_comm.read_register()` | `client.read_register()` | 读寄存器 |
| `control_comm.write_variable()` | `client.write_variable()` | 写变量 |
| `control_comm.read_variable()` | `client.read_variable()` | 读变量 |
| `control_comm.execute_sequence()` | `client.execute_sequence()` | 执行序列 |
| `pv_client.send_control_request()` | `client.send_command()` | 发送自定义命令 |

---

## 📖 使用示例对比

### 现有 GUI 代码

```python
from control_communicator import ControlCommunicator
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient

# 初始化
config_manager = ConfigManager('tpx4gui.json')
pv_client = PvAccessClient(host='10.1.53.220')
pv_client.connect(pv_prefix='TPX4', control_pv='TPX4:Control')
control_comm = ControlCommunicator(config_manager, pv_client)

# 发送命令
control_comm.load_config_file("TPX_Init.json", "Device1")
control_comm.initialize_device("Device1", "DCS")
control_comm.start_acquisition()
```

### 新 API 代码（等价功能）

```python
from tpx4_client import TPX4Client

# 初始化
client = TPX4Client(server='10.1.53.220', pv_prefix='TPX4')

# 发送命令
client.load_config("TPX_Init.json", "Device1")
client.init()
client.start()
```

---

## 🎯 新 API 的优势

### 1. 更简洁

- ❌ **现有**: 需要 3 个类（ConfigManager + PvAccessClient + ControlCommunicator）
- ✅ **新 API**: 只需 1 个类（TPX4Client）

### 2. 更直观

```python
# 现有 GUI
control_comm.initialize_device("Device1", "DCS")

# 新 API
client.init()  # 更简单直接
```

### 3. 独立可用

- ❌ **现有**: 依赖 GUI 框架（PyQt5）和多个模块
- ✅ **新 API**: 独立脚本，可直接运行

### 4. 命令行友好

```bash
# 新 API 提供命令行接口
python tpx4_client.py --init
python tpx4_client.py --start
python tpx4_client.py --workflow
```

---

## 🔧 如何集成到现有 GUI

如果您想在现有 GUI 中使用新 API，只需：

### 方法 1: 替换底层通信

```python
# 在 control_communicator.py 中
from tpx4_client import TPX4Client

class ControlCommunicator(QObject):
    def __init__(self, config_manager, pv_client):
        super().__init__()
        # 使用新 API 替代
        self.client = TPX4Client(
            server=pv_client.host,
            pv_prefix=pv_client.pv_prefix
        )
    
    def initialize_device(self, device_id, function):
        # 直接调用新 API
        result = self.client.init()
        return result['status'] == 'success'
```

### 方法 2: 并行使用

```python
# 保留现有代码，新功能使用新 API
from tpx4_client import TPX4Client

# 原有代码继续使用
control_comm.start_acquisition()

# 新功能使用新 API
standalone_client = TPX4Client()
standalone_client.write_variable('Device1.threshold', 100)
```

---

## 📋 后端要求总结

根据 `BACKEND_CLIENT_INTEGRATION.md` 和后端代码分析：

### 必需的 PV 结构

```
TPX4:Control (structure)
├── Request (string)
├── Response (string)
└── MonitorStream (string)
```

### 必需的命令格式

1. **FSM 控制**: `runctrl=<init|start|stop>`
2. **序列执行**: `seq_command=<path>`
3. **写操作**: `w_param=<write_cmd>`
4. **读操作**: `r_param=<read_cmd>`
5. **配置加载**: `config=loadConfig <file> [device]`

### 响应格式

所有命令必须返回 JSON 格式响应：

```json
{
  "status": "success|error",
  "message": "..."
}
```

---

## ✅ 验证清单

如果您要确认客户端与后端兼容，请检查：

- [ ] PV 名称是 `{prefix}:Control`
- [ ] Request 字段名是 `Request`
- [ ] Response 字段名是 `Response`
- [ ] 使用 `ctx.put(pv, {'Request': cmd})` 方式发送
- [ ] 命令格式为 `key=value`
- [ ] 支持 5 种命令类型 (runctrl, seq_command, w_param, r_param, config)
- [ ] 响应解析为 JSON
- [ ] 异步命令监控 MonitorStream

**新 API 全部满足以上要求！** ✅

---

## 🎓 学习资源

1. **后端接口文档**: `BACKEND_CLIENT_INTEGRATION.md`
2. **客户端 API 文档**: `CLIENT_API_DOCUMENTATION.md`
3. **快速参考**: `QUICK_REFERENCE.md`
4. **Python 示例**: `examples/tpx4_client.py`

---

## 💬 常见问题

### Q: 现有 GUI 使用 `TPX4:DAQ:Control`，新 API 可以吗？

A: 可以！在创建客户端时指定：
```python
client = TPX4Client(pv_prefix='TPX4:DAQ')
```

### Q: 新 API 支持异步读取吗？

A: 支持！通过 `monitor_stream()` 方法监控 `MonitorStream` 字段。

### Q: 可以在 GUI 中使用新 API 吗？

A: 可以！但需要注意：
- 新 API 使用 `p4p.client.thread.Context`（线程安全）
- GUI 已有的 `pvaccess_client.py` 使用 PyQt 信号槽
- 如果要集成，建议在后台线程中使用新 API

### Q: 命令超时怎么办？

A: 
```python
# 命令行工具
pvput -w 10 TPX4:Control Request='runctrl=init'  # 10秒超时

# Python API
client.send_command('runctrl=init', wait_time=2.0)  # 2秒超时
```

---

**结论**: 新创建的客户端 API 完全兼容现有 GUI 和后端！ 🎉




