# TPX4 DAQ GUI

基于PyDM的TPX4数据获取系统图形用户界面

## 功能特性

### 主要功能
- **多模式操作界面**
  - 专家模式：完整的系统控制和调试功能
  - 设备模式：设备级别的配置和监控
  - 用户模式：简化的操作界面，适合日常实验使用

- **通道管理**
  - 支持16个通道的选择和配置
  - 通道参数设置（阈值、增益、掩码等）
  - 通道状态实时监控

- **数据可视化**
  - 1D/2D直方图显示
  - 实时数据绘图
  - 多种绘图类型支持（散点图、线图、图像）
  - 可配置的绘图参数（Bin数、范围、对数刻度等）

- **配置管理**
  - JSON格式配置文件
  - 树状配置结构支持
  - 配置模板和预设
  - 配置的导入导出

- **系统监控**
  - 实时状态显示
  - 告警系统
  - 性能监控
  - 错误日志

### 技术特性

- **基于PyDM框架**：专为EPICS控制系统设计的GUI工具包
- **pvAccess支持**：与EPICS4 pvAccess服务器通信
- **NDArray兼容**：支持AreaDetector的NDArray数据结构
- **模块化设计**：易于扩展和维护
- **异步通信**：非阻塞的GUI响应

## 系统架构

### 模块结构

```
tpx4_gui_main.py          # 主界面
config_manager.py         # 配置管理
pvaccess_client.py        # pvAccess通信
plot_widget.py           # 绘图模块
status_monitor.py        # 状态监控
control_communicator.py  # 控制通信
```

### 数据流

1. **GUI配置生成**
   - 用户通过界面设置参数
   - 生成树状配置结构
   - 转换为JSON格式

2. **配置下发**
   - 通过pvAccess发送到DAQ系统
   - 支持动态配置更新

3. **数据获取**
   - 从环形缓冲区获取数据
   - 支持多种数据类型

4. **数据可视化**
   - 实时绘图更新
   - 多种显示模式

## 安装

### 系统要求

- Python 3.7+
- PyQt5
- matplotlib
- numpy
- pvAccess (可选，用于实际DAQ系统连接)

### 安装步骤

1. **克隆或下载代码**
   ```bash
   git clone <repository>
   cd tpx4-daq-gui
   ```

2. **安装依赖**
   ```bash
   pip install -r requirements.txt
   ```

3. **配置环境**
   ```bash
   # 如果使用pvAccess
   export PVAS_ROOT=<pvaccess安装路径>
   ```

## 使用说明

### 启动GUI

```bash
# 基本启动
python run_gui.py

# 指定配置文件
python run_gui.py -c my_config.json

# 指定DAQ服务器
python run_gui.py -H daq-server -p 8080

# 模拟模式（无pvAccess）
python run_gui.py --no-pva

# 调试模式
python run_gui.py --debug
```

### 界面操作

#### 专家模式
1. **通道选择**：在左侧选择要配置的通道
2. **参数设置**：在中间区域设置ADC、阈值、增益等参数
3. **图床创建**：点击"创建图床"按钮创建新的绘图窗口
4. **配置下发**：点击"下发配置"将设置发送到DAQ系统

#### 设备模式
1. **设备选择**：选择要操作的设备
2. **功能选择**：选择要配置的功能模块（DCS、ADC、TDC、DAQ）
3. **参数表格**：在表格中直接编辑参数值
4. **控制操作**：使用初始化、配置、启动、停止按钮控制设备

#### 用户模式
1. **实验信息**：填写实验基本信息
2. **快速控制**：使用快速开始/停止按钮
3. **数据监测**：查看实时数据和统计信息
4. **数据保存**：保存采集的数据

### 配置文件

配置文件采用JSON格式，支持以下主要部分：

- **channels**：通道配置和映射
- **devices**：设备信息和参数
- **functions**：功能模块定义
- **histogram**：直方图设置
- **network**：网络连接配置
- **alarms**：告警阈值设置

### 数据格式

GUI支持从环形缓冲区获取不同类型的数据：

- **Raw Data**：原始脉冲数据
- **Cluster Data**：聚类处理后的数据
- **Event Data**：事件构建后的数据
- **Histogram Data**：直方图数据

## 开发指南

### 添加新功能

1. **界面扩展**：在相应的模式类中添加新控件
2. **配置支持**：在ConfigManager中添加新配置项
3. **通信协议**：在ControlCommunicator中添加新命令
4. **数据类型**：在pvAccessClient中添加新数据格式支持

### 自定义绘图

1. **PlotWidget继承**：创建新的绘图部件类
2. **绘图类型**：在PlotType枚举中添加新类型
3. **更新逻辑**：实现相应的绘图更新方法

### 状态监控扩展

1. **新状态类型**：在StatusMonitor中添加新的状态类
2. **监控逻辑**：实现状态检查和告警逻辑
3. **显示更新**：在StatusDisplayWidget中添加显示组件

## 故障排除

### 常见问题

1. **pvAccess连接失败**
   - 检查网络连接
   - 确认DAQ服务器运行状态
   - 验证pvAccess配置

2. **GUI无响应**
   - 检查是否有阻塞操作
   - 查看错误日志
   - 尝试重启应用

3. **数据显示异常**
   - 检查数据源配置
   - 验证数据格式
   - 查看绘图参数设置

### 调试信息

启用调试模式获取详细信息：
```bash
python run_gui.py --debug
```

日志文件位于：
- Windows: `%APPDATA%\tpx4-daq-gui\logs\`
- Linux/Mac: `~/.tpx4-daq-gui/logs/`

## 许可证

本项目采用MIT许可证 - 查看 [LICENSE](LICENSE) 文件了解详情。

## 贡献

欢迎提交Issue和Pull Request来改进项目。

## 联系

如有问题或建议，请通过以下方式联系：
- Email: your.email@example.com
- GitHub Issues: https://github.com/yourusername/tpx4-daq-gui/issues