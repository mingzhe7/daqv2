# ConfigParser 使用说明

## 概述

ConfigParser 现在支持从本地 JSON 配置文件动态创建 PV，并能够定期从 `configManager` 读取数据更新 PV 的值。

## 配置文件

### 1. PV 配置文件 (`pv_config.json`)

定义要创建的 PV 列表及其结构：

```json
{
    "pvs": [
        {
            "name": "CTRL_REG",
            "type": "structure",
            "fields": {
                "ENABLE": "int",
                "MODE": "int",
                "INT_ACK": "int"
            }
        },
        {
            "name": "Temperature",
            "type": "scalar",
            "scalar_type": "double"
        }
    ]
}
```

**字段说明：**
- `name`: PV 名称
- `type`: PV 类型，可以是 `structure`（结构体）或 `scalar`（标量）
- `fields`: 对于结构体类型，定义包含的字段及其类型
- `scalar_type`: 对于标量类型，定义数据类型（int, double, string, float, long 等）

### 2. PV 映射配置文件 (`pv_mapping.json`)

定义 PV 字段如何映射到 `configManager` 中的存储位置：

```json
{
    "mappings": [
        {
            "pv_name": "CTRL_REG",
            "fields": [
                {
                    "field_name": "ENABLE",
                    "config_path": "CTRL_REG.ENABLE",
                    "update_interval": 1.0
                },
                {
                    "field_name": "MODE",
                    "config_path": "CTRL_REG.MODE",
                    "update_interval": 1.0
                }
            ]
        },
        {
            "pv_name": "Temperature",
            "config_path": "system.temperature",
            "update_interval": 2.0
        }
    ]
}
```

**字段说明：**
- `pv_name`: 对应 PV 的名称
- `fields`: 对于结构体 PV，定义每个字段的映射
  - `field_name`: PV 中的字段名
  - `config_path`: 在 configManager 中的路径
  - `update_interval`: 更新间隔（秒）
- `config_path`: 对于标量 PV，直接指定在 configManager 中的路径

## 命令类型

ConfigParser 支持四种命令类型：

1. **Devicectrl=w Param=xxx** - 写某个变量的值
2. **Devicectrl=r param2** - 读某个变量的值（使用回调机制）
3. **Devicectrl=w runctrl=init/conf/start/stop** - FSM 状态机控制
4. **Devicectrl=x conf1/conf2** - 执行配置段（如 Device1.TPX.Init）

对于**读取命令（类型2）**，ConfigParser 提供了回调机制，使得 rosMonitor 可以异步返回查询结果。

## 使用方法

### 1. 创建 ConfigParser

```cpp
// 创建 ConfigParser 实例
ConfigParserPtr parser = ConfigParser::create(
    "ConfigParserRecord",           // PV 记录名称
    p_ros_monitor,                   // rosMonitor 指针
    "pv_config.json",               // PV 配置文件路径
    "pv_mapping.json"               // PV 映射文件路径
);

// 设置 configManager 指针
config::configManager* pConfig = config::configManager::getInstance();
parser->setConfigManager(pConfig);
```

### 2. 读取命令的回调机制

当发送读取命令时，工作流程如下：

```
用户 → ConfigParser.process()
         ↓
    检测到 "Devicectrl=r" 命令
         ↓
    调用 rosMonitor->deviceCtrl(request, callback, this)
         ↓
    rosMonitor 从 configManager 读取值
         ↓
    rosMonitor 调用 callback(param_name, value, user_data)
         ↓
    ConfigParser::onReadResult() 静态方法
         ↓
    ConfigParser::handleReadResult() 实例方法
         ↓
    将结果写入 Response PV
         ↓
    用户接收到结果
```

**示例：发送读取命令**

```
Request PV: "Devicectrl=r CTRL_REG.ENABLE"
Response PV: {"status":"pending", "message":"Read request submitted..."}
         (稍后)
Response PV: {"status":"success", "command":"read", "param":"CTRL_REG.ENABLE", "value":1}
```

### 3. 工作流程

1. **初始化阶段**：
   - 从 `pv_config.json` 读取配置并创建 PV
   - 从 `pv_mapping.json` 加载 PV 到 configManager 的映射关系

2. **运行阶段**：
   - 后台监控线程定期运行（默认 1 秒间隔）
   - 自动从 configManager 读取配置的路径的值
   - 将读取的值更新到对应的 PV 字段

3. **数据流**：
   ```
   configManager (存储) 
         ↓
   updatePvFromConfigManager() (读取并转换)
         ↓
   PV Fields (EPICS PV Access)
         ↓
   MonitorStream (JSON 输出)
   ```

## 命令示例

### 业务命令（转发给 rosMonitor）

#### 1. 写入参数命令

```
Request: "Devicectrl=w CTRL_REG.ENABLE=1"
Response: {"status":"success", "message":"Write command forwarded."}
```

#### 2. 读取参数命令（使用回调）

```
Request: "Devicectrl=r CTRL_REG.ENABLE"
Response (立即): {"status":"pending", "message":"Read request submitted..."}
Response (回调): {"status":"success", "command":"read", "param":"CTRL_REG.ENABLE", "value":1}
```

#### 3. FSM 状态机控制

```
Request: "Devicectrl=w runctrl=init"
Response: {"status":"success", "message":"FSM command 'init' executed."}

Request: "Devicectrl=w runctrl=start"
Response: {"status":"success", "message":"FSM command 'start' executed."}
```

#### 4. 执行配置段

```
Request: "Devicectrl=x Device1.TPX.Init"
Response: {"status":"success", "message":"Sequence 'Device1.TPX.Init' triggered."}
```

### 元命令（ConfigParser 内部处理）

#### 1. write_pv - 写入 PV

**标量 PV：**
```json
{
    "command": "write_pv",
    "params": {
        "name": "Temperature",
        "value": 25.5
    }
}
```

**结构体 PV：**
```json
{
    "command": "write_pv",
    "params": {
        "name": "CTRL_REG",
        "fields": {
            "ENABLE": 1,
            "MODE": 2,
            "INT_ACK": 0
        }
    }
}
```

### 2. read_pv - 读取 PV

```json
{
    "command": "read_pv",
    "params": {
        "name": "CTRL_REG"
    }
}
```

**响应示例（结构体）：**
```json
{
    "status": "success",
    "name": "CTRL_REG",
    "fields": {
        "ENABLE": 1,
        "MODE": 2,
        "INT_ACK": 0
    }
}
```

**响应示例（标量）：**
```json
{
    "status": "success",
    "name": "Temperature",
    "value": 25.5
}
```

### 3. start_monitoring - 开始监控

```json
{
    "command": "start_monitoring",
    "params": {
        "pvs": ["CTRL_REG", "Temperature"],
        "interval": 1.0
    }
}
```

### 4. stop_monitoring - 停止监控

```json
{
    "command": "stop_monitoring",
    "params": {
        "pvs": ["Temperature"]
    }
}
```

## 数据类型支持

- **int**: 32位整数
- **long**: 64位整数  
- **double**: 双精度浮点数
- **float**: 单精度浮点数
- **string**: 字符串
- **short**: 短整数
- **byte**: 字节

## 线程安全

ConfigParser 使用多个互斥锁保证线程安全：
- `m_pv_map_mutex`: 保护 PV 列表
- `m_mapping_mutex`: 保护映射配置
- `m_monitor_list_mutex`: 保护监控列表

## 回调机制技术细节

### 为什么需要回调？

读取命令（`Devicectrl=r`）需要从 configManager 查询数据，这个过程可能需要一些时间。使用回调机制可以：
1. 避免阻塞 ConfigParser 的主线程
2. 支持异步处理，提高响应性
3. 允许 rosMonitor 在数据就绪时主动通知 ConfigParser

### 回调函数签名

```cpp
typedef void (*ReadResultCallback)(
    const std::string& param_name,  // 参数名
    const std::string& value,        // 读取到的值（JSON 格式）
    void* user_data                  // ConfigParser 实例指针
);
```

### 实现细节

1. **ConfigParser::getReadResultCallback()** - 返回静态回调函数指针
2. **ConfigParser::onReadResult()** - 静态方法，接收回调并转发到实例方法
3. **ConfigParser::handleReadResult()** - 实例方法，处理读取结果并更新 Response PV
4. **rosMonitor::deviceCtrl(request, callback, user_data)** - 重载版本，支持回调

### 线程安全保证

- 使用 `m_read_request_mutex` 保护待处理请求列表
- Response PV 更新时使用 `lock()/unlock()` 保证线程安全
- 回调函数在 rosMonitor 的线程上下文中执行

## 注意事项

1. **configManager 必须先初始化**：在调用 `setConfigManager()` 之前，确保 configManager 已经正确初始化
2. **路径格式**：configManager 中的路径使用点号分隔，如 "device.category.field"
3. **类型匹配**：确保 PV 字段类型与 configManager 中存储的数据类型兼容
4. **更新频率**：合理设置 `update_interval`，避免过于频繁的更新影响性能
5. **回调超时**：如果 rosMonitor 长时间未调用回调，可能需要实现超时机制

## 调试

启用详细日志查看运行状态：
```cpp
std::cout << "[ConfigParser] ..." << std::endl;  // 正常信息
std::cerr << "[ConfigParser] ..." << std::endl;  // 错误信息
```

## 示例完整配置

查看项目中的示例文件：
- `pv_config.json` - PV 定义示例
- `pv_mapping.json` - 映射配置示例

