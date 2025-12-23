# 通过 TPX4:Control PV 控制模拟数据生成速度

## 概述

系统已经支持通过 `TPX4:Control` PV 控制 DMAClient 模拟数据生成速度，无需创建新的 PV。

## 命令路径

```
TPX4:Control (ConfigParser)
  → ConfigParser::process()
    → rosMonitor::deviceCtrl(request)
      → switch(CommandKey::SIM_CTRL)
        → pDma->setSimulationPacketIntervalUs(intervalUs)
```

## 可用命令

### 1. 启用模拟模式

```bash
pvput TPX4:Control.Request "simctrl=enable"
```

**响应**：
```json
{
  "status": "success",
  "message": "Simulation mode enabled.",
  "simEnabled": true
}
```

### 2. 禁用模拟模式

```bash
pvput TPX4:Control.Request "simctrl=disable"
```

**响应**：
```json
{
  "status": "success",
  "message": "Simulation mode disabled.",
  "simEnabled": false
}
```

### 3. 查询模拟模式状态

```bash
pvput TPX4:Control.Request "simctrl=status"
```

**响应**：
```json
{
  "status": "success",
  "message": "Simulation status queried.",
  "simEnabled": true
}
```

### 4. 设置模拟数据包生成间隔（关键）

```bash
pvput TPX4:Control.Request "simctrl=interval <微秒值>"
```

**示例**：

```bash
# 设置间隔为 10 微秒（约 17 MB/s）
pvput TPX4:Control.Request "simctrl=interval 10"

# 设置间隔为 100 微秒（约 1.7 MB/s）
pvput TPX4:Control.Request "simctrl=interval 100"

# 设置间隔为 1000 微秒（约 0.17 MB/s，默认值）
pvput TPX4:Control.Request "simctrl=interval 1000"
```

**响应**：
```json
{
  "status": "success",
  "message": "Simulation interval set to 10 us.",
  "intervalUs": 10
}
```

## 速度计算

每个 TPX4 数据包大小约为 **1.7 KB**。

| 间隔（微秒） | 包/秒 | 近似写入速度 |
|------------|------|------------|
| 10         | 100,000 | 17 MB/s |
| 50         | 20,000  | 3.4 MB/s |
| 100        | 10,000  | 1.7 MB/s |
| 500        | 2,000   | 340 KB/s |
| 1000       | 1,000   | 170 KB/s |
| 5000       | 200     | 34 KB/s |

## 实现位置

**rosMonitor.cpp:523-563**
```cpp
case CommandKey::SIM_CTRL: {
    std::cout << "[rosMonitor] Simulation control: " << value << std::endl;

    // 解析命令: enable, disable, status, interval <value>
    std::istringstream iss(value);
    std::string subcmd;
    iss >> subcmd;

    if (subcmd == "enable") {
        pDma->setSimulationEnabled(true);
        if (pRawProducer) {
            pRawProducer->setKafkaEnabled(false);
        }
        return "{\"status\":\"success\", \"message\":\"Simulation mode enabled.\", \"simEnabled\":true}";

    } else if (subcmd == "disable") {
        pDma->setSimulationEnabled(false);
        if (pRawProducer) {
            pRawProducer->setKafkaEnabled(true);
        }
        return "{\"status\":\"success\", \"message\":\"Simulation mode disabled.\", \"simEnabled\":false}";

    } else if (subcmd == "status") {
        bool isEnabled = pDma->isSimulationEnabled();
        return "{\"status\":\"success\", \"message\":\"Simulation status queried.\", \"simEnabled\":"
               + std::string(isEnabled ? "true" : "false") + "}";

    } else if (subcmd == "interval") {
        uint64_t intervalUs;
        if (!(iss >> intervalUs)) {
            return "{\"status\":\"error\", \"message\":\"Invalid interval format. Expected: simctrl=interval <value_us>\"}";
        }
        pDma->setSimulationPacketIntervalUs(intervalUs);
        return "{\"status\":\"success\", \"message\":\"Simulation interval set to " + std::to_string(intervalUs) + " us.\", \"intervalUs\":"
               + std::to_string(intervalUs) + "}";

    } else {
        return "{\"status\":\"error\", \"message\":\"Unknown simulation command. Use: enable/disable/status/interval <value>\"}";
    }
}
```

## 查看响应

所有命令的响应都会写入 `TPX4:Control.Response` 字段。

**查看响应**：
```bash
pvget TPX4:Control.Response
```

**或者使用 pvmonitor 实时监控**：
```bash
pvmonitor TPX4:Control.Response
```

## 使用场景

1. **开发测试**：设置较低间隔（10-100us）以快速测试数据流
2. **性能测试**：逐步降低间隔，找到系统最大吞吐量
3. **长期运行**：设置较大间隔（1000us+）以减少资源消耗
4. **网络传输测试**：调整速度以匹配网络带宽

## 注意事项

1. **最小间隔限制**：建议不要低于 10us，否则可能导致系统过载
2. **实时调整**：可以在系统运行时动态调整间隔，无需重启 IOC
3. **模拟模式状态**：确保模拟模式已启用（`simctrl=enable`）
4. **验证设置**：使用 `simctrl=status` 确认当前状态

## 故障排查

### 命令无响应

检查 TPX4:Control PV 是否可访问：
```bash
pvget TPX4:Control
```

### 间隔未生效

确认模拟模式已启用：
```bash
pvput TPX4:Control.Request "simctrl=status"
pvget TPX4:Control.Response
```

### 写入速度未变化

检查 DMAClient 日志输出：
```bash
# IOC 终端会显示类似信息
[rosMonitor] Simulation interval set to 10 us.
Ring[0] 写入速度: 17.00 MB/s (SIM)
```

## 总结

- ✅ 功能已完全实现，无需修改代码
- ✅ 使用现有 TPX4:Control PV，不新增 PV
- ✅ 支持实时动态调整，无需重启
- ✅ 命令格式简洁明了：`simctrl=interval <value_us>`
- ✅ 响应包含完整信息，便于验证
