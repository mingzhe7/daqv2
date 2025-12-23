# 正确的架构层次说明

## 🏗️ 正确的分层架构

```
┌─────────────────────────────────────────────┐
│          EPICS 客户端                        │
│     (GUI, pvAccess, caput/caget)           │
└──────────────────┬──────────────────────────┘
                   │ PV 协议
                   ↓
┌─────────────────────────────────────────────┐
│    【控制接口层】ConfigParser                │
│  - 接收外部 PV 请求                          │
│  - Request/Response/MonitorStream 字段      │
│  - 解析 JSON 命令                            │
│  - 整合了 CommandHandler + ConfigReceiver   │
│    + StatusPublisher 功能                   │
└──────────────────┬──────────────────────────┘
                   │ deviceCtrl()
                   ↓
┌─────────────────────────────────────────────┐
│    【业务逻辑层】rosMonitor                   │
│  - 状态机管理 (init/start/stop)             │
│  - 命令分发和执行                            │
│  - 硬件资源协调                              │
│  - configManager 管理                       │
└──────────────────┬──────────────────────────┘
                   │
         ┌─────────┼─────────┬──────────┐
         ↓         ↓         ↓          ↓
    ┌────────┐ ┌──────┐ ┌────────┐ ┌───────┐
    │  DMA   │ │ RBCP │ │ Packer │ │Builder│
    │ Client │ │Config│ │        │ │       │
    └────┬───┘ └───┬──┘ └───┬────┘ └───┬───┘
         │         │        │          │
         └─────────┴────────┴──────────┘
                   ↓
         【硬件层】FPGA/DMA/Network
```

## 📡 数据流向

### 1. 命令下发流程
```
Client → ConfigParser.Request → rosMonitor.deviceCtrl() → 硬件模块
```

### 2. 响应返回流程
```
硬件模块 → rosMonitor → ConfigParser.Response → Client
```

### 3. 状态监控流程
```
硬件模块 → rosMonitor → ConfigParser.MonitorStream → Client (自动推送)
```

## 🔑 关键点说明

### ConfigParser（上层控制接口）
- **定位**: EPICS PV Record，对外暴露的控制接口
- **职责**:
  1. 接收来自 EPICS 客户端的请求
  2. 解析 JSON 格式的命令
  3. 调用 rosMonitor 的 `deviceCtrl()` 方法
  4. 将执行结果返回给客户端
  5. 定期从 rosMonitor 读取状态并发布到 MonitorStream
  
- **不做的事**:
  - ❌ 不直接操作硬件
  - ❌ 不直接管理状态机
  - ❌ 只通过 rosMonitor 提供的接口操作

### rosMonitor（下层业务逻辑）
- **定位**: 核心业务逻辑控制器
- **职责**:
  1. 实现状态机 (init/configure/start/stop)
  2. 管理所有硬件模块 (DMA, RBCP, Packer, Builder)
  3. 处理配置参数 (通过 configManager)
  4. 执行具体的业务逻辑
  
- **对外接口**:
  ```cpp
  std::string deviceCtrl(const std::string& request);
  std::string deviceCtrl(const std::string& request, callback, user_data);
  ```

## 📝 创建顺序和依赖关系

### 正确的创建顺序：
```cpp
// 1. 先创建底层业务逻辑
g_pRosMonitor = std::make_unique<rosMonitor>(...);

// 2. 再创建上层控制接口（依赖 rosMonitor）
g_pConfigParser = ConfigParser::create(
    "TPX4:Control", 
    g_pRosMonitor.get(),  // 传递 rosMonitor 指针
    pv_config_path,
    mapping_path
);

// 3. ConfigParser 需要访问 configManager
g_pConfigParser->setConfigManager(g_pRosMonitor->getConfigManager());
```

### 为什么 ConfigParser 需要 configManager？

虽然 ConfigParser 是上层，但它需要 configManager 来实现：
1. **PV 映射功能**: 将 EPICS PV 字段映射到 configManager 参数
2. **自动同步**: 定期读取 configManager 参数并更新到 PV
3. **监控功能**: 从 configManager 读取状态信息发布到 MonitorStream

这种设计是**依赖注入**模式，ConfigParser 不拥有 configManager，只是引用它。

## 🎯 命令处理示例

### 示例 1: 启动系统
```
1. Client 发送: pvput TPX4:Control.Request '{"cmd":"runctrl", "value":"start"}'

2. ConfigParser 接收并解析

3. ConfigParser 调用: m_ros_monitor->deviceCtrl("runctrl=start")

4. rosMonitor 执行:
   - 检查状态机
   - 启动 DMA
   - 启动 Packer
   - 启动 Builder
   - 返回 {"status":"success", "message":"System started"}

5. ConfigParser 将结果写入 Response 字段

6. Client 读取: pvget TPX4:Control.Response
```

### 示例 2: 写寄存器
```
1. Client: pvput TPX4:Control.Request '{"cmd":"writeReg", "register":"ControlReg", "value":"0x1234"}'

2. ConfigParser 解析并调用: m_ros_monitor->deviceCtrl("wParam=writeReg ControlReg 0x1234")

3. rosMonitor 调用: pRbcp->writeRegisterByName("Device1", "ControlReg", "0x1234")

4. RBCP 通过 UDP 发送寄存器写命令到 FPGA

5. 返回结果到 ConfigParser.Response
```

### 示例 3: 状态监控（自动）
```
1. ConfigParser 后台线程每 1 秒运行一次

2. 从 configManager 读取:
   - 数据速率
   - 事件计数
   - 温度
   - 系统状态

3. 组装成 JSON: {"dataRate": 125.5, "eventCount": 1000000, ...}

4. 写入 MonitorStream 字段

5. 所有订阅的客户端自动收到更新
```

## ✅ 架构优势

1. **清晰分层**: 接口层 ↔ 业务逻辑层 ↔ 硬件层
2. **低耦合**: ConfigParser 只通过定义良好的接口访问 rosMonitor
3. **易测试**: 可以模拟 rosMonitor 来测试 ConfigParser
4. **易扩展**: 可以添加多个不同的接口层（REST API, WebSocket 等）

## 🔧 rosMonitor 需要提供的接口

```cpp
// rosMonitor.h
class rosMonitor : public rosDevice {
public:
    // 1. 命令执行接口（已存在）
    std::string deviceCtrl(const std::string& request);
    std::string deviceCtrl(const std::string& request, 
                          void (*callback)(const std::string&, const std::string&, void*),
                          void* user_data);
    
    // 2. ConfigManager 访问接口（需要添加）
    config::configManager* getConfigManager() { return pConfig; }
    
    // 3. 状态查询接口（可选，用于 MonitorStream）
    std::string getStatusJson() const;
    double getDataRate() const;
    uint64_t getEventCount() const;
    double getTemperature() const;
    std::string getSystemState() const;
};
```

## 📊 总结

**ConfigParser 的定位**：
- ✅ 是对外的 **控制接口层**
- ✅ 在 rosMonitor **之上**
- ✅ 将命令 **转发** 给 rosMonitor
- ✅ 整合了三个旧类的功能（CommandHandler, ConfigReceiver, StatusPublisher）
- ✅ 通过依赖注入访问 configManager（但不拥有它）

**rosMonitor 的定位**：
- ✅ 是核心的 **业务逻辑层**
- ✅ 在 ConfigParser **之下**
- ✅ 实际执行所有的控制逻辑
- ✅ 拥有并管理 configManager
- ✅ 管理所有硬件模块

