# ConfigParser 整合热力图配置功能 - 实现指南

## 📋 需要添加的代码

### 1. ConfigParser.h - 添加 HeatmapController 支持

在 `ConfigParser.h` 中添加：

```cpp
// 在文件开头的前向声明区域
class HeatmapController;  // 添加前向声明

class ConfigParser : public epics::pvDatabase::PVRecord, ... {
public:
    // ... 现有公共方法 ...
    
    // [新增] 设置 HeatmapController 指针
    void setHeatmapController(std::shared_ptr<HeatmapController> controller);
    
private:
    // ... 现有私有成员 ...
    
    // [新增] HeatmapController 指针
    std::shared_ptr<HeatmapController> m_heatmap_controller;
    
    // [新增] 处理热力图配置命令
    std::string handleHeatmapConfig(const rapidjson::Value& params);
};
```

### 2. ConfigParser.cpp - 实现热力图配置功能

#### 2.1 添加 setHeatmapController 实现

```cpp
void ConfigParser::setHeatmapController(std::shared_ptr<HeatmapController> controller) {
    m_heatmap_controller = controller;
    std::cout << "[ConfigParser] HeatmapController pointer set" << std::endl;
}
```

#### 2.2 添加 handleHeatmapConfig 实现

```cpp
std::string ConfigParser::handleHeatmapConfig(const rapidjson::Value& params) {
    std::cout << "[ConfigParser] Processing heatmap configuration command" << std::endl;
    
    if (!m_heatmap_controller) {
        std::cerr << "[ConfigParser] ERROR: HeatmapController not initialized" << std::endl;
        return "{\"status\":\"error\", \"message\":\"HeatmapController not initialized\"}";
    }
    
    try {
        // 1. 解析字段选择
        if (params.HasMember("field") && params["field"].IsString()) {
            std::string field = params["field"].GetString();
            std::cout << "[ConfigParser] Setting heatmap field: " << field << std::endl;
            m_heatmap_controller->setField(field);
        }
        
        // 2. 解析 binning
        if (params.HasMember("binning") && params["binning"].IsInt()) {
            int binning = params["binning"].GetInt();
            std::cout << "[ConfigParser] Setting heatmap binning: " << binning << std::endl;
            m_heatmap_controller->setBinning(binning);
        }
        
        // 3. 解析 colormap
        if (params.HasMember("colormap") && params["colormap"].IsString()) {
            std::string colormap = params["colormap"].GetString();
            std::cout << "[ConfigParser] Setting heatmap colormap: " << colormap << std::endl;
            m_heatmap_controller->setColormap(colormap);
        }
        
        // 4. 解析 range（可选）
        if (params.HasMember("min") && params.HasMember("max")) {
            if (params["min"].IsNumber() && params["max"].IsNumber()) {
                double min_val = params["min"].GetDouble();
                double max_val = params["max"].GetDouble();
                std::cout << "[ConfigParser] Setting heatmap range: [" << min_val << ", " << max_val << "]" << std::endl;
                m_heatmap_controller->setRange(min_val, max_val);
            }
        }
        
        // 5. 解析 enable/disable
        if (params.HasMember("enable") && params["enable"].IsBool()) {
            bool enable = params["enable"].GetBool();
            std::cout << "[ConfigParser] " << (enable ? "Enabling" : "Disabling") << " heatmap" << std::endl;
            if (enable) {
                m_heatmap_controller->start();
            } else {
                m_heatmap_controller->stop();
            }
        }
        
        return "{\"status\":\"success\", \"message\":\"Heatmap configuration updated\"}";
        
    } catch (const std::exception& e) {
        std::cerr << "[ConfigParser] Exception in handleHeatmapConfig: " << e.what() << std::endl;
        return "{\"status\":\"error\", \"message\":\"" + std::string(e.what()) + "\"}";
    }
}
```

#### 2.3 在 process() 方法中添加命令分发

在 `ConfigParser::process()` 的命令分发部分添加：

```cpp
void ConfigParser::process() {
    // ... 现有代码 ...
    
    // 解析 JSON 命令
    rapidjson::Document doc;
    doc.Parse(request_str.c_str());
    
    if (doc.HasParseError()) {
        // ... 错误处理 ...
        return;
    }
    
    if (!doc.HasMember("cmd") || !doc["cmd"].IsString()) {
        // ... 错误处理 ...
        return;
    }
    
    std::string cmd = doc["cmd"].GetString();
    std::string response_str;
    
    // ===== 添加热力图配置命令处理 =====
    if (cmd == "heatmapConfig") {
        std::cout << "[ConfigParser] Handling heatmap config command" << std::endl;
        response_str = handleHeatmapConfig(doc);
    }
    // ===== 现有命令处理 =====
    else if (cmd == "runctrl" || cmd == "wParam" || cmd == "rParam") {
        // 转发给 rosMonitor
        response_str = m_ros_monitor->deviceCtrl(request_str);
    }
    // ... 其他命令 ...
    
    // 写入响应
    pvResponse->put(response_str);
}
```

## 📡 客户端使用示例

### Python 示例

```python
from pvaccess import Channel
import json

# 连接到控制 PV
control = Channel("TPX4:Control")

# 示例 1: 设置热力图字段
cmd1 = {
    "cmd": "heatmapConfig",
    "field": "pixelTOA"
}
control.put({"Request": json.dumps(cmd1)})
response1 = control.get()["Response"]
print("Response:", response1)

# 示例 2: 设置 binning 和 colormap
cmd2 = {
    "cmd": "heatmapConfig",
    "binning": 4,
    "colormap": "viridis"
}
control.put({"Request": json.dumps(cmd2)})

# 示例 3: 设置完整配置
cmd3 = {
    "cmd": "heatmapConfig",
    "field": "pixelTOT",
    "binning": 2,
    "colormap": "jet",
    "min": 0,
    "max": 1000,
    "enable": True
}
control.put({"Request": json.dumps(cmd3)})
```

### Shell 命令示例

```bash
# 设置热力图字段
pvput TPX4:Control.Request '{"cmd":"heatmapConfig", "field":"pixelTOA"}'

# 查看响应
pvget TPX4:Control.Response

# 设置 binning
pvput TPX4:Control.Request '{"cmd":"heatmapConfig", "binning":4}'

# 设置完整配置
pvput TPX4:Control.Request '{
  "cmd": "heatmapConfig",
  "field": "pixelTOT",
  "binning": 2,
  "colormap": "jet",
  "min": 0,
  "max": 1000,
  "enable": true
}'
```

## 🔧 需要的 HeatmapController 接口

确保 `HeatmapController` 有以下公共方法：

```cpp
class HeatmapController {
public:
    void setField(const std::string& field_name);
    void setBinning(int binning);
    void setColormap(const std::string& colormap_name);
    void setRange(double min_val, double max_val);
    void start();  // 启用热力图生成
    void stop();   // 禁用热力图生成
    
    // ... 其他方法 ...
};
```

## 📊 JSON 命令格式说明

### heatmapConfig 命令参数

| 参数 | 类型 | 必需 | 说明 | 示例值 |
|------|------|------|------|--------|
| cmd | string | ✅ | 固定为 "heatmapConfig" | "heatmapConfig" |
| field | string | ⬜ | 数据字段名 | "pixelTOA", "pixelTOT" |
| binning | int | ⬜ | 像素合并因子 | 1, 2, 4, 8 |
| colormap | string | ⬜ | 色彩映射方案 | "viridis", "jet", "hot" |
| min | number | ⬜ | 数值范围最小值 | 0, 100 |
| max | number | ⬜ | 数值范围最大值 | 1000, 10000 |
| enable | boolean | ⬜ | 启用/禁用热力图 | true, false |

### 响应格式

成功响应：
```json
{
  "status": "success",
  "message": "Heatmap configuration updated"
}
```

错误响应：
```json
{
  "status": "error",
  "message": "错误描述信息"
}
```

## ✅ 实现检查清单

- [ ] 在 `ConfigParser.h` 中添加 `m_heatmap_controller` 成员变量
- [ ] 在 `ConfigParser.h` 中声明 `setHeatmapController()` 方法
- [ ] 在 `ConfigParser.h` 中声明 `handleHeatmapConfig()` 方法
- [ ] 在 `ConfigParser.cpp` 中实现 `setHeatmapController()`
- [ ] 在 `ConfigParser.cpp` 中实现 `handleHeatmapConfig()`
- [ ] 在 `ConfigParser::process()` 中添加 "heatmapConfig" 命令处理
- [ ] 在构造函数中初始化 `m_heatmap_controller = nullptr`
- [ ] 验证 `HeatmapController` 有所需的公共方法
- [ ] 更新 `ioc_registrar.cpp` 调用 `setHeatmapController()`
- [ ] 编译测试
- [ ] 功能测试

## 🚀 测试步骤

### 1. 编译
```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean
make
```

### 2. 启动 IOC
```bash
cd iocBoot/iocmonitorDAQ
../../bin/linux-aarch64/monitorROS st.cmd
```

### 3. 验证 PV
```bash
pvlist | grep TPX4
pvinfo TPX4:Control
```

### 4. 测试命令
```bash
# 测试热力图配置
pvput TPX4:Control.Request '{"cmd":"heatmapConfig", "field":"pixelTOA"}'
pvget TPX4:Control.Response

# 应该看到：
# {"status":"success", "message":"Heatmap configuration updated"}
```

## 📝 注意事项

1. **空指针检查**: 在 `handleHeatmapConfig()` 中始终检查 `m_heatmap_controller` 是否为 null
2. **异常处理**: 所有 HeatmapController 方法调用都应该在 try-catch 块中
3. **参数验证**: 验证 binning、range 等参数的有效性
4. **日志输出**: 添加详细的日志便于调试
5. **向后兼容**: 如果暂时保留 HeatmapConfigHandler，确保两者不冲突

## 🎯 优势

整合到 ConfigParser 后：
- ✅ 统一的命令接口
- ✅ 一致的错误处理
- ✅ 集中的日志管理
- ✅ 简化的客户端代码
- ✅ 更好的可维护性

