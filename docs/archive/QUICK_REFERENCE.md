# TPX4 系统 - 快速参考卡

## 🔌 连接信息

```
服务器: 10.1.53.220
端口:   5075
协议:   EPICS pvAccess (PVA)
主 PV:  TPX4:Control
```

## 🚀 快速开始

### 命令行

```bash
# 查看 PV 结构
pvinfo TPX4:Control

# 发送命令（注意语法！）
pvput TPX4:Control Request='runctrl=init'

# 查看响应
pvget TPX4:Control.Response

# 监控实时更新
pvmonitor TPX4:Control
```

### Python

```python
from p4p.client.thread import Context
ctx = Context('pva')

# 发送命令
ctx.put('TPX4:Control', {'Request': 'runctrl=init'})

# 获取响应
response = ctx.get('TPX4:Control.Response')
print(response)
```

## 📝 命令速查表

| 命令 | 格式 | 示例 |
|------|------|------|
| **初始化** | `runctrl=init` | `pvput TPX4:Control Request='runctrl=init'` |
| **启动** | `runctrl=start` | `pvput TPX4:Control Request='runctrl=start'` |
| **停止** | `runctrl=stop` | `pvput TPX4:Control Request='runctrl=stop'` |
| **加载配置** | `config=loadConfig <file>` | `pvput TPX4:Control Request='config=loadConfig dev.json'` |
| **写寄存器** | `w_param=write <REG> <VAL>` | `pvput TPX4:Control Request='w_param=write CTRL_REG 0x01'` |
| **读寄存器** | `r_param=read <REG>` | `pvput TPX4:Control Request='r_param=read CTRL_REG'` |
| **写变量** | `w_param=variable <PATH> <VAL>` | `pvput TPX4:Control Request='w_param=variable Dev1.threshold 100'` |
| **读变量** | `r_param=variable <PATH>` | `pvput TPX4:Control Request='r_param=variable Dev1.threshold'` |
| **执行序列** | `seq_command=<NAME>` | `pvput TPX4:Control Request='seq_command=testSeq'` |

## ⚠️ 重要提示

### ❌ 错误的 pvput 语法（会超时）
```bash
pvput TPX4:Control.Request 'command'  # ❌ 使用点号
```

### ✅ 正确的 pvput 语法
```bash
pvput TPX4:Control Request='command'  # ✅ 字段赋值
pvput TPX4:Control '{"Request":"command","Response":"","MonitorStream":""}'  # ✅ JSON
```

## 🔍 调试技巧

```bash
# 列出所有 PV
pvlist 10.1.53.220:5075

# 查看 PV 详细信息
pvinfo TPX4:Control

# 启用调试输出
export EPICS_PVA_DEBUG=5
pvget -d TPX4:Control

# 监控异步消息
pvmonitor TPX4:Control.MonitorStream
```

## 📦 典型工作流程

```bash
# 1. 加载配置
pvput TPX4:Control Request='config=loadConfig device_config.json'

# 2. 初始化系统
pvput TPX4:Control Request='runctrl=init'

# 3. 配置参数
pvput TPX4:Control Request='w_param=variable Device1.threshold 100'
pvput TPX4:Control Request='w_param=write CTRL_REG 0x0001'

# 4. 启动采集
pvput TPX4:Control Request='runctrl=start'

# 5. (采集数据...)

# 6. 停止采集
pvput TPX4:Control Request='runctrl=stop'

# 7. 查看状态
pvget TPX4:Control.Response
```

## 🐍 Python 最小示例

```python
from p4p.client.thread import Context
import time

ctx = Context('pva')

# 发送命令并等待响应
def send_cmd(cmd):
    ctx.put('TPX4:Control', {'Request': cmd})
    time.sleep(0.2)
    return ctx.get('TPX4:Control.Response')

# 使用
print(send_cmd('runctrl=init'))
print(send_cmd('runctrl=start'))
time.sleep(5)
print(send_cmd('runctrl=stop'))
```

## 🌐 网络配置（跨子网）

```bash
export EPICS_PVA_ADDR_LIST=10.1.53.220
export EPICS_PVA_AUTO_ADDR_LIST=NO
export EPICS_PVA_SERVER_PORT=5075
export EPICS_PVA_BROADCAST_PORT=5076
```

---

**详细文档**: 参见 `CLIENT_API_DOCUMENTATION.md`
