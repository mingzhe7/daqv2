# ConfigParser 修改补丁 - 可直接复制粘贴

## 📋 补丁 1: ConfigParser.h

### 在第 16-19 行附近添加（前向声明区域）

```cpp
class HeatmapController;  // 添加这一行
```

### 在第 72 行附近添加（public 方法区域，setConfigManager 之后）

```cpp
    // [新增] 设置 HeatmapController 指针
    void setHeatmapController(std::shared_ptr<HeatmapController> controller);
```

### 在第 104 行附近添加（private 方法区域，handleStopMonitoring 之后）

```cpp
    // [新增] 热力图配置命令处理函数
    std::string handleHeatmapConfig(const rapidjson::Value& params);
```

### 在第 115 行附近添加（private 成员变量区域，m_config_manager 之后）

```cpp
    // [新增] HeatmapController 指针
    std::shared_ptr<HeatmapController> m_heatmap_controller;
```

---

## 📋 补丁 2: ConfigParser.cpp

### 在文件开头 include 区域添加（第 2 行之后）

```cpp
#include "HeatmapController.h"  // 添加这一行
```

### 在构造函数初始化列表修改（第 53-59 行）

**原代码：**
```cpp
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_ros_monitor(p_ros_monitor),
  m_config_manager(nullptr),
  m_pv_config_file_path(pvConfigFilePath),
```

**修改为：**
```cpp
: epics::pvDatabase::PVRecord(recordName, pvStructure),
  m_ros_monitor(p_ros_monitor),
  m_config_manager(nullptr),
  m_heatmap_controller(nullptr),  // 添加这一行
  m_pv_config_file_path(pvConfigFilePath),
```

### 在第 99 行之后添加（setConfigManager 方法之后）

```cpp
// [新增] 设置 HeatmapController 指针
void ConfigParser::setHeatmapController(std::shared_ptr<HeatmapController> controller) {
    m_heatmap_controller = controller;
    std::cout << "[ConfigParser] HeatmapController pointer set" << std::endl;
}
```

### 在 process() 方法中添加命令处理（第 572 行之后）

**在这段代码：**
```cpp
            } else if (command == "stop_monitoring") {
                response_str = handleStopMonitoring(params);
                command_was_handled = true;
            }
```

**之后添加：**
```cpp
            } else if (command == "heatmap_config") {
                response_str = handleHeatmapConfig(params);
                command_was_handled = true;
            }
```

### 在文件末尾添加（完整的 handleHeatmapConfig 实现）

```cpp
// [新增] 热力图配置命令处理
std::string ConfigParser::handleHeatmapConfig(const rapidjson::Value& params)
{
    std::cout << "[ConfigParser] Processing heatmap configuration command" << std::endl;
    
    if (!m_heatmap_controller) {
        std::cerr << "[ConfigParser] ERROR: HeatmapController not initialized" << std::endl;
        return "{\"status\":\"error\", \"message\":\"HeatmapController not initialized\"}";
    }
    
    if (!params.IsObject()) {
        return "{\"status\":\"error\", \"message\":\"Invalid params: must be an object\"}";
    }
    
    try {
        int changes_made = 0;
        
        // 1. 处理字段选择
        if (params.HasMember("field") && params["field"].IsString()) {
            std::string field = params["field"].GetString();
            std::cout << "[ConfigParser] Setting heatmap field: " << field << std::endl;
            m_heatmap_controller->setField(field);
            changes_made++;
        }
        
        // 2. 处理 binning
        if (params.HasMember("binning") && params["binning"].IsInt()) {
            int binning = params["binning"].GetInt();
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
        
        // 4. 处理数值范围
        if (params.HasMember("min") && params.HasMember("max")) {
            if (params["min"].IsNumber() && params["max"].IsNumber()) {
                double min_val = params["min"].GetDouble();
                double max_val = params["max"].GetDouble();
                if (min_val >= max_val) {
                    return "{\"status\":\"error\", \"message\":\"Invalid range: min must be less than max\"}";
                }
                std::cout << "[ConfigParser] Setting heatmap range: [" << min_val << ", " << max_val << "]" << std::endl;
                m_heatmap_controller->setRange(min_val, max_val);
                changes_made++;
            }
        }
        
        // 5. 处理启用/禁用
        if (params.HasMember("enable") && params["enable"].IsBool()) {
            bool enable = params["enable"].GetBool();
            std::cout << "[ConfigParser] " << (enable ? "Enabling" : "Disabling") << " heatmap generation" << std::endl;
            if (enable) {
                m_heatmap_controller->start();
            } else {
                m_heatmap_controller->stop();
            }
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

## 📋 补丁 3: rosMonitor.h

### 在 public 方法区域添加（第 28-33 行附近）

**找到这段代码：**
```cpp
    public:
        rosMonitor(const std::string& cf="config.json", const std::string& n="rosMonitor", ...);
        virtual ~rosMonitor();
        std::string getStatusString() const;
```

**在 `virtual ~rosMonitor();` 之后添加：**
```cpp
        // [新增] 供 ConfigParser 访问 configManager
        config::configManager* getConfigManager() { return pConfig; }
```

**完整的 public 区域应该是：**
```cpp
    public:
        rosMonitor(const std::string& cf="config.json", const std::string& n="rosMonitor", const int* rs=NULL, const int* qs=NULL, const int& pl=0);
        virtual ~rosMonitor();
        
        // [新增] 供 ConfigParser 访问 configManager
        config::configManager* getConfigManager() { return pConfig; }
        
        std::string getStatusString() const;
        double getUptime() const;
        uint64_t getEventCount() const;
        double getDataRate() const;
        double getTemperature() const;
```

---

## 🔍 快速验证

### 检查 ConfigParser.h 是否修改正确

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src

# 检查是否添加了前向声明
grep "class HeatmapController" ConfigParser.h

# 检查是否添加了 setHeatmapController 方法
grep "setHeatmapController" ConfigParser.h

# 检查是否添加了 handleHeatmapConfig 方法
grep "handleHeatmapConfig" ConfigParser.h

# 检查是否添加了成员变量
grep "m_heatmap_controller" ConfigParser.h
```

### 检查 ConfigParser.cpp 是否修改正确

```bash
# 检查是否包含头文件
grep "#include \"HeatmapController.h\"" ConfigParser.cpp

# 检查是否添加了实现
grep "void ConfigParser::setHeatmapController" ConfigParser.cpp

# 检查是否添加了 handleHeatmapConfig 实现
grep "std::string ConfigParser::handleHeatmapConfig" ConfigParser.cpp

# 检查是否在 process() 中添加了命令处理
grep "heatmap_config" ConfigParser.cpp
```

### 检查 rosMonitor.h 是否修改正确

```bash
cd ../..
grep "getConfigManager" monitorROSApp/src/rosMonitor.h
```

---

## ⚡ 快速修改脚本（可选）

如果您想自动应用这些修改，可以使用以下脚本：

```bash
#!/bin/bash

cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src

# 备份原文件
cp ConfigParser.h ConfigParser.h.bak
cp ConfigParser.cpp ConfigParser.cpp.bak
cp rosMonitor.h rosMonitor.h.bak

echo "文件已备份"
echo "请手动编辑文件，参考 ConfigParser_PATCHES.md"
echo "或使用您喜欢的编辑器（vim/nano/vscode）进行修改"
```

---

## 📝 修改总结

### ConfigParser.h (4处修改)
1. ✅ 添加 `class HeatmapController;` 前向声明
2. ✅ 添加 `setHeatmapController()` 方法声明
3. ✅ 添加 `handleHeatmapConfig()` 方法声明
4. ✅ 添加 `m_heatmap_controller` 成员变量

### ConfigParser.cpp (4处修改)
1. ✅ 包含 `HeatmapController.h` 头文件
2. ✅ 构造函数初始化 `m_heatmap_controller(nullptr)`
3. ✅ 实现 `setHeatmapController()` 方法
4. ✅ 实现 `handleHeatmapConfig()` 方法
5. ✅ process() 方法添加 "heatmap_config" 命令处理

### rosMonitor.h (1处修改)
1. ✅ 添加 `getConfigManager()` 方法

---

## 🎯 下一步

完成修改后：
1. 运行 `make clean && make` 编译
2. 启动 IOC 测试
3. 使用 pvput 测试热力图配置命令
4. 验证功能是否正常工作

详细的测试步骤请参考 `ConfigParser_MODIFICATION_GUIDE.md` 第 6 节。

