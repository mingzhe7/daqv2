# TPX4 数据采集系统 - 客户端接口文档

**版本**: 1.0  
**日期**: 2025-11-06  
**协议**: EPICS pvAccess (PVA)

---

## 📋 目录

1. [系统概述](#系统概述)
2. [网络配置](#网络配置)
3. [客户端工具安装](#客户端工具安装)
4. [PV 接口说明](#pv-接口说明)
5. [命令参考](#命令参考)
6. [编程接口](#编程接口)
7. [故障排查](#故障排查)

---

## 系统概述

### 架构

```
客户端 (Python/C++/命令行)
    ↓ pvAccess (端口 5075)
TPX4 IOC 服务器
    ↓
rosMonitor (业务逻辑)
    ↓
硬件设备 (TPX4)
```

### 主要功能

- **命令控制**: 通过 pvAccess 协议发送命令到 IOC
- **状态监控**: 实时监控系统状态和采集数据
- **配置管理**: 加载配置文件、读写寄存器和参数
- **数据流**: 接收图像数据流 (NTNDArray)

---

## 网络配置

### 服务器信息

| 参数 | 值 |
|------|-----|
| **服务器 IP** | `10.1.53.220` |
| **pvAccess 端口** | `5075` |
| **协议** | EPICS pvAccess (PVA) |

### 客户端环境变量（可选）

如果客户端和服务器不在同一子网，需要设置以下环境变量：

```bash
# Linux/Mac
export EPICS_PVA_ADDR_LIST=10.1.53.220
export EPICS_PVA_AUTO_ADDR_LIST=NO
export EPICS_PVA_SERVER_PORT=5075
export EPICS_PVA_BROADCAST_PORT=5076

# Windows (PowerShell)
$env:EPICS_PVA_ADDR_LIST="10.1.53.220"
$env:EPICS_PVA_AUTO_ADDR_LIST="NO"
$env:EPICS_PVA_SERVER_PORT="5075"
$env:EPICS_PVA_BROADCAST_PORT="5076"
```

---

## 客户端工具安装

### 方式 1: EPICS Base 命令行工具 (推荐)

#### Linux/Mac

```bash
# 下载 EPICS Base 7.x
wget https://epics-controls.org/download/base/base-7.0.9.tar.gz
tar -xzf base-7.0.9.tar.gz
cd base-7.0.9

# 编译
make

# 添加到 PATH
export PATH=$PATH:$(pwd)/bin/$(uname -m)-linux
```

#### Windows

下载预编译版本: https://epics.anl.gov/base/R7-0/9.php

---

### 方式 2: Python 客户端 (p4p)

```bash
# 使用 pip 安装
pip install p4p

# 或使用 conda
conda install -c conda-forge p4p
```

---

## PV 接口说明

### 可用的 Process Variables (PVs)

| PV 名称 | 类型 | 用途 | 读写权限 |
|---------|------|------|---------|
| `TPX4:Control` | Structure | 命令接口（主要接口） | 读写 |
| `TPX4:Control.Request` | String | 发送命令 | 写 |
| `TPX4:Control.Response` | String | 命令响应（JSON） | 读 |
| `TPX4:Control.MonitorStream` | String | 异步消息推送 | 读 |
| `TPX4:Image` | NTNDArray | 图像数据流 | 读 |
| `TPX4:AvailableFields` | String Array | 可用字段列表 | 读 |
| `Temperature` | Scalar (double) | 温度传感器 | 读写 |
| `Status` | Scalar (string) | 系统状态 | 读 |
| 其他动态 PV | 见 `pv_config.json` | 硬件寄存器映射 | 读写 |

**注意**: 
- 本文档使用 `TPX4` 作为 PV 前缀
- 如果您的系统使用不同的前缀（如 `TPX4:DAQ`），请在客户端代码中修改 `pv_prefix` 参数
- Python 客户端示例：`TPX4Client(pv_prefix='TPX4:DAQ')`
- 命令行示例：将 `TPX4:Control` 替换为 `TPX4:DAQ:Control`

### TPX4:Control 结构

```
TPX4:Control (structure)
├── Request       (string)  - 输入：命令字符串
├── Response      (string)  - 输出：JSON 格式的响应
└── MonitorStream (string)  - 输出：异步消息（如读取结果）
```

---

## 命令参考

### 命令格式

所有命令使用 `key=value` 格式：

```
<命令类型>=<命令内容>
```

---

### 1. 运行控制命令 (`runctrl`)

**用途**: 控制系统的运行状态（FSM 状态机）

#### 支持的操作

| 操作 | 说明 |
|------|------|
| `init` | 初始化系统 |
| `start` | 开始数据采集 |
| `stop` | 停止数据采集 |

#### 命令行示例

```bash
# 初始化
pvput TPX4:Control Request='runctrl=init'

# 启动采集
pvput TPX4:Control Request='runctrl=start'

# 停止采集
pvput TPX4:Control Request='runctrl=stop'
```

#### Python 示例

```python
from p4p.client.thread import Context

ctx = Context('pva')

# 初始化
ctx.put('TPX4:Control', {'Request': 'runctrl=init'})

# 启动
ctx.put('TPX4:Control', {'Request': 'runctrl=start'})

# 查看响应
response = ctx.get('TPX4:Control.Response')
print(response)
```

#### 响应示例

```json
{
  "status": "success",
  "message": "FSM command 'start' executed."
}
```

---

### 2. 配置加载命令 (`config`)

**用途**: 加载设备配置文件

#### 命令格式

```
config=loadConfig <文件名> [设备ID]
```

#### 命令行示例

```bash
# 加载配置（使用默认设备 Device1）
pvput TPX4:Control Request='config=loadConfig device_config.json'

# 指定设备ID
pvput TPX4:Control Request='config=loadConfig device_config.json Device2'
```

#### Python 示例

```python
ctx.put('TPX4:Control', {
    'Request': 'config=loadConfig device_config.json Device1'
})

# 检查响应
response = ctx.get('TPX4:Control.Response')
print(response)
```

#### 响应示例

```json
{
  "status": "success",
  "message": "Config file 'device_config.json' loaded for device 'Device1'."
}
```

---

### 3. 写参数命令 (`w_param`)

**用途**: 写入寄存器或配置参数

#### 3.1 写入寄存器

##### 命令格式

```
w_param=write <寄存器名> <值> [设备ID]
```

##### 命令行示例

```bash
# 写入控制寄存器
pvput TPX4:Control Request='w_param=write CTRL_REG 0x0001 Device1'

# 写入 PLL 配置
pvput TPX4:Control Request='w_param=writeReg PLL_Center_Conf 0xFF'

# 写入数据寄存器
pvput TPX4:Control Request='w_param=writeTPX4Reg DATA_REG 1234'
```

##### Python 示例

```python
# 写入十六进制值
ctx.put('TPX4:Control', {
    'Request': 'w_param=write CTRL_REG 0x0001'
})

# 写入十进制值
ctx.put('TPX4:Control', {
    'Request': 'w_param=write DATA_REG 100'
})
```

#### 3.2 写入配置变量

##### 命令格式

```
w_param=variable <参数路径> <值>
```

##### 命令行示例

```bash
# 写入整数参数
pvput TPX4:Control Request='w_param=variable Device1.threshold 100'

# 写入十六进制值
pvput TPX4:Control Request='w_param=variable Device1.register 0xABCD'

# 写入浮点数
pvput TPX4:Control Request='w_param=variable Device1.voltage 3.3'

# 写入字符串
pvput TPX4:Control Request='w_param=variable Device1.mode fast'
```

##### Python 示例

```python
# 写入多个参数
params = [
    'w_param=variable Device1.threshold 100',
    'w_param=variable Device1.voltage 3.3',
    'w_param=variable Device1.mode fast'
]

for param in params:
    ctx.put('TPX4:Control', {'Request': param})
    time.sleep(0.1)  # 避免过快发送
```

#### 响应示例

```json
{
  "status": "success",
  "message": "Write command sent."
}
```

---

### 4. 读参数命令 (`r_param`) ⚠️ 异步

**用途**: 读取寄存器或配置参数

**注意**: 读取命令是异步的，结果通过 `MonitorStream` 字段返回！

#### 4.1 读取寄存器

##### 命令格式

```
r_param=read <寄存器名> [设备ID]
```

##### 命令行示例

```bash
# 读取控制寄存器
pvput TPX4:Control Request='r_param=read CTRL_REG Device1'

# 监控 MonitorStream 获取结果
pvmonitor TPX4:Control.MonitorStream
```

##### Python 示例（使用监控）

```python
from p4p.client.thread import Context
import time

ctx = Context('pva')

# 设置监控回调
def on_monitor(value):
    print(f"MonitorStream: {value}")

# 开始监控
subscription = ctx.monitor('TPX4:Control.MonitorStream', on_monitor)

# 发送读取命令
ctx.put('TPX4:Control', {'Request': 'r_param=read CTRL_REG'})

# 等待结果
time.sleep(2)

# 停止监控
subscription.close()
```

#### 4.2 读取配置变量

##### 命令格式

```
r_param=variable <参数路径>
```

##### 命令行示例

```bash
# 读取阈值参数
pvput TPX4:Control Request='r_param=variable Device1.threshold'

# 立即查看响应（同步部分）
pvget TPX4:Control.Response
```

##### Python 示例

```python
ctx.put('TPX4:Control', {
    'Request': 'r_param=variable Device1.threshold'
})

# 读取变量是同步的，可以直接从 Response 获取
response = ctx.get('TPX4:Control.Response')
print(response)
```

#### 响应示例（变量读取）

```json
{
  "status": "success",
  "param": "Device1.threshold",
  "value": 100,
  "type": "int32"
}
```

---

### 5. 序列命令 (`seq_command`)

**用途**: 执行预定义的命令序列

#### 命令格式

```
seq_command=<序列名称>
```

#### 命令行示例

```bash
# 执行测试序列
pvput TPX4:Control Request='seq_command=testSequence'

# 执行初始化序列
pvput TPX4:Control Request='seq_command=initSequence'
```

#### Python 示例

```python
ctx.put('TPX4:Control', {
    'Request': 'seq_command=testSequence'
})
```

---

## 编程接口

### Python 完整示例

```python
#!/usr/bin/env python3
"""
TPX4 数据采集系统客户端示例
"""

from p4p.client.thread import Context
import time
import json

class TPX4Client:
    def __init__(self, server='10.1.53.220'):
        """初始化客户端"""
        self.ctx = Context('pva')
        self.pv_prefix = 'TPX4'
        
    def send_command(self, command):
        """发送命令并返回响应"""
        # 发送命令
        self.ctx.put(f'{self.pv_prefix}:Control', {'Request': command})
        
        # 等待处理
        time.sleep(0.2)
        
        # 获取响应
        response = self.ctx.get(f'{self.pv_prefix}:Control.Response')
        
        try:
            return json.loads(response)
        except:
            return {'status': 'error', 'message': response}
    
    def init(self):
        """初始化系统"""
        return self.send_command('runctrl=init')
    
    def start(self):
        """启动采集"""
        return self.send_command('runctrl=start')
    
    def stop(self):
        """停止采集"""
        return self.send_command('runctrl=stop')
    
    def load_config(self, filename, device='Device1'):
        """加载配置文件"""
        cmd = f'config=loadConfig {filename} {device}'
        return self.send_command(cmd)
    
    def write_register(self, reg_name, value, device='Device1'):
        """写入寄存器"""
        cmd = f'w_param=write {reg_name} {value} {device}'
        return self.send_command(cmd)
    
    def read_register(self, reg_name, device='Device1'):
        """读取寄存器（异步）"""
        cmd = f'r_param=read {reg_name} {device}'
        return self.send_command(cmd)
    
    def write_variable(self, param_path, value):
        """写入配置变量"""
        cmd = f'w_param=variable {param_path} {value}'
        return self.send_command(cmd)
    
    def read_variable(self, param_path):
        """读取配置变量"""
        cmd = f'r_param=variable {param_path}'
        return self.send_command(cmd)
    
    def monitor_stream(self, callback, duration=10):
        """监控异步消息流"""
        subscription = self.ctx.monitor(
            f'{self.pv_prefix}:Control.MonitorStream',
            callback
        )
        time.sleep(duration)
        subscription.close()
    
    def get_image(self):
        """获取图像数据"""
        return self.ctx.get(f'{self.pv_prefix}:Image')
    
    def close(self):
        """关闭连接"""
        self.ctx.close()

# 使用示例
if __name__ == '__main__':
    # 创建客户端
    client = TPX4Client()
    
    try:
        # 1. 加载配置
        print("Loading config...")
        result = client.load_config('device_config.json')
        print(f"Result: {result}")
        
        # 2. 初始化
        print("\nInitializing...")
        result = client.init()
        print(f"Result: {result}")
        
        # 3. 写入寄存器
        print("\nWriting register...")
        result = client.write_register('CTRL_REG', '0x0001')
        print(f"Result: {result}")
        
        # 4. 读取变量
        print("\nReading variable...")
        result = client.read_variable('Device1.threshold')
        print(f"Result: {result}")
        
        # 5. 启动采集
        print("\nStarting acquisition...")
        result = client.start()
        print(f"Result: {result}")
        
        # 6. 等待一段时间
        print("\nAcquiring data for 5 seconds...")
        time.sleep(5)
        
        # 7. 停止采集
        print("\nStopping acquisition...")
        result = client.stop()
        print(f"Result: {result}")
        
    finally:
        client.close()
```

---

### C++ 示例

```cpp
#include <pv/pvAccess.h>
#include <pv/clientFactory.h>
#include <iostream>

using namespace epics::pvAccess;
using namespace epics::pvData;

class TPX4Client {
private:
    ClientFactory::shared_pointer factory;
    ChannelProvider::shared_pointer provider;
    
public:
    TPX4Client() {
        ClientFactory::start();
        factory = ClientFactory::create();
        provider = factory->getProvider("pva");
    }
    
    void sendCommand(const std::string& command) {
        // 创建 Channel
        Channel::shared_pointer channel = 
            provider->createChannel("TPX4:Control");
        
        // 创建 PutRequest
        PVStructurePtr pvRequest = CreateRequest::create()->createRequest("field(Request)");
        
        // 创建 ChannelPut
        ChannelPut::shared_pointer channelPut = 
            channel->createChannelPut(nullptr, pvRequest);
        
        // 设置值
        PVStructurePtr pvStructure = channelPut->getPVStructure();
        PVStringPtr requestField = pvStructure->getSubField<PVString>("Request");
        requestField->put(command);
        
        // 执行 Put
        channelPut->put();
        
        std::cout << "Command sent: " << command << std::endl;
    }
    
    std::string getResponse() {
        Channel::shared_pointer channel = 
            provider->createChannel("TPX4:Control.Response");
        
        ChannelGet::shared_pointer channelGet = 
            channel->createChannelGet(nullptr, CreateRequest::create()->createRequest(""));
        
        PVStructurePtr pvStructure = channelGet->get();
        PVStringPtr responseField = pvStructure->getSubField<PVString>("value");
        
        return responseField->get();
    }
    
    ~TPX4Client() {
        ClientFactory::stop();
    }
};

int main() {
    TPX4Client client;
    
    // 发送命令
    client.sendCommand("runctrl=init");
    
    // 获取响应
    std::string response = client.getResponse();
    std::cout << "Response: " << response << std::endl;
    
    return 0;
}
```

---

## 故障排查

### 常见问题

#### 1. 连接超时 (Timeout)

**症状**: `pvget` 或 `pvput` 命令显示 "Error: Timeout"

**可能原因**:
- 服务器未运行
- 网络不通
- 防火墙阻止端口 5075
- 环境变量配置错误

**解决方法**:

```bash
# 检查服务器是否可达
ping 10.1.53.220

# 检查端口是否开放
telnet 10.1.53.220 5075

# 设置环境变量（如果在不同子网）
export EPICS_PVA_ADDR_LIST=10.1.53.220
export EPICS_PVA_AUTO_ADDR_LIST=NO

# 测试连接
pvlist 10.1.53.220:5075
```

---

#### 2. PV 未找到

**症状**: "Channel not found" 或 "PV does not exist"

**解决方法**:

```bash
# 列出所有可用的 PV
pvlist 10.1.53.220:5075

# 查看 PV 详细信息
pvinfo TPX4:Control
```

---

#### 3. 命令格式错误

**症状**: 响应显示 "Invalid command format"

**解决方法**:
- 确保使用 `key=value` 格式
- 检查命令类型是否正确 (`runctrl`, `w_param`, `r_param`, `config`, `seq_command`)
- 参考本文档的命令示例

---

#### 4. pvput 语法问题

**错误示例**:
```bash
# ❌ 错误 - 使用点号访问字段
pvput TPX4:Control.Request 'runctrl=init'  # 会超时

# ✅ 正确 - 使用结构体赋值语法
pvput TPX4:Control Request='runctrl=init'

# ✅ 正确 - 使用完整 JSON
pvput TPX4:Control '{"Request":"runctrl=init","Response":"","MonitorStream":""}'
```

---

#### 5. Python p4p 安装问题

**症状**: `ImportError: No module named 'p4p'`

**解决方法**:

```bash
# 方法 1: pip 安装
pip install p4p

# 方法 2: 从源码编译
git clone https://github.com/mdavidsaver/p4p.git
cd p4p
python setup.py install

# 方法 3: 使用 conda
conda install -c conda-forge p4p
```

---

## 技术支持

### 联系方式

- **项目路径**: `/home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/`
- **IOC 启动脚本**: `iocBoot/iocmonitorDAQ/st.cmd`
- **配置文件**: `monitorROSApp/src/pv_config.json`

### 日志查看

```bash
# 查看 IOC 日志
tail -f /tmp/ioc.log

# 查看核心转储（如果崩溃）
ls -lh /tmp/core-*
```

### 调试模式

```bash
# 启用 pvAccess 调试输出
export EPICS_PVA_DEBUG=5
pvget -d TPX4:Control
```

---

## 附录

### A. 环境变量完整列表

| 变量名 | 默认值 | 说明 |
|--------|--------|------|
| `EPICS_PVA_ADDR_LIST` | (空) | 服务器地址列表，用空格分隔 |
| `EPICS_PVA_AUTO_ADDR_LIST` | `YES` | 是否自动发现服务器 |
| `EPICS_PVA_SERVER_PORT` | `5075` | pvAccess 服务器端口 |
| `EPICS_PVA_BROADCAST_PORT` | `5076` | 广播端口 |
| `EPICS_PVA_CONN_TMO` | `30.0` | 连接超时（秒） |

### B. 响应状态码

| Status | 说明 |
|--------|------|
| `success` | 命令执行成功 |
| `error` | 命令执行失败 |
| `processing` | 异步命令处理中 |

### C. 常用寄存器列表

参见配置文件: `pv_config.json`

```json
{
  "pvs": [
    {"name": "CTRL_REG", "type": "structure"},
    {"name": "CFG_REG", "type": "structure"},
    {"name": "PLL_Center_Conf", "type": "structure"},
    {"name": "DATA_REG", "type": "structure"},
    {"name": "Temperature", "type": "scalar", "scalar_type": "double"},
    {"name": "Status", "type": "scalar", "scalar_type": "string"}
  ]
}
```

---

**文档版本**: 1.0  
**最后更新**: 2025-11-06  
**维护者**: TPX4 开发团队

