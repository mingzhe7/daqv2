# GPU 像素聚类：AGX Orin 统一内存版完整修改计划

> 版本：v3.0  
> 日期：2026-06-25  
> 目标平台：Jetson AGX Orin，SM 8.7，Linux/L4T，CPU 与 iGPU 共享 SoC DRAM  
> 基于文档：`GPU聚类_整体方案与实现计划.md`、`GPU聚类方案设计总结.md`、`GPU聚类_大桶优化完整修改计划.md`  
> 本版目标：在修复大桶 O(N²) 和单 block 容量限制的同时，把全局排序、CUB 依赖、Orin Managed Memory 一致性和真实 DAQ 带宽竞争纳入首版设计。

---

## 0. 本版直接拍板的结论

| 决策项 | 本版结论 |
|---|---|
| 时间组织 | **首版直接对整个 T0 做一次全局复合键 radix sort**；不再按 slice 做聚类分段 |
| 旧 L2 | 删除“按 slice 计数排序”在聚类拓扑中的职责；slice 只用于重建 T0 内时间和统计 |
| 旧 L4 | 删除“跨 slice halo / slice_radius / 同 key 跨 slice 特判” |
| 大桶算法 | 相同 `(time_bin, pixel_id)` 压成 group，在 group 图上做全局内存 DSU |
| 候选索引 | 线性 `pixel_id = y*width+x`，显式枚举邻居坐标并校验二维边界，再在目标 time-bin 段内二分 |
| 候选方向 | 纯连通首版只查“当前 bin 的正向空间邻居 + 下一个 bin 的全部空间邻居”，不查负时间方向 |
| 内存策略 | CPU/GPU 交界缓冲可继续 Managed；**GPU 中间数组与 CUB workspace 全部 `cudaMalloc`** |
| Managed Memory | 明确 CPU/GPU 所有权交接；禁止 CPU 在 GPU 使用期间轮询或修改 Managed 缓冲 |
| CUB | **条件批准**，只经封装使用；必须先在目标 Orin + 固定 JetPack/CUDA 版本上通过资格测试 |
| 默认输出 | 首版默认输出原始顺序的 `cluster_id[]`；不默认做第二次按 root 排序 |
| 抗噪 | 首版只做 `minPts=0` 的精确连通；DBSCAN 核心/边界语义单独二期实现 |
| 小桶快路径 | 首版不做；所有规模统一走一条全局 group 路径，避免双算法维护 |

一句话版本：

> `Managed ParsedData → 直接生成复合 key/value → 全局 radix sort → group RLE → time-bin 稀疏目录 → group DSU → cluster_id`。

---

## 1. 为什么这版要删除 slice 聚类层

原方案同时存在两套时间量化：

1. L2 的物理 `slice`；
2. 聚类算法真正需要的 `time_bin = abs_tick / (s+1)`。

保留两套量化会额外引入：

- segmented radix sort；
- `slice_offsets[]`、`slice_group_offsets[]`；
- `slice_radius`；
- 跨 slice halo；
- 同一个 `(time_bin,pixel)` 被 slice 切成两个 group 的特判；
- 边界 group 是否连续的额外索引问题。

这些都不是聚类判据本身需要的复杂度。既然首版已经要引入全局 radix sort，直接按算法键排序更简单，也更容易验证。

### 1.1 slice 仍然保留的用途

删除的是 slice 的“聚类拓扑职责”，不是删除 slice 信息本身。slice 继续用于：

- 从包头和局部 ToA 重建 T0 内相对绝对时间；
- 输入合法性检查；
- DAQ 统计和故障定位；
- 与旧流水线日志对齐。

一旦复合键生成完成，后续聚类不再读取 slice 数组。

---

## 2. AGX Orin 平台约束及工程含义

### 2.1 共享物理 DRAM 不等于所有内存类型代价相同

AGX Orin 的 CPU 和 iGPU 使用同一套 SoC DRAM，因此没有独显场景的 PCIe H2D/D2H 路径；但 CUDA 的 device、managed、pinned 内存仍具有不同的可访问性、缓存和一致性行为。

本模块必须按“谁访问、访问几次、何时交接”选内存，而不能简单理解为“统一内存所以所有指针都用 `cudaMallocManaged`”。

### 2.2 Orin Managed Memory 的关键约束

Orin 不具备 Thor 才有的 Sysmem Full Coherency；目标设备应按 `concurrentManagedAccess == 0` 设计。Managed Memory 在 CPU 和 iGPU 侧可缓存，但 kernel launch、同步和所有权切换会涉及一致性维护，可能带来延迟波动。

因此：

- Managed 只用于确实需要 CPU/GPU 共享的输入和输出；
- GPU 会重复访问的 key、group、parent、scan、workspace 使用 device memory；
- CPU 不得在 GPU kernel 活跃期间读取或写入相关 Managed 页面；
- 所有权交接依赖 stream/event，不依赖“物理上是同一块内存”的直觉；
- `cudaStreamAttachMemAsync()` 只作为可测量的优化提示，不作为正确性前提；
- 不依赖 `cudaMemPrefetchAsync()` 作为 Orin 首版方案。

### 2.3 共享带宽是本模块的主要平台风险

全局排序没有 PCIe 传输，但会多次读写共享 LPDDR。DAQ 接收、eventBuilder、heatmap、CPU 解析、Kafka 和聚类会争用同一 DRAM/EMC。

因此任何性能结论必须在真实并发流水线下给出，不能只跑孤立 microbenchmark。

### 2.4 编译目标

生产构建直接生成 SM 8.7 机器码：

```makefile
-gencode arch=compute_87,code=sm_87
```

不把首次 PTX JIT 放进实时路径。构建产物记录 JetPack、L4T、CUDA、CUB/CCCL 和编译器版本。

---

## 3. 修改后的层次结构

| 新层 | 名称 | 职责 |
|---|---|---|
| L1 | 输入校验 + key/value 生成 | 过滤命中、重建时间、直接生成排序键和 `src_idx` |
| L2 | 全局复合键排序 | 对整个 T0 一次 radix sort |
| L3 | group 与 time-bin 目录 | RLE 压组、建立 active time-bin 段 |
| L4 | group 连通域 | 固定邻域查询 + 全局 DSU + 路径压缩 |
| L5 | 输出 | 生成原始顺序 `cluster_id`；按需再物化连续簇 |
| L0 | 抗噪二期 | per-hit 核心判定、core-core DSU、border 归属 |

旧的“L2 slice counting sort”和“L4 跨 slice 合并”从聚类主路径删除。

---

## 4. 时间和复合键定义

### 4.1 T0 内时间

本模块不做跨 T0 聚类。每个 T0 内重建：

```cpp
uint64_t abs_tick_t0;
```

这里的 `abs_tick_t0` 是 T0 内统一时间轴，不要求是设备开机以来的绝对时间。

实现前必须冻结：

- 包头 SID/PID 到 slice 起点 tick 的公式；
- 局部 ToA 回绕处理；
- `s` 与 tick 的单位；
- T0 起止边界语义；
- 重建失败命中的处理方式。

### 4.2 时间分组

聚类时间条件：

```text
|t_i - t_j| <= s
```

定义：

```cpp
W           = s + 1;
time_bin    = abs_tick_t0 / W;
time_offset = abs_tick_t0 % W;
```

这样任意满足 `|Δt| <= s` 的两 hit 最多位于相同或相邻 time bin。

### 4.3 空间键

```cpp
pixel_id = gy * detector_width + gx;
```

空间判据明确为 Chebyshev 半径：

```text
max(|dx|, |dy|) <= d
```

其中默认 `d=1`，预留 `d=2`。

### 4.4 group 与排序键

```cpp
group_key = (time_bin << pixel_bits) | pixel_id;
sort_key  = (group_key << offset_bits) | time_offset;
```

排序顺序即：

```text
time_bin → pixel_id → time_offset
```

相同 `(time_bin,pixel_id)` 的命中连续，且组内时间有序。

### 4.5 位宽与无效 sentinel

初始化时计算：

```cpp
pixel_bits   = ceil_log2(detector_width * detector_height);
offset_bits  = ceil_log2(W);
timebin_bits = ceil_log2(max_time_bin + 1);
payload_bits = pixel_bits + offset_bits + timebin_bits;
```

选择键类型：

```text
payload_bits <= 31  → uint32_t key
payload_bits <= 63  → uint64_t key
否则               → 配置失败，不允许截断
```

保留最高一个排序位表示无效命中：

```cpp
invalid_key = KeyT(1) << payload_bits;
end_bit     = payload_bits + 1;
```

有效 key 必须小于 `invalid_key`。CUB 只排序 `[0, end_bit)`，避免无意义的高位 pass。

### 4.6 group 压缩正确性

一个 group 内：

- 像素完全相同，空间距离为 0；
- 时间都落在宽度 `W=s+1` 的同一 bin；
- 任意两 hit 的时间差最多 `W-1=s`。

所以组内为完全图。`minPts=0` 时把整个 group 压成一个 DSU 节点是精确等价变换。

---

## 5. 新的完整数据流

```text
Managed ParsedData[N]
       |
       |  上游 stream/event 保证输入已完成，CPU 不再访问
       v
L1 validateAndBuildKeyKernel
       |  valid:  sort_key + src_idx
       |  invalid: invalid_key + src_idx
       |  device scalar: valid_count
       v
L2 cub::DeviceRadixSort::SortPairs(DoubleBuffer)
       |  全局排序 N 项，无效项聚到尾部
       v
L3A markGroupStartsKernel
       v
    CUB inclusive scan
       |  hit_to_group[]、group_count(device scalar)
       v
L3B materializeGroupsKernel
       |  group_key[]、group_begin[]、parent[]
       v
L3C markTimeBinRuns + scan + materializeBinRuns
       |  bin_key[]、bin_begin[]、group_bin_run[]
       v
L4 unionGroupsKernel
       |  当前 bin 正向空间邻居
       |  下一 bin 全部空间邻居
       v
L4 compressParentsKernel
       v
L5 markRoots + scan
       |  root → dense cluster id
       v
L5 scatterClusterIdKernel
       |  cluster_id[src_idx]
       v
Managed/device output
```

### 5.1 N=0 快速返回

调用者已知原始 `N`。当 `N==0` 时，不调用 CUB，不读取 `scan[N-1]`，直接在传入 stream 上清零输出计数并返回。`valid_count==0` 或 `group_count==0` 的非空输入同样必须由设备端分支安全处理。

### 5.2 为什么首版可以排序原始 N，而不先把 N_valid 拿回 CPU

CUB 的 `num_items` 是 host 参数。若先 GPU 过滤再让 CPU 读取 `N_valid`，会引入一次 host fence，破坏异步流水线。

首版采用 sentinel：

- 输入 N 已知；
- 有效项写真实 key；
- 无效项写 `invalid_key`；
- 一次排序 N 项，无效项自动聚到末尾；
- `valid_count` 始终保留为 device scalar；
- 后续 kernel 以 N 上界启动，并在设备端检查 `i < valid_count`、`g < group_count`。

这是有意识的异步设计。若真实数据中无效比例很高，再根据 profile 增加可选 compaction 路径，不作为首版前置条件。

---

## 6. L1：直接生成 key/value，不再落完整 SoA

原计划先写 `gx[]/gy[]/abs_tick[]/src_idx[]`，再单独构造 key。Orin 上这会增加共享 DRAM 写入和再次读取。

首版合并为一个 kernel：

```cpp
validateAndBuildKeyKernel(
    const ParsedData* input,
    uint32_t N,
    KeyT* key_current,
    uint32_t* src_current,
    uint32_t* valid_count,
    DeviceErrorFlags* errors);
```

每个输入项：

1. 复用现有 Pileup、全零、EoC、芯片坐标合法性判断；
2. 计算全局 `(gx,gy)`；
3. 重建 `abs_tick_t0`；
4. 计算 `pixel_id/time_bin/time_offset`；
5. 做位宽和范围检查；
6. 有效则写复合 key，无效则写 sentinel；
7. `src_current[i]=i`；
8. 有效命中累加 device `valid_count`。

`cluster_id[]` 在该阶段可统一初始化为 `INVALID_CLUSTER_ID`，保证无效输入输出明确。

### 6.1 不变量

- `0 <= gx < detector_width`；
- `0 <= gy < detector_height`；
- `time_offset < W`；
- 有效 `sort_key < invalid_key`；
- `valid_count <= N`；
- key encode/decode 往返一致。

---

## 7. L2：全局 CUB radix sort

### 7.1 使用范围

本模块只批准以下 CUB device-wide primitive：

```cpp
cub::DeviceRadixSort::SortPairs
cub::DeviceScan::InclusiveSum
```

不引入 `thrust::device_vector`，不让 CUB 类型扩散到业务接口。

### 7.2 封装边界

建立唯一封装：

```text
ClusterPrimitives.cuh
ClusterPrimitives.cu
```

对外只暴露：

```cpp
cudaError_t radixSortPairsAsync(..., cudaStream_t stream);
cudaError_t inclusiveScanAsync(..., cudaStream_t stream);
```

业务 kernel 不直接包含 CUB 调用。

### 7.3 DoubleBuffer

排序使用已预分配的两套 key/value 缓冲：

```cpp
cub::DoubleBuffer<KeyT>    keys;
cub::DoubleBuffer<uint32_t> values;
```

要求：

- 初始化时查询临时空间；
- workspace 一次 `cudaMalloc`，全生命周期复用；
- 每次调用显式传 `cudaStream_t`；
- 排序后从 `DoubleBuffer::Current()` 获取真实结果地址；
- 不假设结果一定落在固定的 A 或 B 缓冲；
- 只排序有效位 `[0,end_bit)`；
- 热路径无 `cudaMalloc/cudaFree`。

### 7.4 CUB 在 Tegra 上的资格门槛

NVIDIA 文档仍把 CUB 标记为 Tegra experimental，所以不能只因“桌面 CUDA 正常”就直接上线。

必须先在实际部署组合上完成 Phase CUB-Q：

- 固定 AGX Orin 型号和内存容量；
- 固定 JetPack/L4T/CUDA/CUB 版本；
- `uint32`、`uint64` key；
- N = 0、1、小规模、真实 P50/P95/P99、最大配置容量；
- 非默认 stream；
- 反复运行和长时间 soak；
- 与 CPU `std::sort` 对拍；
- 与 eventBuilder、heatmap 并发运行；
- 检查错误、hang、结果漂移、P99/max 延迟和 workspace 大小。

资格测试未通过时，不静默切换到未经验证的自研跨 block 排序；该版本直接 No-Go，另立排序后端任务。

---

## 8. L3：RLE group 和稀疏 time-bin 目录

### 8.1 group start

排序后有效项位于 `[0, valid_count)`：

```cpp
group_prefix = sorted_key[i] >> offset_bits;
start[i] = (i < valid_count) &&
           (i == 0 || group_prefix != previous_group_prefix);
```

无效尾部的 `start[i]` 必须为 0，不能生成“无效 group”。

对 `start[0..N)` 做 inclusive scan：

```cpp
hit_to_group[i] = scan[i] - 1;   // 仅有效项读取
group_count     = scan[N-1];     // device scalar
```

### 8.2 group 元数据

对每个 group 起点写：

```cpp
group_key[g]   = sorted_key[i] >> offset_bits;
group_begin[g] = i;
parent[g]      = g;
```

并写 sentinel：

```cpp
group_begin[group_count] = valid_count;
```

不单独存 `min_tick/max_tick`：

```cpp
min_tick(g) = decode_tick(sorted_key[group_begin[g]]);
max_tick(g) = decode_tick(sorted_key[group_begin[g+1]-1]);
```

这样少两组 64-bit group 数组，降低 Orin 带宽和 workspace。

### 8.3 active time-bin run

`group_key[]` 已按 `time_bin,pixel_id` 排序。再标记：

```cpp
bin_start[g] = (g < G) &&
               (g == 0 || time_bin(g) != time_bin(g-1));
```

scan 后生成：

```cpp
bin_key[run]        // 实际 time_bin
bin_begin[run]      // 该 bin 的 group 起点
group_bin_run[g]    // 当前 group 属于哪个 active bin run
bin_begin[B] = G
```

这是稀疏目录，不创建按 tick 展开的 dense 时间数组。

对某 group：

- 当前 bin 就是 `run`；
- 下一个数值相邻 bin 若存在，只可能是 `run+1`；
- 先检查 `current_bin < max_encodable_time_bin`，再计算 `current_bin+1`；
- 必须检查 `bin_key[run+1] == current_bin + 1`。

候选 pixel 只在目标 bin 的 `[bin_begin[r], bin_begin[r+1])` 中二分查找。

---

## 9. L4：固定邻域 group DSU

### 9.1 候选方向

连通边是无向的，因此纯连通首版只枚举一次：

#### 当前 time bin

只查 row-major 字典序正向空间邻居：

```cpp
dy > 0 || (dy == 0 && dx > 0)
```

#### 下一个 time bin

查全部空间邻居：

```cpp
dx,dy ∈ [-d,+d]
```

包括 `(dx,dy)=(0,0)`，用于同一像素跨相邻 bin 的连接。

候选上限：

```text
d=1: 4 + 9  = 13
d=2: 12 + 25 = 37
```

这样无需枚举 `dt=-1`，天然消除 `time_bin==0` 的负向下溢风险。

### 9.2 必须先做二维边界检查

禁止直接对线性 `pixel_id` 加 `dx/dy` 偏移。候选必须按以下顺序构造：

```cpp
int nx = x + dx;
int ny = y + dy;

if (nx < 0 || nx >= detector_width ||
    ny < 0 || ny >= detector_height) {
    continue;
}

uint32_t candidate_pixel = ny * detector_width + nx;
```

这是发布版的必要逻辑，不是 debug 统计。否则第 0 列向左会绕到上一行最后一列，最后一列向右会绕到下一行第 0 列。

### 9.3 group 查询

目标 time-bin 段内每个 pixel 最多一个 group。对 `candidate_pixel` 做 lower_bound：

```cpp
[g_begin, g_end) = target_bin_range;
h = lower_bound_pixel(group_key, g_begin, g_end, candidate_pixel);
```

只有精确等于目标 pixel 才产生候选边。

### 9.4 时间边判定

#### 同一 bin

空间满足即可 union，因为同 bin 任意两时刻差不超过 `s`。

#### 下一 bin

设当前 group 为 A，下一 bin group 为 B：

```cpp
A_max = decode_tick(sorted_key[group_begin[A+1]-1]);
B_min = decode_tick(sorted_key[group_begin[B]]);
```

相邻 bin 下必有 `B_min > A_max`。边存在的充要条件：

```cpp
B_min - A_max <= s
```

成立时两个 group 各自内部已连通，只需一次 `union(A,B)`。

### 9.5 DSU 约束

```cpp
parent[g] = g;
```

采用 union-by-min：较大 root 只允许指向较小 root。

实现必须满足：

- `find` 追到当前 root；
- hook 使用完整 CAS 重试循环；
- CAS 失败后重新读取 root；
- parent 单调减小，不产生环；
- 不用 `__syncthreads()` 充当跨 block 同步；
- union 与最终压缩由 kernel 边界分开；
- debug 统计 CAS retry、最大 parent depth、越界和异常循环。

Kernel 映射：

```text
一个线程处理一个 group；grid 按 N 上界启动，设备端 g < group_count
```

不存在“一桶必须塞进一个 block/shared memory”的假设。

---

## 10. L5：默认只输出 cluster_id，避免第二次排序

原需求允许“按簇连续数组”或“每 hit 一个 cluster_id”。Orin 首版默认选择后者，避免第二次全局排序和完整 `ParsedData` 搬运。

### 10.1 压缩 root

union 完成后：

```cpp
parent[g] = find(parent, g);
```

### 10.2 root 变成稠密 cluster id

标记：

```cpp
root_flag[g] = (parent[g] == g);
```

scan 后得到：

```cpp
dense_id_of_root[g]
cluster_count
```

不需要按 root 排序。

### 10.3 回写原始顺序

对每个有效排序后 hit：

```cpp
g       = hit_to_group[i];
root    = parent[g];
cid     = dense_id_of_root[root];
src     = sorted_src_idx[i];
cluster_id[src] = cid;
```

无效 hit 保持 `INVALID_CLUSTER_ID`。

### 10.4 可选输出模式

```cpp
enum class ClusterOutputMode {
    ClusterIdOnly,   // 默认，最省带宽
    GroupedIndices,  // 排序 src_idx，输出 offsets
    GroupedHits      // 最后才复制完整 ParsedData
};
```

只有下游明确要求同簇连续时才启用第二次 `(cluster_id,src_idx)` sort。优先输出 `GroupedIndices`，避免在 GPU 上反复搬大结构体。

---

## 11. Orin 内存放置方案

| 缓冲 | 建议内存 | CPU 可访问 | 原因 |
|---|---|---:|---|
| 上游 `ParsedData[]` | 保留现有 Managed/cudaRing | 是 | 与 eventBuilder、CPU/下游集成 |
| `cluster_id[]` | CPU 消费则 Managed；GPU 消费则 device | 视模式 | 只在边界处共享 |
| grouped `src_idx[]/offsets[]` | CPU 消费则 Managed | 是 | 输出量小于完整 hit |
| key 双缓冲 | `cudaMalloc` | 否 | GPU 重复读写、参与 CUB |
| src_idx 双缓冲 | `cudaMalloc` | 否 | GPU 重复读写 |
| flags/scan/hit_to_group | `cudaMalloc` | 否 | GPU 中间态 |
| group_key/group_begin/parent | `cudaMalloc` | 否 | GPU 热数据 |
| bin_key/bin_begin/group_bin_run | `cudaMalloc` | 否 | GPU 热数据 |
| CUB temp storage | `cudaMalloc` | 否 | device-wide primitive workspace |
| 少量统计回传 | device scalar + pinned host staging | 是 | 避免 CPU 轮询 Managed 页 |

### 11.1 所有权交接规则

#### GPU 上游 → GPU 聚类

- 同 stream：天然有序；
- 不同 stream：用 `cudaEventRecord` + `cudaStreamWaitEvent`；
- CPU 不介入，不做 Managed attach 切换。

#### CPU 写输入 → GPU 聚类

1. CPU 完成所有写入；
2. CPU 停止访问；
3. 可选在目标 stream 上调用 `cudaStreamAttachMemAsync(..., cudaMemAttachSingle/Global)`；
4. 启动聚类。

是否启用 attach hint 由真机 A/B 测试决定。

#### GPU 写输出 → CPU 读取

1. 所有输出 kernel 在同 stream 排队；
2. 可选 `cudaStreamAttachMemAsync(..., cudaMemAttachHost)`；
3. 记录完成 event；
4. CPU 等 event 完成后才读取。

禁止 CPU 通过读取 Managed 计数器轮询 GPU 进度。

### 11.2 热路径禁止事项

- 每 T0 `cudaMalloc/cudaFree`；
- `cudaDeviceSynchronize()`；
- CPU 在 kernel 期间触碰输入/输出 Managed 页；
- 把 key、parent、CUB workspace 改成 Managed 只为“接口统一”；
- 依赖隐式默认 stream 同步。

---

## 12. Workspace 与内存预算

按容量 `Nmax` 一次性创建 workspace，T0 间复用。

首版主要容量约为：

```text
key double buffer                 2 × KeyT × N
src_idx double buffer             2 × 4B × N
scan/hit_to_group                 4B × N
group_key                         8B × G
group_begin                       4B × (G+1)
parent                            4B × G
group_bin_run                     4B × G
bin_key                           8B × B
bin_begin                         4B × (B+1)
CUB sort/scan temp                初始化查询
可选 cluster_id                  4B × N
```

其中 `G<=N`、`B<=G`。64-bit key 且最坏 `G=B=N` 时，除输入、输出和 CUB temp 外约为 60B/命中量级；实现中通过阶段复用 flags、scan 和备用 buffer 进一步降低。

### 12.1 Orin 上的容量规则

- 不以单次 `cudaMemGetInfo()` 作为唯一容量依据；
- 配置显式 `max_hits_per_t0` 和 `workspace_budget_bytes`；
- 给 eventBuilder、heatmap、系统和 Kafka 预留固定余量；
- 超过容量时返回明确错误/降级状态，禁止临时扩容；
- 用 `tegrastats` 观察 RAM、SWAP、EMC、GR3D、温度和功耗；
- 生产默认不依赖 swap 承接 CUDA 工作集。

---

## 13. 主机接口建议

```cpp
struct PixelClusterConfig {
    uint32_t detector_width;
    uint32_t detector_height;
    uint64_t t0_width_ticks;
    uint64_t time_window_ticks;   // s
    uint32_t spatial_radius;      // d = 1 or 2
    uint32_t min_pts;             // 首版必须为 0

    uint32_t max_hits_per_t0;
    size_t   workspace_budget_bytes;

    ClusterOutputMode output_mode;
    bool use_managed_attach_hints;
    bool enable_debug_checks;
};

struct PixelClusterDeviceStats {
    uint32_t input_hits;
    uint32_t valid_hits;
    uint32_t group_count;
    uint32_t active_time_bins;
    uint32_t cluster_count;
    uint32_t max_group_hits;
    uint64_t neighbor_probes;
    uint64_t candidate_edges;
    uint64_t union_attempts;
    uint64_t union_retries;
    uint32_t max_parent_depth;
    uint32_t error_flags;
};

cudaError_t clusterPixelsAsync(
    const ParsedData* input,
    uint32_t input_count,
    PixelClusterWorkspace* workspace,
    PixelClusterOutput* output,
    cudaStream_t stream);
```

接口契约：调用者负责保证 input 在该 stream 上可用，并负责在 CPU 读取 output 前等待完成 event。

---

## 14. 文件级修改

```text
pixelCluster/
├── PixelCluster.h
├── PixelCluster.cu                 # 流水线调度
├── ClusterConfig.h
├── ClusterWorkspace.h/.cu          # device/managed 内存策略与生命周期
├── ClusterKey.cuh                  # 位宽、编码、解码、sentinel
├── ClusterPrimitives.cuh/.cu       # CUB 唯一封装
├── ClusterGroups.cuh               # RLE、bin run 数据结构
├── ClusterUnionFind.cuh             # GPU DSU
├── ClusterManagedOwnership.h        # debug 所有权状态机
├── ClusterCpuGolden.cpp
├── tests/
│   ├── test_key.cpp
│   ├── test_group_rle.cpp
│   ├── test_neighbor_bounds.cpp
│   ├── test_group_dsu.cpp
│   ├── test_managed_handoff.cpp
│   ├── test_cub_qualification.cpp
│   └── test_end_to_end.cpp
└── Makefile
```

CUB 只允许出现在 `ClusterPrimitives.*` 和资格测试中。

---

## 15. 分阶段实施计划

### Phase 0：冻结平台和语义

产出：

- 记录 AGX Orin 型号、32/64GB、JetPack、L4T、CUDA、CUB/CCCL、GCC/NVCC；
- 记录 `cudaDeviceProp`，尤其是 `major/minor`、`concurrentManagedAccess`、`hostRegisterSupported`；
- 固定生产 `nvpmodel` 模式和测试时钟策略；
- 冻结 `abs_tick_t0` 重建公式；
- 统计真实 N、无效率、每 T0 分布、热像素重复率；
- 确认下游首版接受 `cluster_id[]`。

验收：所有待定项有明确值，测试环境可复现。

### Phase CUB-Q：CUB Orin 资格测试

产出：

- 独立 `cub_qualification` 可执行程序；
- SortPairs/InclusiveSum 的正确性、稳定性、内存和延迟报告；
- 固定版本清单；
- 非默认 stream、并发负载和长时间 soak 结果。

Go 条件：

- 与 CPU 全量对拍一致；
- 无 hang、非法访问、结果漂移；
- workspace 可控；
- P99/max 延迟无不可接受长尾；
- 在 DAQ 并发场景不破坏系统节拍。

No-Go：停止主线实现，单独评估替代排序后端，不在本 patch 偷塞自研排序。

### Phase 1：CPU golden 与 key

产出：

- CPU 全量两两比较连通参考实现；
- T0 时间重建；
- 32/64-bit key 模板；
- encode/decode、sentinel、溢出测试。

验收：随机和边界输入下 key 无碰撞、无截断，CPU 聚类可信。

### Phase 2：L1 + 全局排序

产出：

- `validateAndBuildKeyKernel`；
- invalid sentinel；
- device `valid_count`；
- CUB DoubleBuffer 全局排序。

验收：

- 有效 key 全部位于无效 key 之前；
- 有效区 key 非降序；
- `src_idx` 是完整置换；
- N=0/1/5k/20k/真实最大值正确；
- 非默认 stream 正确；
- 热路径无主机同步和动态分配。

### Phase 3：group RLE + time-bin 目录

产出：

- group start + scan；
- `hit_to_group`；
- `group_key/group_begin`；
- active bin run 目录。

验收：

- `sum(group_size)==valid_count`；
- 5000 个同像素同 bin 命中压成一个 group；
- 每 bin 内 pixel 严格递增；
- group 和 bin 的 sentinel 正确；
- 与 CPU 分组一致。

### Phase 4：group DSU

产出：

- 当前 bin 正向邻居枚举；
- 下一 bin 全邻居枚举；
- 二维边界防 wrap；
- bin 内二分查找；
- union-by-min CAS；
- 路径压缩。

验收：

- d=1/d=2、横线、竖线、对角线、时间链正确；
- 5000/10k/20k 大桶不依赖 block 容量；
- 每 group probe 数不超过 13/37；
- CPU/GPU 集合分区完全一致；
- parent 无环、无越界、压缩后为 root。

### Phase 5：cluster_id 输出与集成

产出：

- root mark + scan；
- dense cluster id；
- 原始顺序 scatter；
- 与 DirectHistogram 并列接入现有 stream/ring。

验收：

- 每个有效 hit 恰有一个 cluster id；
- 无效 hit 为 sentinel；
- cluster id 稠密范围 `[0,cluster_count)`；
- 不做第二次排序也能满足首版下游契约。

### Phase 6：Managed 所有权和多 stream 验证

产出：

- 上游同 stream、跨 stream event 依赖；
- CPU→GPU、GPU→CPU 所有权交接测试；
- attach hint on/off A/B；
- debug 所有权状态机和误用断言。

验收：

- CPU 不并发触碰 GPU 使用中的 Managed 缓冲；
- 无隐式 device-wide 同步；
- attach hint 是否保留由实测决定。

### Phase 7：可选 grouped output

仅当下游明确要求：

- `(dense_cluster_id,src_idx)` 第二次 sort；
- `cluster_offsets[]`；
- 优先 `GroupedIndices`；
- 最后按需 materialize 完整 `ParsedData`。

该阶段单独测算带宽，不阻塞 `ClusterIdOnly` 上线。

### Phase 8：Orin 真实负载性能与热稳定性

固定：

- 部署 nvpmodel；
- 风扇/散热条件；
- JetPack/CUDA 构建；
- DAQ、heatmap、Kafka 并发组合。

测量：

- L1、sort、scan、RLE、lookup/union、compression、output；
- p50/p95/p99/max；
- EMC、GR3D、CPU、RAM、SWAP、温度、功耗；
- attach hint on/off；
- 32-bit vs 64-bit key；
- isolated vs full-pipeline；
- 冷机、预热和长期热稳态。

验收：整个系统持续跟上 40ms T0 节拍，并保留由项目定义的安全余量；不得只凭平均耗时通过。

### Phase 9：精确 minPts/抗噪

单独开发：

1. 每 hit 在当前/前后 time bin 的有序 group run 中二分统计 `[t-s,t+s]`；
2. 标记核心 hit；
3. 只做 core-core DSU；
4. 非核心 border hit 选择确定性的相邻核心 root；
5. border 不连接两个核心分量；
6. 无核心邻居的点标 noise。

不能用 group count 代替 per-hit 核心判定，也不能使用“一端核心就 union”。

---

## 16. 必测正确性矩阵

| 场景 | 预期 |
|---|---|
| 0 hit | 0 group、0 cluster |
| 1 hit | 1 group、1 cluster |
| 无效命中混入 | 全部排到尾部，不产生 invalid group |
| 5000 hit 同像素同 bin | 1 group、1 cluster |
| 同像素相邻 bin，最小间隔 = s | 合并 |
| 同像素相邻 bin，最小间隔 = s+1 | 不合并 |
| 当前 bin 正向邻居 | 每条边只处理一次 |
| x=0 向左 | 跳过，不绕到上一行末列 |
| x=width-1 向右 | 跳过，不绕到下一行首列 |
| 四角和四边 | 无 wrap、无越界 |
| 最后一个可编码 time bin | 不做 `+1` 溢出 |
| 横/竖/对角线 | d=1 正确连通 |
| 隔一死像素 | d=1 断，d=2 可连 |
| A-B、B-C 合法而 A-C 超窗 | 通过传递性同簇 |
| 跨旧 slice 边界 | 无特殊逻辑仍正确合并 |
| ToA 回绕 | 依据重建时间正确 |
| 大量重复 key | RLE 和 sort 结果正确 |
| 大量 singleton | G≈N 时容量和速度可控 |
| DSU 对抗长链 | 无死循环，最终完全压缩 |
| 随机小样本 | 与 CPU O(N²) golden 分区一致 |

对比分区时先 canonicalize cluster id，只比较集合划分，不比较内部 root 数字。

---

## 17. 必测性能矩阵

规模：

```text
N = 32, 128, 512, 1k, 5k, 10k, 20k，以及真实 P50/P95/P99/max T0
```

分布：

1. 均匀稀疏；
2. 单热像素重复；
3. 小区域高密；
4. 多独立簇；
5. 单长链；
6. 大量 singleton；
7. 高无效率输入；
8. 真实 DAQ 回放。

记录：

```text
N / valid_count / G / B / cluster_count
N/G 压缩率
key width / sorted bit count
CUB temp bytes
各阶段 GPU 时间
neighbor probes / candidate edges
union attempts / retries / max depth
Managed attach 开关耗时
EMC / GR3D / CPU / RAM / SWAP / 温度 / 功耗
p50 / p95 / p99 / max
```

主要判据：

- 大桶增长不呈 N²；
- sort 带宽不把 DAQ/heatmap 拖出 40ms 节拍；
- 无 Managed coherence 长尾；
- 热稳态与冷机结果都可接受。

---

## 18. 风险与应对

| 风险 | 应对 |
|---|---|
| CUB 在 Tegra 为 experimental | 独立资格测试、版本锁定、唯一封装、No-Go gate |
| 全局排序争用 LPDDR | 真实并发 profile、有效位排序、32-bit 特化、默认不做第二次 sort |
| Managed 一致性长尾 | 仅边界缓冲 Managed；device workspace；显式 event 所有权交接 |
| CPU 误触 Managed | debug 状态机、接口契约、禁止轮询 device 结果 |
| pixel_id 行边界 wrap | 先校验 nx/ny，再编码 pixel_id；专门边角测试 |
| time bin 溢出 | 只查下一 bin并显式检查；key 位宽启动前验证 |
| N_valid 需要 host 同步 | sentinel 排序 N；计数保持 device scalar |
| G≈N 内存偏大 | workspace 预算、数组复用、按需 32-bit key、禁热路径扩容 |
| 第二次输出排序过重 | 首版 `ClusterIdOnly`；Grouped 输出单独开关 |
| abs_tick 语义错误 | Phase 0 冻结公式，CPU/GPU逐 hit 对拍 |
| DSU 竞态 | union-by-min、CAS 重试、对抗测试、分阶段压缩 |
| 无 legacy 实现可 shadow | 以 CPU golden 为基准，不为对比补一套即将废弃的后端 |

---

## 19. 回滚和发布策略

### 19.1 配置开关

```text
pixel_cluster_enabled = true|false
pixel_cluster_backend = global_group
output_mode            = cluster_id|grouped_indices|grouped_hits
managed_attach_hints   = true|false
```

若代码库已有可运行 legacy 后端，可保留一个发布周期，仅对小样本 shadow；若不存在，不为 shadow 人工实现旧算法。

### 19.2 提交顺序

```text
1. platform fingerprint + CPU golden
2. CUB qualification executable
3. key encoding + sentinel
4. global radix sort
5. group RLE
6. active time-bin directory
7. group DSU + boundary fix
8. dense cluster_id output
9. Managed ownership integration
10. real-load profiling
11. optional grouped output
12. minPts phase 2
```

每个提交可编译、可单测、可独立回退。

---

## 20. 完成定义（Definition of Done）

首版完成必须同时满足：

1. 聚类拓扑不再依赖 slice 分段；
2. 没有跨 slice halo、slice_radius 或同 key 拆分特判；
3. 任意 kernel 都不要求一整个桶装入单 block/shared memory；
4. `minPts=0` 下与 CPU golden 的集合分区完全一致；
5. 5k、10k、20k 和真实最大规模无 O(N²) 枚举；
6. d=1/d=2 每 group probe 上限分别为 13/37；
7. 四边四角不存在 pixel_id wrap 错并；
8. key 无溢出、无效 sentinel 不生成 group；
9. parent 无环、无越界、最终完全压缩；
10. 首版仅一次全局 key sort 即可输出稠密 `cluster_id`；
11. GPU 中间缓冲和 CUB temp 均为 device allocation；
12. Managed 输入输出有明确 event 所有权交接，CPU 不并发访问；
13. 热路径无动态分配、无 `cudaDeviceSynchronize()`；
14. CUB 已在目标 Orin/版本组合通过资格测试；
15. 在真实 DAQ + heatmap + 下游并发和热稳态下持续满足 40ms T0 节拍及项目余量。

---

## 21. 参考依据

- NVIDIA《CUDA for Tegra》：Tegra CPU/iGPU 共享 SoC DRAM；不同 CUDA 内存类型的缓存与访问特性；Managed Memory 一致性维护；Orin/Thor 的 coherency 差异；Tegra 上 CUB 状态；SM 8.7 直接编译建议。
- NVIDIA CCCL/CUB `DeviceRadixSort` 文档：DoubleBuffer、显式 temporary storage、bit range 和 stream 参数。
- 原项目方案文档：稀疏 membership-only 聚类、AGX Orin 统一内存、T0 40ms、d/s/minPts 语义和现有流水线集成点。
