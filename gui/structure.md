# TPX4 DAQ GUI 项目结构

```
/mnt/okcomputer/output/
├── tpx4_gui_main.py              # 主GUI应用程序
├── config_manager.py             # 配置管理模块
├── pvaccess_client.py           # pvAccess通信客户端
├── plot_widget.py               # 绘图部件模块
├── status_monitor.py            # 状态监控模块
├── control_communicator.py      # 控制通信模块
├── tpx4gui.json                 # 主配置文件
├── run_gui.py                   # GUI启动脚本
├── test_gui.py                  # 测试脚本
├── setup.py                     # 安装设置脚本
├── requirements.txt             # 依赖包列表
├── README.md                    # 项目说明文档
└── structure.md                 # 本文件
```

## 模块说明

### 核心模块

#### `tpx4_gui_main.py`
- **功能**: 主GUI应用程序入口
- **主要类**: 
  - `TPX4MainWindow`: 主窗口类
  - `ExpertModeWidget`: 专家模式界面
  - `DeviceModeWidget`: 设备模式界面
  - `UserModeWidget`: 用户模式界面
- **职责**: 界面布局、事件处理、模块协调

#### `config_manager.py`
- **功能**: 配置文件管理
- **主要类**: `ConfigManager`
- **职责**: 
  - JSON配置文件读写
  - 配置验证
  - 树状配置生成
  - 配置模板管理

#### `pvaccess_client.py`
- **功能**: pvAccess通信客户端
- **主要类**: `PvAccessClient`
- **职责**:
  - 与EPICS4 pvAccess服务器通信
  - 数据获取和发送
  - 连接管理
  - 异步数据接收

#### `plot_widget.py`
- **功能**: 数据可视化和绘图
- **主要类**:
  - `HistPlotWidget`: 直方图绘图部件
  - `PlotManager`: 绘图管理器
- **职责**:
  - 多种绘图类型支持
  - 实时数据更新
  - 绘图配置管理
  - 数据导出

#### `status_monitor.py`
- **功能**: 系统状态监控
- **主要类**:
  - `StatusMonitor`: 状态监控器
  - `StatusDisplayWidget`: 状态显示部件
- **职责**:
  - 系统状态跟踪
  - 告警系统
  - 状态历史记录
  - 实时状态显示

#### `control_communicator.py`
- **功能**: 控制命令通信
- **主要类**: `ControlCommunicator`
- **职责**:
  - 命令队列管理
  - 配置下发
  - 设备控制
  - 命令执行监控

### 配置文件

#### `tpx4gui.json`
- **类型**: 主配置文件
- **内容**:
  - GUI设置
  - 通道映射
  - 设备配置
  - 功能定义
  - 网络设置
  - 告警阈值
  - 绘图参数

### 脚本文件

#### `run_gui.py`
- **功能**: GUI启动入口
- **参数**:
  - `--config, -c`: 配置文件路径
  - `--host, -H`: DAQ服务器主机
  - `--port, -p`: DAQ服务器端口
  - `--no-pva`: 禁用pvAccess
  - `--debug`: 启用调试模式

#### `test_gui.py`
- **功能**: 自动化测试脚本
- **测试内容**:
  - 各模块功能测试
  - 集成测试
  - 异常处理测试

#### `setup.py`
- **功能**: 环境设置和安装
- **功能**:
  - 依赖包安装
  - 目录结构创建
  - 权限设置
  - 配置模板生成
  - 启动脚本创建

### 文档文件

#### `requirements.txt`
- **内容**: Python依赖包列表
- **分类**:
  - 基础依赖
  - 可选依赖
  - 开发工具

#### `README.md`
- **内容**: 项目完整说明文档
- **章节**:
  - 功能特性
  - 系统架构
  - 安装说明
  - 使用指南
  - 开发指南
  - 故障排除

#### `structure.md`
- **内容**: 本文件，项目结构说明

## 数据流

```
GUI界面
    ↓ (用户操作)
配置管理器 (ConfigManager)
    ↓ (生成树状配置)
控制通讯器 (ControlCommunicator)
    ↓ (通过pvAccess下发)
pvAccess客户端 (PvAccessClient)
    ↓ (网络通信)
DAQ系统
    ↓ (数据返回)
pvAccess客户端 (PvAccessClient)
    ↓ (数据处理)
绘图管理器 (PlotManager)
    ↓ (可视化)
GUI界面
```

## 状态流

```
DAQ系统
    ↓ (状态信息)
pvAccess客户端 (PvAccessClient)
    ↓ (状态解析)
状态监控器 (StatusMonitor)
    ↓ (状态更新)
状态显示部件 (StatusDisplayWidget)
    ↓ (界面显示)
GUI界面
```

## 设计原则

1. **模块化设计**: 每个模块职责单一，易于维护和扩展
2. **异步通信**: 使用信号和槽机制，避免界面阻塞
3. **配置驱动**: 通过JSON配置文件控制行为
4. **错误处理**: 完善的异常处理和错误报告
5. **可扩展性**: 支持新功能模块的添加
6. **兼容性**: 支持模拟模式和实际DAQ系统

## 扩展指南

### 添加新功能模块

1. **创建新模块文件**
2. **定义主要类和接口**
3. **在主GUI中集成**
4. **更新配置文件结构**
5. **添加测试用例**

### 修改现有功能

1. **定位相关模块**
2. **理解数据流**
3. **进行修改**
4. **更新测试**
5. **文档更新"

### 调试和测试

1. **使用测试脚本**: `python test_gui.py`
2. **启用调试模式**: `python run_gui.py --debug`
3. **查看日志文件**: `logs/` 目录
4. **检查配置文件**: 验证JSON格式和参数