# TPX4 DAQ GUI 部署指南

## 项目概述

本项目实现了一个基于PyDM的TPX4数据获取系统图形用户界面，支持专家模式、设备模式和用户模式三种操作界面，具备完整的配置管理、数据可视化和系统监控功能。

## 核心特性

### 🎯 主要功能
- **多模式操作界面**: 专家/设备/用户三种模式
- **通道管理**: 支持16个通道的选择和配置
- **数据可视化**: 1D/2D直方图、散点图、线图等多种绘图类型
- **配置管理**: JSON格式配置，支持树状配置结构
- **系统监控**: 实时状态显示和告警系统
- **pvAccess通信**: 与EPICS4 DAQ系统无缝集成

### 🔧 技术架构
- **GUI框架**: PyQt5 + PyDM
- **通信协议**: EPICS4 pvAccess
- **数据格式**: NDArray (AreaDetector兼容)
- **配置格式**: JSON
- **绘图引擎**: matplotlib

## 快速开始

### 1. 安装依赖

```bash
pip install -r requirements.txt
```

### 2. 运行GUI

```bash
python run_gui.py
```

### 3. 可选参数

```bash
# 指定配置文件
python run_gui.py -c my_config.json

# 指定DAQ服务器
python run_gui.py -H daq-server -p 8080

# 模拟模式（无pvAccess）
python run_gui.py --no-pva

# 调试模式
python run_gui.py --debug
```

## 文件结构

```
├── 核心模块
│   ├── tpx4_gui_main.py          # 主GUI应用程序
│   ├── config_manager.py         # 配置管理
│   ├── pvaccess_client.py        # pvAccess通信
│   ├── plot_widget.py           # 绘图模块
│   ├── status_monitor.py        # 状态监控
│   └── control_communicator.py  # 控制通信
├── 配置文件
│   ├── tpx4gui.json             # 主配置文件
│   └── requirements.txt         # 依赖包列表
├── 启动脚本
│   ├── run_gui.py               # GUI启动脚本
│   ├── test_gui.py              # 完整测试脚本
│   ├── simple_test.py           # 简化测试脚本
│   └── setup.py                 # 环境设置脚本
└── 文档
    ├── README.md                # 项目说明
    ├── structure.md             # 架构说明
    └── DEPLOYMENT_GUIDE.md      # 本文件
```

## 配置说明

### 主配置文件 (tpx4gui.json)

```json
{
  "version": "1.0",
  "mode": "expert",
  "channels": {
    "mapping": {
      "ch0": "device0.fpga0.adc0",
      "ch1": "device0.fpga0.adc1"
      // ... 更多通道映射
    }
  },
  "devices": {
    "device0": {
      "name": "TPX4 Detector 0",
      "fpgas": ["fpga0", "fpga1"]
    }
  },
  "functions": {
    "DCS": {
      "parameters": {
        "init1": {
          "param1": {"default": 0, "type": "int"}
        }
      }
    }
  }
}
```

### 树状配置结构

GUI根据用户选择生成树状配置变量，格式为：
```
device0.fpga1.DCS.init1=[param1=xxx,param2=xxx]
```

## 使用指南

### 专家模式
1. **通道选择**: 在左侧面板选择需要配置的通道
2. **参数设置**: 在中间面板设置ADC范围、采样率、阈值等参数
3. **图床创建**: 点击"创建图床"按钮创建新的绘图窗口
4. **配置下发**: 点击"下发配置"将设置发送到DAQ系统

### 设备模式
1. **设备选择**: 选择要操作的设备（Device0, Device1）
2. **功能选择**: 选择功能模块（DCS, ADC, TDC, DAQ）
3. **参数配置**: 在参数表格中直接编辑参数值
4. **设备控制**: 使用初始化、配置、启动、停止按钮控制设备

### 用户模式
1. **实验信息**: 填写实验名称、运行编号、操作员等信息
2. **快速控制**: 使用快速开始/停止按钮控制采集
3. **数据监测**: 查看实时事件计数、数据速率等统计信息
4. **数据保存**: 保存采集的数据到文件

## 数据接口

### 环形缓冲区
- **Ring 0**: Raw Data - 原始脉冲数据
- **Ring 1**: Cluster Data - 聚类处理后的数据  
- **Ring 2**: Event Data - 事件构建后的数据
- **Ring 3**: Histogram Data - 直方图数据

### pvAccess通道
- **配置通道**: TPX4:CONFIG
- **状态通道**: TPX4:STATUS
- **数据通道**: TPX4:DATA
- **控制通道**: TPX4:CONTROL

## 开发扩展

### 添加新功能
1. **界面扩展**: 在相应的模式类中添加新控件
2. **配置支持**: 在ConfigManager中添加新配置项
3. **通信协议**: 在ControlCommunicator中添加新命令
4. **数据类型**: 在pvAccessClient中添加新数据格式支持

### 自定义绘图
1. 继承PlotWidget类创建新的绘图部件
2. 在PlotType枚举中添加新绘图类型
3. 实现相应的绘图更新方法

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

## 测试验证

### 运行测试
```bash
# 完整测试
python test_gui.py

# 简化测试
python simple_test.py
```

### 验证内容
- ✅ 文件结构完整性
- ✅ JSON配置格式
- ✅ 核心模块功能
- ✅ 数据结构正确性
- ✅ 管理器类初始化

## 性能优化

### 内存使用
- 数据历史记录限制（默认100个）
- 自动清理过期数据
- 配置缓存机制

### 响应速度
- 异步数据更新
- 可配置的更新频率
- 智能重绘机制

## 安全考虑

### 配置安全
- 配置文件验证
- 参数范围检查
- 默认值保护

### 通信安全
- 连接超时设置
- 错误重试机制
- 状态监控告警

## 许可证

本项目采用MIT许可证，详见LICENSE文件。

## 技术支持

如有问题或建议，请参考：
- 项目文档: README.md
- 架构说明: structure.md  
- 故障排除: 见本文件相关章节
- 开发指南: README.md中的开发章节

---

**注意**: 本项目支持模拟模式，即使在没有实际DAQ硬件的情况下也可以运行和测试GUI界面功能。