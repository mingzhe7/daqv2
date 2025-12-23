# IOC 参数汇总（缓冲区 / Bar / Heatmap）

本文汇总当前代码中“写死/默认”的 IOC 关键参数，便于做汇报 PPT。所有容量单位默认 **Byte**；涉及 `cudaRing` 的实际分配大小按 `pitch=((len>>8)+2)<<8`（256B 对齐 + 额外 512B）计算。

## 1) CPU 侧 DMA/UDP `dataRing`（原始缓冲）

| 项目 | 数值 | 代码位置 |
|---|---:|---|
| ring 数量 | 4 | `monitorROSApp/src/rosMonitor.cpp:129` |
| 每个 ring 大小（默认） | 1,000,000,000 B ≈ 953.67 MiB | `monitorROSApp/src/rosMonitor.cpp:104` |
| ring 总大小（默认） | 4,000,000,000 B ≈ 3.73 GiB | `monitorROSApp/src/rosMonitor.cpp:104` + `monitorROSApp/src/rosMonitor.cpp:129` |
| `dataRing` 头文件默认值（未传参才会用） | 100,000,000 B | `include/dataRing.h:19` |
| 初始化调用 | `(*pRing)[i]->init(ringSize[i])` | `monitorROSApp/src/rosMonitor.cpp:750` |

## 2) CUDA Unified Memory 环形缓冲（bar + aux + mark）

### 2.1 配置入口

| 配置项 | 数值 | 代码位置 |
|---|---:|---|
| `barRingSize` | 20 | `monitorROSApp/src/rosMonitor.cpp:111` |
| `barSize` | 250 * 1024 * 1024 bytes（250 MiB） | `monitorROSApp/src/rosMonitor.cpp:112` |
| `auxSize` | 10 * 1024 * 1024 ints（≈40 MiB） | `monitorROSApp/src/rosMonitor.cpp:113` |
| `markSize` | 256 ints（1 KiB） | `monitorROSApp/src/rosMonitor.cpp:114` |
| `parsedDataBarSize` | `200*1024*1024/sizeof(ParsedData)` | `monitorROSApp/src/rosMonitor.cpp:122` |
| `sizeof(ParsedData)`（aarch64 实测） | 64 bytes | `monitorROSApp/src/ParsedData.h` |

> 注意：源 raw ring 的 `rSize` 使用 `barRingSize/4`，即 **5 个 bar**；目标 ParsedData ring 使用 `barRingSize`，即 **20 个 bar**。

### 2.2 `cudaRing1D`（源 raw，元素类型 `char`）

| 项目 | 数值 |
|---|---:|
| bar 数 | 5（`barRingSize/4`） |
| 每 bar payload（`barLength`） | 262,144,000 B（250.00 MiB） |
| 每 bar 实际分配（`barPitch`） | 262,144,512 B |
| aux（每 bar bytes / pitch） | 41,943,040 B / 41,943,552 B |
| mark（每 bar bytes / pitch） | 1,024 B / 1,536 B |
| 总分配（按 pitch 估算） | 1,520,448,000 B ≈ 1.42 GiB |

### 2.3 `cudaRingPD`（目标 ParsedData，元素类型 `ParsedData`）

| 项目 | 数值 |
|---|---:|
| bar 数 | 20 |
| 每 bar 元素数（`parsedDataBarSize`） | 3,276,800 |
| 每 bar payload（`barLength`） | 209,715,200 B（200.00 MiB） |
| 每 bar 实际分配（`barPitch`） | 209,715,712 B |
| aux（每 bar bytes / pitch） | 4,194,304 B / 4,194,816 B |
| mark（每 bar bytes / pitch） | 1,024 B / 1,536 B |
| 总分配（按 pitch 估算） | 4,278,241,280 B ≈ 3.98 GiB |

### 2.4 `cudaRing` 的 pitch 计算

| 项目 | 公式 | 代码位置 |
|---|---|---|
| `barPitch/auxPitch/markPitch` | `((len >> 8) + 2) << 8` | `include/cudaRing.hpp:261` |

## 3) 热力图 GPU 内部缓冲（UM，CPU 发布前会读取）

| 项目 | 配置/维度 | 大小（约） | 代码位置 |
|---|---:|---:|---|
| max batch size | 3,000,000 条 `ParsedData` | `valid_flags`≈ 3.0 MB | `monitorROSApp/src/HeatmapController.cpp:24`、`monitorROSApp/src/heatmapProcessor.cu:208` |
| 1D hist | 4096 bins（int） | 16,384 B | `monitorROSApp/src/heatmapProcessor.h:46` |
| 2D hist | 512×450（int） | 921,600 B | `monitorROSApp/src/heatmapProcessor.h:47`、`monitorROSApp/src/heatmapProcessor.h:48` |
| 3D hist | 64×128×128（int） | 4,194,304 B | `monitorROSApp/src/heatmapProcessor.h:49`、`monitorROSApp/src/heatmapProcessor.h:50`、`monitorROSApp/src/heatmapProcessor.h:51` |
| 哈希表 slots | 4,194,304 | keys≈32 MiB + values≈16 MiB | `monitorROSApp/src/GlobalGpuHashTable.h:75`、`monitorROSApp/src/GlobalGpuHashTable.cu:137` |
| 热力图内部合计（不含其它开销） | hist + flags + hash | ≈ 55.76 MiB | 同上 |

## 4) 热力图发布节奏（IOC 侧）

| 项目 | 数值 | 代码位置 |
|---|---:|---|
| 热力图发布间隔 | 100 ms（≈10 Hz） | `monitorROSApp/src/DataDispatcher.cpp:26` |

