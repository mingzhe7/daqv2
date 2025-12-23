# 新架构说明：ConfigParser 整合方案

## 📋 架构变更概述

### 旧架构（三个独立类）
```
┌─────────────────┐
│  rosMonitor     │
└────────┬────────┘
         │
    ┌────┴────┬──────────┬──────────────┐
    │         │          │              │
┌───▼───┐ ┌──▼──┐ ┌─────▼────┐  ┌──────▼─────┐
│Command│ │Config│ │  Status  │  │  Heatmap   │
│Handler│ │Recv  │ │Publisher │  │  Config    │
└───────┘ └──────┘ └──────────┘  └────────────┘
```

### 新架构（ConfigParser 整合）
```
┌─────────────────┐
│  rosMonitor     │
└────────┬────────┘
         │
    ┌────┴────┬──────────────┐
    │         │              │
┌───▼────────────┐    ┌──────▼─────┐
│ ConfigParser   │    │  Heatmap   │
│ ┌────────────┐ │    │  Config    │
│ │ Request    │ │    └────────────┘
│ │ Response   │ │
│ │MonitorStrea│ │
│ └────────────┘ │
└────────────────┘
```

## 🎯 ConfigParser 整合的三大功能

### 1. CommandHandler 功能
- **字段**: `Request` / `Response`
- **用途**: 接收并执行 DAQ 控制命令（init, start, stop, 等）
- **示例**:
  ```json
  Request:  {"cmd": "runctrl", "value": "start"}
  Response: {"status": "success", "message": "System started"}
  ```

### 2. ConfigReceiver 功能
- **字段**: `Request` / `Response`
- **用途**: 接收硬件配置命令（寄存器读写、参数设置）
- **示例**:
  ```json
  Request:  {"cmd": "writeReg", "register": "ControlReg", "value": "0x1234"}
  Response: {"status": "success", "message": "Register written"}
  ```

### 3. StatusPublisher 功能
- **字段**: `MonitorStream`
- **用途**: 定期发布系统状态（速率、温度、事件数等）
- **示例**:
  ```json
  MonitorStream: {
    "timestamp": "2025-10-21T10:30:00",
    "dataRate": 125.5,
    "eventCount": 1000000,
    "temperature": 45.2,
    "status": "running"
  }
  ```

## 🔧 必要的代码修改

### 1. 修改 rosMonitor.h
需要将 `pConfig` 改为 public 或添加 getter：

```cpp
// 在 rosMonitor.h 中添加
class rosMonitor : public rosDevice {
public:
    // 新增：供 ConfigParser 访问
    config::configManager* getConfigManager() { return pConfig; }
    
    // 现有的 deviceCtrl 接口已经存在，ConfigParser 会调用
    std::string deviceCtrl(const std::string& request);
    std::string deviceCtrl(const std::string& request, 
                          void (*callback)(const std::string&, const std::string&, void*),
                          void* user_data);
    
    // ... 其他成员
};
```

### 2. 替换 ioc_registrar.cpp
将旧的 `ioc_registrar.cpp` 替换为 `ioc_registrar_new.cpp`：

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src
cp ioc_registrar.cpp ioc_registrar.cpp.bak  # 备份
mv ioc_registrar_new.cpp ioc_registrar.cpp  # 替换
```

### 3. 更新 Makefile（如果需要）
确保不再编译旧的三个类：

```makefile
# 移除或注释掉
# monitorROSSupport_SRCS += CommandHandler.cpp
# monitorROSSupport_SRCS += ConfigReceiver.cpp
# monitorROSSupport_SRCS += StatusPublisher.cpp

# 确保包含 ConfigParser
monitorROSSupport_SRCS += ConfigParser.cpp
```

## 📡 PV 访问方式变化

### 旧架构访问方式
```bash
# 命令控制
pvput TPX4:DAQ:Control '{"cmd": "start"}'

# 配置接收
pvput TPX4:Config '{"register": "ControlReg", "value": "0x1234"}'

# 状态监控
pvget TPX4:Status
```

### 新架构访问方式（统一接口）
```bash
# 所有操作都通过 TPX4:Control

# 1. 命令控制
pvput TPX4:Control.Request '{"cmd": "runctrl", "value": "start"}'
pvget TPX4:Control.Response

# 2. 配置设置
pvput TPX4:Control.Request '{"cmd": "writeReg", "register": "ControlReg", "value": "0x1234"}'
pvget TPX4:Control.Response

# 3. 状态监控（自动更新）
pvmonitor TPX4:Control.MonitorStream
```

## ✅ 优势

1. **简化架构**: 一个统一接口替代三个独立类
2. **易于维护**: 减少代码重复，集中管理逻辑
3. **灵活性强**: 可以通过 JSON 配置动态添加 PV
4. **统一访问**: 客户端只需连接一个 PV 即可完成所有操作

## 🚀 部署步骤

1. **修改 rosMonitor.h**：添加 `getConfigManager()` 方法
2. **替换 ioc_registrar.cpp**：使用新版本
3. **编译**：
   ```bash
   cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmg
   make clean
   make
   ```
4. **测试**：
   ```bash
   cd iocBoot/iocmonitorDAQ
   ../../bin/linux-aarch64/monitorROS st.cmd
   ```
5. **验证 PV**：
   ```bash
   pvlist | grep TPX4:Control
   pvinfo TPX4:Control
   ```

## 📝 注意事项

1. 配置文件路径需要根据实际部署环境调整
2. ConfigParser 在构造时会自动启动监控线程
3. MonitorStream 默认 1 秒更新一次，可通过配置修改
4. 确保 JSON 配置文件存在且格式正确

## 🔗 相关文件

- 新注册器：`monitorROSApp/src/ioc_registrar_new.cpp`
- ConfigParser：`monitorROSApp/src/ConfigParser.cpp`
- ConfigParser 头文件：`monitorROSApp/src/ConfigParser.h`
- 启动脚本：`iocBoot/iocmonitorDAQ/st.cmd`

