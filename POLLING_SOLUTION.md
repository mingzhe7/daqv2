# 轮询线程解决方案

**日期**: 2025-11-06  
**问题**: pvput 不会自动触发 process() 方法  
**解决方案**: 创建后台轮询线程，每 100ms 检查 Request 字段变化

---

## 🔧 实现原理

### 问题
在 pvAccess 中，简单的 `pvput` 命令不会触发 PVRecord 的 `process()` 方法。

### 解决方案
启动一个后台线程，持续轮询 `TPX4:Control.Request` 字段：

```cpp
pollingThread = std::thread([controlRecord]() {
    while (true) {
        // 1. 读取 Request 字段
        std::string request = pvRequest->get();
        
        // 2. 检测到新请求
        if (!request.empty() && request != lastRequest) {
            // 3. 调用 ConfigParser 处理
            g_pConfigParser->process();
            
            // 4. 清空 Request（标记已处理）
            pvRequest->put("");
            
            lastRequest = request;
        }
        
        // 5. 等待 100ms
        std::this_thread::sleep_for(100ms);
    }
});
```

---

## 🧪 测试步骤

### 1. 重启 IOC

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

**期望看到**：
```
[PVRecordWithCallback] Successfully created: TPX4:Control
→ Polling thread started (checking every 100ms)
[Polling Thread] Started
```

### 2. 发送测试命令

```bash
pvput TPX4:Control.Request '{"command":"test"}'
```

**期望 IOC 输出**：
```
[Polling Thread] New request detected: {"command":"test"}
[ConfigParser] TEST command received!
[ConfigParser] TEST response: {"status":"success",...}
```

### 3. 读取响应

```bash
pvget TPX4:Control.Response
```

**期望结果**：
```json
{"status":"success","message":"ConfigParser is working!","timestamp":1699234567}
```

### 4. 检查 Request 已清空

```bash
pvget TPX4:Control.Request
```

**期望结果**：
```
TPX4:Control.Request  (空字符串或已清空)
```

---

## ⚙️ 工作流程

```
1. 用户执行: pvput TPX4:Control.Request '{"command":"test"}'
   ↓
2. pvput 将值写入 Request 字段
   ↓
3. 轮询线程（每 100ms 检查一次）
   ↓
4. 检测到 Request 字段有新值
   ↓
5. 调用 g_pConfigParser->process()
   ↓
6. ConfigParser 读取 pvRequest 字段（这里可能有问题！）
   ↓
7. 处理命令，写入 pvResponse
   ↓
8. 清空 Request 字段
   ↓
9. 用户执行: pvget TPX4:Control.Response
```

---

## ⚠️ 潜在问题

### 问题 1: ConfigParser 的字段指向错误

**症状**: ConfigParser::process() 被调用，但读取的 Request 为空

**原因**: 
- `g_pConfigParser` 的 `pvRequest` 指向它自己创建时的 PVStructure
- 而不是 `controlRecord` 的 PVStructure

**解决方案 A**: 让 ConfigParser 的字段指向 controlRecord 的字段
```cpp
// 在创建 ConfigParser 后
g_pConfigParser->pvRequest = controlRecord->getField<PVString>("Request");
g_pConfigParser->pvResponse = controlRecord->getField<PVString>("Response");
```

**解决方案 B**: 轮询线程直接处理，不调用 ConfigParser
```cpp
// 读取请求
std::string request = controlRecord->getField<PVString>("Request")->get();

// 自己处理 JSON
if (request contains "test") {
    std::string response = "{\"status\":\"success\"}";
    controlRecord->getField<PVString>("Response")->put(response);
}
```

---

## 🔍 调试信息

### 检查轮询线程是否运行

IOC 启动时应该看到：
```
[Polling Thread] Started
```

### 检查是否检测到新请求

发送 pvput 后应该看到：
```
[Polling Thread] New request detected: ...
```

### 检查 ConfigParser 是否被调用

应该看到：
```
[ConfigParser] TEST command received!
```

### 如果没有任何输出

可能是：
1. 轮询线程崩溃了
2. controlRecord 无法读取字段
3. 锁机制有问题

---

## 📊 性能考虑

- **轮询间隔**: 100ms（可调整）
- **CPU 占用**: 很低（大部分时间在 sleep）
- **响应延迟**: 最多 100ms

如果需要更快响应，可以缩短轮询间隔：
```cpp
std::this_thread::sleep_for(std::chrono::milliseconds(50));  // 50ms
```

---

## 🎯 下一步

如果测试失败，需要：
1. 确认轮询线程已启动
2. 检查字段读取是否正常
3. 可能需要修改为让轮询线程直接处理 JSON

---

**请测试并报告结果！**


