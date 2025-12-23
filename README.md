# asynROS Monitor - TPX4 数据采集系统

基于 EPICS 的高性能中子探测器数据采集与可视化系统。

## 系统特性

- **高性能数据采集**：DMA + CUDA 加速处理流水线
- **实时热力图可视化**：GPU 加速的多维数据可视化
- **PVAccess 集成**：通过 EPICS PVAccess 发布图像和数据
- **灵活配置**：基于 JSON 的配置管理系统
- **事件构建**：实时中子事件重建和处理

## 快速开始

### 启动 IOC

```bash
cd iocBoot/iocmonitorDAQ
./start.sh
```

### 启动数据采集

在 IOC shell 中执行：
```bash
dbpf("TPX4:Command", "runctrl=start")
```

或通过客户端 API（如果 ConfigParser 服务运行在 8081 端口）：
```bash
curl -X POST http://localhost:8081/execute \
  -d '{"cmd":"runctrl", "value":"start"}'
```

### 查看图像数据

```bash
# 查看当前图像
pvget TPX4:Image

# 实时监控图像更新
pvmonitor TPX4:Image
```

## 主要组件

### 数据采集
- **DMAClient** - DMA 数据读取（支持模拟模式）
- **cudaRing1D** - CUDA 统一内存环形缓冲区
- **eventBuild** - GPU 加速的事件构建

### 数据处理
- **DataDispatcher** - 三阶段流水线调度器
- **HeatmapController** - 热力图处理控制器
- **heatmapProcessor** - GPU 直方图计算

### 可视化
- **ImagePublisher** - PVAccess 图像发布
- **FieldMapper** - 可视化字段映射

### 配置管理
- **ConfigParser** - 命令解析和执行
- **rbcpConfig** - RBCP 寄存器配置

## 目录结构

```
├── monitorROSApp/        # 监控应用
│   ├── src/             # 源代码
│   └── Db/              # 数据库文件
├── neutronROSApp/        # 中子数据处理基础库
│   └── src/             # 基础类和工具
├── iocBoot/             # IOC 启动脚本
│   └── iocmonitorDAQ/   # 主 IOC 配置
├── docs/                # 文档
│   └── archive/         # 历史文档归档
└── .claude/             # AI 辅助开发工作目录

```

## 开发环境

- **平台**：NVIDIA Jetson AGX Orin / x86_64 with CUDA
- **EPICS Base**：7.x
- **CUDA**：11.4+
- **依赖库**：
  - pvAccess
  - pvData
  - pvDatabase
  - RapidJSON
  - FlatBuffers（可选，用于 Kafka）

## 文档

详细文档位于 `docs/` 目录：
- [架构说明](docs/ARCHITECTURE.md)（待创建）
- [API 参考](docs/API_REFERENCE.md)（待创建）
- [历史文档归档](docs/archive/)

## 许可证

[根据项目实际情况填写]

## 联系方式

[根据项目实际情况填写]
