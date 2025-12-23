# 热力图架构优化方案

## 🎯 核心问题

**当前架构**：热力图配置通过独立的 `HeatmapConfigHandler` PV  
**优化方案**：热力图配置也通过 `ConfigParser` 统一转发

您的建议是**完全正确的**！

## 📊 当前架构 vs 优化架构

### ❌ 当前架构（不统一）

```
┌──────────────┐
│ EPICS Client │
└──────┬───────┘
       │
   ┌───┴────────────────┬────────────────┐
   │                    │                │
   ↓                    ↓                ↓
TPX4:Control      TPX4:Heatmap:Config  TPX4:Image
(ConfigParser)    (HeatmapConfigHandler) (EpicsPvServer)
   │                    │                ↑
   │                    │                │
   ↓                    ↓                │
rosMonitor ──→ HeatmapController ───────┘
```

**问题**：
- ❌ 控制接口不统一（两个入口）
- ❌ 客户端需要连接多个 PV
- ❌ 架构不一致

### ✅ 优化架构（统一接口）

```
┌──────────────┐
│ EPICS Client │
└──────┬───────┘
       │
   ┌───┴──────────────┐
   │                  │
   ↓                  ↓
TPX4:Control      TPX4:Image
(ConfigParser)    (EpicsPvServer)
   │                  ↑
   │ 转发所有命令      │ 只负责数据发布
   ↓                  │
rosMonitor ──────────┐│
   │                 ││
   └→ HeatmapController ┘
```

**优势**：
- ✅ 统一的控制入口（只有 TPX4:Control）
- ✅ 数据流和控制流分离
- ✅ 架构一致性

## 🔧 功能分类

### 控制流（通过 ConfigParser）
所有**配置、命令、控制**类操作都应该走 ConfigParser：

```bash
# 1. 系统控制命令
pvput TPX4:Control.Request '{"cmd":"runctrl", "value":"start"}'

# 2. 硬件配置命令
pvput TPX4:Control.Request '{"cmd":"writeReg", "register":"CR", "value":"0x1234"}'

# 3. 热力图配置命令（新增）
pvput TPX4:Control.Request '{
  "cmd": "heatmapConfig",
  "field": "pixelTOA",
  "binning": 4,
  "colormap": "viridis"
}'

# 4. 状态查询
pvget TPX4:Control.Response
pvmonitor TPX4:Control.MonitorStream
```

### 数据流（保持独立 PV）
**只有数据发布**使用独立的 PV：

```bash
# 图像数据流（保持独立）
pvmonitor TPX4:Image
```

## 🏗️ 实现方案

### 方案 A：完全整合（推荐）

**删除 HeatmapConfigHandler**，将其功能整合到 ConfigParser：

```cpp
// ioc_registrar.cpp
void registerDaqApplication(const char* prefix) {
    // 1. 创建 rosMonitor（业务逻辑层）
    g_pRosMonitor = std::make_unique<rosMonitor>(...);
    
    // 2. 创建 HeatmapController（热力图业务逻辑）
    g_pHeatmapController = std::make_shared<HeatmapController>(g_pImageRecord);
    
    // 3. 创建 ConfigParser（统一控制接口）
    g_pConfigParser = ConfigParser::create(
        pv_prefix + ":Control",
        g_pRosMonitor.get(),
        pv_config_path,
        mapping_path
    );
    
    // 4. 将 HeatmapController 注入到 ConfigParser
    g_pConfigParser->setHeatmapController(g_pHeatmapController);
    
    // 5. 创建 Image PV（只负责数据发布）
    g_pImageRecord = EpicsPvServer::create(pv_prefix + ":Image");
    
    // ❌ 删除：不再创建 HeatmapConfigHandler
    // g_pHeatmapConfigRecord = HeatmapConfigHandler::create(...);
}
```

### ConfigParser 需要添加的功能

```cpp
// ConfigParser.h
class ConfigParser : public epics::pvDatabase::PVRecord {
public:
    // 新增：设置 HeatmapController
    void setHeatmapController(std::shared_ptr<HeatmapController> controller);
    
private:
    std::shared_ptr<HeatmapController> m_heatmap_controller;
    
    // 新增：处理热力图配置命令
    std::string handleHeatmapConfig(const rapidjson::Value& params);
};

// ConfigParser.cpp
std::string ConfigParser::handleHeatmapConfig(const rapidjson::Value& params) {
    if (!m_heatmap_controller) {
        return "{\"status\":\"error\", \"message\":\"HeatmapController not initialized\"}";
    }
    
    // 解析参数
    std::string field = params["field"].GetString();
    int binning = params.HasMember("binning") ? params["binning"].GetInt() : 1;
    std::string colormap = params.HasMember("colormap") ? params["colormap"].GetString() : "viridis";
    
    // 调用 HeatmapController
    m_heatmap_controller->setField(field);
    m_heatmap_controller->setBinning(binning);
    m_heatmap_controller->setColormap(colormap);
    
    return "{\"status\":\"success\", \"message\":\"Heatmap config updated\"}";
}

void ConfigParser::process() {
    // ... 现有代码 ...
    
    // 解析命令
    std::string cmd = doc["cmd"].GetString();
    
    if (cmd == "heatmapConfig") {
        response_str = handleHeatmapConfig(doc);
    } else if (cmd == "runctrl") {
        // ... 现有逻辑 ...
    }
    // ... 其他命令 ...
}
```

### 方案 B：保留但标记为废弃（过渡方案）

如果暂时不想删除 HeatmapConfigHandler，可以保留但标记为废弃：

```cpp
// 保留旧接口但添加警告
g_pHeatmapConfigRecord = HeatmapConfigHandler::create(
    pv_prefix + ":Heatmap:Config",  // 旧 PV
    g_pHeatmapController
);
master->addRecord(g_pHeatmapConfigRecord);
std::cout << "⚠️  WARNING: " << pv_prefix << ":Heatmap:Config is DEPRECATED" << std::endl;
std::cout << "    Please use " << pv_prefix << ":Control instead" << std::endl;
```

## 📡 客户端使用示例

### 统一接口使用方式

```python
from pvaccess import Channel

# 1. 创建统一的控制通道
control_ch = Channel("TPX4:Control")

# 2. 系统控制
control_ch.put({
    "Request": '{"cmd":"runctrl", "value":"start"}'
})

# 3. 热力图配置（新方式）
control_ch.put({
    "Request": '{"cmd":"heatmapConfig", "field":"pixelTOA", "binning":4}'
})

# 4. 硬件配置
control_ch.put({
    "Request": '{"cmd":"writeReg", "register":"ControlReg", "value":"0x1234"}'
})

# 5. 获取响应
response = control_ch.get()["Response"]

# 6. 监控状态（自动推送）
def on_status_update(value):
    print(f"Status: {value['MonitorStream']}")

control_ch.subscribe("MonitorStream", on_status_update)

# 7. 订阅图像数据（数据流保持独立）
image_ch = Channel("TPX4:Image")
image_ch.subscribe("value", on_image_update)
```

## 🎨 架构原则总结

### ✅ 应该通过 ConfigParser 的功能
- 系统控制（init, start, stop）
- 硬件配置（寄存器读写）
- 参数设置（阈值、增益等）
- **热力图配置**（字段选择、binning、colormap）
- 状态查询
- 任何**控制类**操作

### ✅ 应该保持独立 PV 的功能
- 图像数据流（高频数据传输）
- 大块数据发布（NDArray）
- 实时流数据（可能需要特殊的网络优化）
- 任何**数据流**操作

### 核心原则
```
控制流 → ConfigParser（统一接口）
数据流 → 独立 PV（性能优化）
```

## 🚀 迁移步骤

### 步骤 1：修改 ConfigParser
```bash
cd monitorROSApp/src
# 编辑 ConfigParser.h 添加 HeatmapController 支持
# 编辑 ConfigParser.cpp 添加 handleHeatmapConfig()
```

### 步骤 2：修改 ioc_registrar.cpp
```cpp
// 删除 HeatmapConfigHandler 创建代码
// 添加 setHeatmapController() 调用
```

### 步骤 3：更新客户端
```bash
# 将所有使用 TPX4:Heatmap:Config 的代码
# 改为使用 TPX4:Control.Request
```

### 步骤 4：可选清理
```bash
# 可以删除（或归档）以下文件
# - HeatmapConfigHandler.h
# - HeatmapConfigHandler.cpp
```

## 📊 最终的 PV 结构

```
TPX4:Control          ← 统一控制接口（ConfigParser）
  ├─ Request          ← 所有命令入口（包括热力图配置）
  ├─ Response         ← 命令执行结果
  └─ MonitorStream    ← 状态监控推送

TPX4:Image            ← 图像数据发布（EpicsPvServer）
  └─ value            ← NDArray 数据流

TPX4:AvailableFields  ← 可用字段列表（只读）
  └─ value            ← 字段名数组
```

## ✅ 总结

您的建议**完全正确**！热力图的**配置**应该通过 ConfigParser 转发，理由：

1. ✅ **架构一致性**：所有控制命令都走统一入口
2. ✅ **简化客户端**：只需连接一个 PV 完成所有控制
3. ✅ **清晰分层**：控制流 vs 数据流分离
4. ✅ **易于维护**：集中的命令处理逻辑
5. ✅ **扩展性好**：添加新功能不需要新 PV

**但要保留**：
- TPX4:Image（数据发布 PV）- 因为这是数据流，不是控制流
- HeatmapController（业务逻辑类）- 负责实际的热力图处理

**应该删除**：
- HeatmapConfigHandler（控制 PV）- 功能整合到 ConfigParser

