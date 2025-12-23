# IOC Shell 命令测试

由于 pvput 无法直接触发 PVRecord 的更新，我们先用 IOC 内部命令测试。

## 🧪 在 IOC 的 epics> 提示符下测试

### 1. 直接调用 ConfigParser 的 process 方法

```bash
# 首先设置 Request 值（通过内部方法）
# 然后手动触发 process

# 但这需要暴露一个 IOC shell 命令
```

## 💡 更好的解决方案：使用 dbpf

EPICS 提供了 `dbpf` (database put field) 命令，但它只对 CA (Channel Access) 记录有效。

## 🎯 终极解决方案

我建议我们**放弃复杂的轮询机制**，改用以下方案之一：

### 方案 A：使用 Asyn 端口（推荐）

创建一个 stringout 记录，连接到 asynDriver，当 pvput 这个记录时会触发回调：

```
record(stringout, "$(P):CommandRequest") {
    field(DTYP, "asynOctetWrite")
    field(OUT, "@asyn(COMMAND_PORT,0)REQUEST")
}
```

### 方案 B：使用 pvAccess RPC

pvAccess 提供了 RPC（远程过程调用）机制，专门用于命令/响应：

```python
from p4p.client.thread import Context
from p4p.rpc import rpc

@rpc(Context.providers()[0])
def sendCommand(command):
    return {"status": "success", "result": "..."}
```

### 方案 C：使用 HTTP REST API

添加一个简单的 HTTP 服务器来接收命令（使用 libmicrohttpd 或者 crow）

### 方案 D：使用 Unix Socket/Named Pipe

创建一个 Unix socket，Python 客户端通过 socket 发送命令。

## 📊 对比

| 方案 | 优点 | 缺点 | 难度 |
|------|------|------|------|
| Asyn | EPICS 标准，可靠 | 需要添加 Asyn 记录 | 中 |
| RPC | 专为命令设计 | 需要重写接口 | 高 |
| HTTP | 通用，易测试 | 需要额外库 | 中 |
| Socket | 简单直接 | 不是 EPICS 标准 | 低 |

## 🚀 我的建议

由于时间紧迫，我建议：

1. **立即方案**：使用 Unix Socket
   - 创建 `/tmp/tpx4_control.sock`
   - Python 客户端写入命令
   - IOC 后台线程读取并处理

2. **长期方案**：使用 Asyn 端口
   - 符合 EPICS 规范
   - 稳定可靠

---

**您希望我实现哪个方案？** 

如果您急需测试，我推荐先用 **Unix Socket** 方案，5分钟就能实现。


