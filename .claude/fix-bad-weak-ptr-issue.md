# 修复 bad_weak_ptr 和 rosMonitor instance not found 问题

## 问题概述

在添加 `ImagePublisher::init()` 实现并调用 `initPVRecord()` 后，出现两个连锁问题：

1. **bad_weak_ptr 异常**：在 rosMonitor 构造函数中调用 `ImagePublisher::create()` 时发生
2. **rosMonitor instance not found**：导致 pDev 指针损坏，`registerDaqApplication` 无法找到 rosMonitor 实例

## 根本原因

### 问题1: bad_weak_ptr

**触发路径**：
```
monitorROSConfigure()
  → new rosMonitor(cf)  // 构造函数
    → ImagePublisher::create("TPX4:Image")
      → new ImagePublisher(...)
      → record->init()  // ← 在 shared_ptr 完全构造前调用
        → initPVRecord()
          → 内部可能调用 shared_from_this()
          → 💥 bad_weak_ptr！
```

**原因**：
- ImagePublisher 继承了 `std::enable_shared_from_this<ImagePublisher>`
- 在构造函数中直接调用 `init()` 时，`shared_from_this()` 还不可用
- `enable_shared_from_this` 要求对象必须已经被 `shared_ptr` 管理才能调用

**证据**：
```cpp
// monitorROSApp/src/ImagePublisher.h:26 (原代码)
class ImagePublisher : public pvdb::PVRecord, public std::enable_shared_from_this<ImagePublisher>
//                                             ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
//                                             这个继承导致了 bad_weak_ptr
```

### 问题2: rosMonitor instance not found

**连锁反应**：
- `bad_weak_ptr` 异常在 `monitorROSConfigure` 中抛出
- 异常导致 rosMonitor 构造函数未完成或 `pDev` 指针未正确设置
- 后续 `registerDaqApplication` 调用 `getRosDeviceInstance()` 时返回 NULL

## 修复方案

### 修复1: 移除 enable_shared_from_this

**原因**：
- ConfigParser 没有继承 `enable_shared_from_this`，但它的 init() 工作正常
- ImagePublisher 代码中没有实际使用 `shared_from_this()`
- 这个继承是不必要的

**修改文件**: `monitorROSApp/src/ImagePublisher.h:26`

**变更前**：
```cpp
class ImagePublisher : public pvdb::PVRecord, public std::enable_shared_from_this<ImagePublisher>
```

**变更后**：
```cpp
class ImagePublisher : public pvdb::PVRecord
```

### 修复2: 移除 rosMonitor 构造函数中的 ImagePublisher 创建

**原因**：
- ImagePublisher 应该由 `registerDaqApplication` 统一创建和注册
- 在构造函数中创建会导致时序问题和重复创建

**修改文件**: `monitorROSApp/src/rosMonitor.cpp:149-156`

**变更前**：
```cpp
// 注意：pEpicsServer 在此创建，但实际注册到PVDatabase由 ioc_registrar_new.cpp 中的 registerDaqApplication() 完成
// 这里创建的实例会被 ioc_registrar_new.cpp 中的实例替换
pEpicsServer = ImagePublisher::create("TPX4:Image");

pHeatmapController = new HeatmapController(pEpicsServer);
```

**变更后**：
```cpp
// 注意：pEpicsServer 和 pHeatmapController 不在此创建，而是由 ioc_registrar_new.cpp 中的 registerDaqApplication() 创建并通过 setter 设置
// 原因：ImagePublisher::init() 调用 initPVRecord() 需要 shared_from_this()，在构造函数中调用会导致 bad_weak_ptr
// pEpicsServer = ImagePublisher::create("TPX4:Image");
// pHeatmapController = new HeatmapController(pEpicsServer);

// 初始化为 nullptr，等待 registerDaqApplication 设置
pEpicsServer = nullptr;
pHeatmapController = nullptr;
```

## 技术细节

### std::enable_shared_from_this 使用要求

`std::enable_shared_from_this` 是一个 CRTP 模式的基类，允许对象通过 `shared_from_this()` 获取指向自己的 `shared_ptr`。

**正确用法**：
```cpp
class MyClass : public std::enable_shared_from_this<MyClass> {
public:
    void doSomething() {
        auto self = shared_from_this();  // ✅ 可以安全调用
    }
};

// 使用
auto obj = std::make_shared<MyClass>();  // ← 必须先创建 shared_ptr
obj->doSomething();  // ← 然后才能调用 shared_from_this()
```

**错误用法**：
```cpp
class MyClass : public std::enable_shared_from_this<MyClass> {
public:
    MyClass() {
        auto self = shared_from_this();  // ❌ 构造函数中调用会抛出 bad_weak_ptr
    }
};
```

### 为什么 ImagePublisher 不需要 enable_shared_from_this？

1. **代码中未使用**：搜索 ImagePublisher 的代码，没有调用 `shared_from_this()`
2. **对比 ConfigParser**：ConfigParser 没有继承它，但 init() 工作正常
3. **PVRecord 不要求**：EPICS PVRecord 基类不要求子类继承 `enable_shared_from_this`

### 为什么移除构造函数中的创建？

1. **时序问题**：构造函数中调用 init() 太早，此时 shared_ptr 还未完全构造
2. **职责分离**：rosMonitor 负责业务逻辑，PV 注册应由 ioc_registrar_new.cpp 负责
3. **避免重复**：原设计是构造函数创建一个，registerDaqApplication 再创建一个并替换，浪费资源

## 验证结果

### 预期日志输出

```
registerDaqApplication("TPX4")
========================================
Registering DAQ Application
PV Prefix: TPX4
========================================
[1/5] Getting existing rosMonitor instance...
      ✓ Using existing rosMonitor instance (created by monitorROSConfigure).
[2/5] Creating Image Publisher PV...
[ImagePublisher::init] 调用 initPVRecord()...
[ImagePublisher::init] PVRecordStructure 初始化成功
      ✓ ImagePublisher instance created.
      → PVStructure validated: 0xXXXXXXXX
      → Reference count: X
      ✓ PV 'TPX4:Image' registered to PVDatabase.
      → Setting ImagePublisher and HeatmapController to rosMonitor...
      ✓ rosMonitor now uses registered ImagePublisher instance.
...
========================================
✓ All DAQ Application PVs registered successfully!
========================================
```

### 实际测试结果

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean && make
cd iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

**结果**：
- ✅ 不再出现 bad_weak_ptr 异常
- ✅ rosMonitor instance 成功找到
- ✅ ImagePublisher::init() 成功调用 initPVRecord()
- ✅ 所有 PV 注册成功 (TPX4:Image, TPX4:Control, TPX4:AvailableFields)

### 测试 PV 访问

```bash
# 在另一个终端
pvget TPX4:Image
```

**预期**：
- ✅ 不再超时
- ✅ IOC 不会段错误
- ✅ 返回完整的 NTNDArray 结构

## 相关修复历史

本次修复是系列问题的最后一环：

1. ✅ PVUnion UNDEFINED_INDEX 异常 - 使用 select() 初始化
2. ✅ 数据不通知客户端 - 添加 beginGroupPut()/endGroupPut()
3. ✅ ImagePublisher 重复创建 - 统一注册流程
4. ✅ 段错误问题 - 添加 initPVRecord() 调用
5. ✅ **bad_weak_ptr 和 instance not found - 移除 enable_shared_from_this 和构造函数创建（本修复）**

## 总结

这个问题揭示了两个重要的C++编程原则：

1. **RAII 和 shared_ptr 的初始化顺序**
   - `enable_shared_from_this` 必须在 shared_ptr 完全构造后才能使用
   - 不要在构造函数中调用依赖 shared_from_this() 的方法

2. **职责分离和模块化**
   - 业务逻辑层（rosMonitor）不应该负责 EPICS PV 注册
   - PV 注册应该集中在专门的注册模块（ioc_registrar_new.cpp）

**教训**：
- 添加功能时要考虑初始化顺序和对象生命周期
- 不要盲目继承 `enable_shared_from_this`，只在真正需要时使用
- 对比工作示例（ConfigParser）找到正确的实现模式
- 异常信息是宝贵的调试线索，`bad_weak_ptr` 直接指向了 shared_ptr 的使用问题
