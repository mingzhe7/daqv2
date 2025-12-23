# ConfigParser 修改指南

## 📋 需要修改的文件

1. `ConfigParser.h` - 添加 HeatmapController 支持
2. `ConfigParser.cpp` - 实现热力图配置功能
3. `rosMonitor.h` - 添加 getConfigManager() 方法

---

## 1️⃣ 修改 ConfigParser.h

### 位置：在文件开头的前向声明区域（第16-19行附近）

**添加前向声明：**

```cpp
class rosMonitor;
namespace config { 
    class configManager; 
}

// [新增] 添加 HeatmapController 前向声明
class HeatmapController;
```

### 位置：在 public 方法区域（第72行附近）

**在 `setConfigManager()` 之后添加：**

```cpp
    // [新增] 设置 configManager 指针
    void setConfigManager(config::configManager* pConfigMgr);
    
    // [新增] 设置 HeatmapController 指针
    void setHeatmapController(std::shared_ptr<HeatmapController> controller);
```

### 位置：在 private 方法区域（第104行附近）

**在 `handleStopMonitoring()` 之后添加：**

```cpp
    // [新增] 监控命令处理函数
    std::string handleStartMonitoring(const rapidjson::Value& params);
    std::string handleStopMonitoring(const rapidjson::Value& params);
    
    // [新增] 热力图配置命令处理函数
    std::string handleHeatmapConfig(const rapidjson::Value& params);
```

### 位置：在 private 成员变量区域（第115行附近）

**在 `m_config_manager` 之后添加：**

```cpp
    rosMonitor* m_ros_monitor;
    config::configManager* m_config_manager;  // configManager 指针
    
    // [新增] HeatmapController 指针
    std::shared_ptr<HeatmapController> m_heatmap_controller;
```

---

## 2️⃣ 修改 ConfigParser.cpp

### 位置：在文件开头 include 区域（第1-20行附近）

**添加头文件包含：**

```cpp
#include "ConfigParser.h"
#include "rosMonitor.h"
// [新增] 包含 HeatmapController 头文件
#include "HeatmapController.h"
```

### 位置：在构造函数初始化列表（第53-59行附近）

**添加成员初始化：**

```cpp
ConfigParser::ConfigParser(
    std::string const & recordName,
    epics::pvData::PVStructurePtr const & pvStructure,
    rosMonitor* p_ros_monitor,
    std::string const & pvConfigFilePath,
    std::string const & mappingFilePath)
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_ros_monitor(p_ros_monitor),
  m_config_manager(nullptr),
  m_heatmap_controller(nullptr),  // [新增] 初始化为 nullptr
  m_pv_config_file_path(pvConfigFilePath),
  m_mapping_file_path(mappingFilePath),
  m_monitoring_active(false),
  m_monitor_interval_sec(1.0)
{
    // ... 其余构造函数代码 ...
}
```

### 位置：在 setConfigManager() 方法之后（第99行附近）

**添加新方法实现：**

```cpp
// --- 设置 configManager 指针 ---
void ConfigParser::setConfigManager(config::configManager* pConfigMgr) {
    m_config_manager = pConfigMgr;
    std::cout << "[ConfigParser] configManager pointer set" << std::endl;
}

// [新增] 设置 HeatmapController 指针
void ConfigParser::setHeatmapController(std::shared_ptr<HeatmapController> controller) {
    m_heatmap_controller = controller;
    std::cout << "[ConfigParser] HeatmapController pointer set" << std::endl;
}
```

### 位置：在 process() 方法的命令分发区域（第570行附近）

**在现有命令处理后添加：**

```cpp
            // 检查是否为本类处理的"元命令"
            if (command == "write_pv") {
                response_str = handleWritePv(params);
                command_was_handled = true;
            } else if (command == "read_pv") {
                response_str = handleReadPv(params);
                command_was_handled = true;
            } else if (command == "start_monitoring") {
                response_str = handleStartMonitoring(params);
                command_was_handled = true;
            } else if (command == "stop_monitoring") {
                response_str = handleStopMonitoring(params);
                command_was_handled = true;
            } 
            // [新增] 热力图配置命令
            else if (command == "heatmap_config") {
                response_str = handleHeatmapConfig(params);
                command_was_handled = true;
            }
```

### 位置：在文件末尾，其他 handle 方法之后

**添加完整的 handleHeatmapConfig 实现：**

```cpp
// [新增] 热力图配置命令处理
std::string ConfigParser::handleHeatmapConfig(const rapidjson::Value& params)
{
    std::cout << "[ConfigParser] Processing heatmap configuration command" << std::endl;
    
    // 检查 HeatmapController 是否已设置
    if (!m_heatmap_controller) {
        std::cerr << "[ConfigParser] ERROR: HeatmapController not initialized" << std::endl;
        return "{\"status\":\"error\", \"message\":\"HeatmapController not initialized\"}";
    }
    
    if (!params.IsObject()) {
        return "{\"status\":\"error\", \"message\":\"Invalid params: must be an object\"}";
    }
    
    try {
        int changes_made = 0;
        
        // 1. 处理字段选择 (field)
        if (params.HasMember("field") && params["field"].IsString()) {
            std::string field = params["field"].GetString();
            std::cout << "[ConfigParser] Setting heatmap field: " << field << std::endl;
            m_heatmap_controller->setField(field);
            changes_made++;
        }
        
        // 2. 处理 binning
        if (params.HasMember("binning") && params["binning"].IsInt()) {
            int binning = params["binning"].GetInt();
            
            // 验证 binning 值
            if (binning < 1 || binning > 16) {
                return "{\"status\":\"error\", \"message\":\"Invalid binning value. Must be between 1 and 16\"}";
            }
            
            std::cout << "[ConfigParser] Setting heatmap binning: " << binning << std::endl;
            m_heatmap_controller->setBinning(binning);
            changes_made++;
        }
        
        // 3. 处理 colormap
        if (params.HasMember("colormap") && params["colormap"].IsString()) {
            std::string colormap = params["colormap"].GetString();
            std::cout << "[ConfigParser] Setting heatmap colormap: " << colormap << std::endl;
            m_heatmap_controller->setColormap(colormap);
            changes_made++;
        }
        
        // 4. 处理数值范围 (min/max)
        if (params.HasMember("min") && params.HasMember("max")) {
            if (params["min"].IsNumber() && params["max"].IsNumber()) {
                double min_val = params["min"].GetDouble();
                double max_val = params["max"].GetDouble();
                
                // 验证范围
                if (min_val >= max_val) {
                    return "{\"status\":\"error\", \"message\":\"Invalid range: min must be less than max\"}";
                }
                
                std::cout << "[ConfigParser] Setting heatmap range: [" 
                          << min_val << ", " << max_val << "]" << std::endl;
                m_heatmap_controller->setRange(min_val, max_val);
                changes_made++;
            }
        }
        
        // 5. 处理启用/禁用
        if (params.HasMember("enable") && params["enable"].IsBool()) {
            bool enable = params["enable"].GetBool();
            std::cout << "[ConfigParser] " << (enable ? "Enabling" : "Disabling") 
                      << " heatmap generation" << std::endl;
            
            if (enable) {
                m_heatmap_controller->start();
            } else {
                m_heatmap_controller->stop();
            }
            changes_made++;
        }
        
        // 6. 处理刷新率 (update_rate_hz)
        if (params.HasMember("update_rate_hz") && params["update_rate_hz"].IsNumber()) {
            double rate = params["update_rate_hz"].GetDouble();
            
            if (rate <= 0 || rate > 100) {
                return "{\"status\":\"error\", \"message\":\"Invalid update rate. Must be between 0 and 100 Hz\"}";
            }
            
            std::cout << "[ConfigParser] Setting heatmap update rate: " << rate << " Hz" << std::endl;
            m_heatmap_controller->setUpdateRate(rate);
            changes_made++;
        }
        
        if (changes_made == 0) {
            return "{\"status\":\"warning\", \"message\":\"No valid parameters provided\"}";
        }
        
        std::ostringstream response;
        response << "{\"status\":\"success\", "
                 << "\"message\":\"Heatmap configuration updated\", "
                 << "\"changes_made\":" << changes_made << "}";
        
        return response.str();
        
    } catch (const std::exception& e) {
        std::cerr << "[ConfigParser] Exception in handleHeatmapConfig: " << e.what() << std::endl;
        std::ostringstream error_response;
        error_response << "{\"status\":\"error\", \"message\":\"" << e.what() << "\"}";
        return error_response.str();
    }
}
```

---

## 3️⃣ 修改 rosMonitor.h

### 位置：在 public 方法区域（第27-34行附近）

**添加 getter 方法：**

```cpp
class rosMonitor : public rosDevice {
    public:
        rosMonitor(const std::string& cf="config.json", ...);
        virtual ~rosMonitor();
        
        // [新增] 供 ConfigParser 访问 configManager
        config::configManager* getConfigManager() { return pConfig; }
        
        std::string getStatusString() const;
        double getUptime() const;
        // ... 其他方法 ...
```

---

## 4️⃣ 验证修改

### 检查清单

- [ ] ConfigParser.h 添加了 `class HeatmapController;` 前向声明
- [ ] ConfigParser.h 添加了 `setHeatmapController()` 方法声明
- [ ] ConfigParser.h 添加了 `handleHeatmapConfig()` 方法声明
- [ ] ConfigParser.h 添加了 `m_heatmap_controller` 成员变量
- [ ] ConfigParser.cpp 包含了 `HeatmapController.h` 头文件
- [ ] ConfigParser.cpp 构造函数初始化了 `m_heatmap_controller(nullptr)`
- [ ] ConfigParser.cpp 实现了 `setHeatmapController()` 方法
- [ ] ConfigParser.cpp 实现了 `handleHeatmapConfig()` 方法
- [ ] ConfigParser.cpp process() 方法添加了 "heatmap_config" 命令处理
- [ ] rosMonitor.h 添加了 `getConfigManager()` 方法

---

## 5️⃣ 编译

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean
make
```

### 可能的编译错误和解决方案

#### 错误 1: HeatmapController 方法不存在

```
error: 'class HeatmapController' has no member named 'setField'
```

**解决**：检查 HeatmapController.h，确保有以下方法：
```cpp
void setField(const std::string& field_name);
void setBinning(int binning);
void setColormap(const std::string& colormap_name);
void setRange(double min_val, double max_val);
void setUpdateRate(double rate_hz);
void start();
void stop();
```

如果没有，需要在 HeatmapController 中添加这些方法。

#### 错误 2: pConfig 是 protected

```
error: 'config::configManager* rosDevice::pConfig' is protected
```

**解决**：在 rosMonitor.h 中添加 `getConfigManager()` public 方法。

---

## 6️⃣ 测试

### 启动 IOC

```bash
cd iocBoot/iocmonitorDAQ
../../bin/linux-aarch64/monitorROS st.cmd
```

### 测试命令

```bash
# 1. 验证 PV 存在
pvlist | grep TPX4:Control
pvinfo TPX4:Control

# 2. 测试热力图配置 - 设置字段
pvput TPX4:Control.Request '{
  "command": "heatmap_config",
  "params": {
    "field": "pixelTOA"
  }
}'

# 3. 查看响应
pvget TPX4:Control.Response
# 期望输出：{"status":"success", "message":"Heatmap configuration updated", "changes_made":1}

# 4. 测试完整配置
pvput TPX4:Control.Request '{
  "command": "heatmap_config",
  "params": {
    "field": "pixelTOT",
    "binning": 4,
    "colormap": "viridis",
    "min": 0,
    "max": 1000,
    "enable": true
  }
}'

# 5. 查看响应
pvget TPX4:Control.Response
# 期望输出：{"status":"success", "message":"Heatmap configuration updated", "changes_made":6}
```

---

## 7️⃣ 故障排查

### 问题：收到 "HeatmapController not initialized" 错误

**原因**：ioc_registrar.cpp 中没有调用 `setHeatmapController()`

**解决**：确认 ioc_registrar_new.cpp 中有：
```cpp
g_pConfigParser->setHeatmapController(g_pHeatmapController);
```

### 问题：命令没有被识别

**原因**：JSON 格式不正确或命令名称错误

**解决**：
- 确保使用 `"command": "heatmap_config"`（不是 "cmd"）
- 参数放在 `"params"` 对象中
- 使用单引号包裹整个 JSON，内部使用双引号

### 问题：编译时找不到 HeatmapController 定义

**原因**：头文件包含顺序问题

**解决**：在 ConfigParser.cpp 中确保包含：
```cpp
#include "ConfigParser.h"
#include "HeatmapController.h"  // 必须在使用前包含
```

---

## 📊 命令格式参考

### 基本格式

```json
{
  "command": "heatmap_config",
  "params": {
    "参数名": "参数值"
  }
}
```

### 支持的参数

| 参数 | 类型 | 说明 | 示例 |
|------|------|------|------|
| field | string | 数据字段名 | "pixelTOA", "pixelTOT" |
| binning | int | 像素合并因子 (1-16) | 1, 2, 4, 8 |
| colormap | string | 色彩映射 | "viridis", "jet", "hot" |
| min | number | 范围最小值 | 0, 100.5 |
| max | number | 范围最大值 | 1000, 5000.0 |
| enable | boolean | 启用/禁用 | true, false |
| update_rate_hz | number | 更新频率 (Hz) | 1.0, 10.0 |

---

## ✅ 完成标志

修改完成后，您应该能够：

1. ✅ 编译成功无错误
2. ✅ IOC 启动成功
3. ✅ pvlist 能看到 TPX4:Control
4. ✅ 发送热力图配置命令成功
5. ✅ 收到正确的 JSON 响应
6. ✅ 热力图实际效果符合配置

