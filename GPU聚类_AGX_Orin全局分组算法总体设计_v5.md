# GPU 像素聚类：AGX Orin 全局分组算法总体设计

> 版本：v5.0  
> 日期：2026-06-25  
> 目标平台：Jetson AGX Orin  
> 文档定位：描述算法的总体结构、数学依据、分层职责和取舍；不展开 CUDA kernel、线程块、scan、workspace 或具体接口实现。

---

## 0. 设计结论

本方案将一个 T0 内的有效像素命中看成一张稀疏时空图：

- 每个 hit 是一个顶点；
- 两个 hit 在空间上足够接近，并且时间差不超过成型窗口 `s`，就在它们之间建立一条无向边；
- 一个 cluster 就是这张图的一个连通分量。

首版主路径确定为：

```text
L1  命中校验、统一时间重建、复合键生成
        ↓
L2  整个 T0 按时空复合键做一次全局排序
        ↓
L3  相同 time-bin + pixel 的 hit 无损压缩为 group，建立稀疏时间目录
        ↓
L4  在 group 图上做固定邻域查询和并查集合并
        ↓
L5  将 group 连通分量映射回原始 hit，输出 cluster_id
```

核心思想不是“把 hit 排序后在附近扫一段”，而是：

> **排序建立精确的稀疏字典；相同位置和时间格的 hit 先压成 group；每个 group 显式枚举数学上可能相连的有限个邻居 key，再做精确查询和连通域合并。**

因此，本方案同时消除：

- hit 两两比较导致的 `O(N²)`；
- “一个 slice 必须装进一个 CUDA block”的容量约束；
- slice 边界 halo、同 key 被 slice 切开等特殊逻辑；
- dense XYT 网格的大量空内存；
- Morton 排序后扫描固定窗口可能漏邻居的问题。

---

## 1. 问题定义

### 1.1 输入

一个 T0 内有 `N` 条解析后的命中。每个有效 hit 归一化为：

```text
h_i = (x_i, y_i, t_i, src_i)
```

其中：

- `x_i, y_i`：跨芯片偏移处理后的全局像素坐标；
- `t_i`：T0 内统一时间轴上的绝对 tick；
- `src_i`：该 hit 在原始输入数组中的位置。

输入顺序可以完全乱序。

### 1.2 聚类判据

两个 hit 直接相连，当且仅当：

```text
max(|x_i-x_j|, |y_i-y_j|) <= d
且
|t_i-t_j| <= s
```

默认 `d=1`，即 8 邻接；可预留 `d=2`。

这里的 cluster 采用**连通分量语义**。例如：

```text
A 与 B 相连，B 与 C 相连
```

即使 A 与 C 不直接满足时间条件，A、B、C 仍属于同一个 cluster。

### 1.3 首版范围

首版实现纯连通聚类：

```text
minPts = 0
```

即任何满足时空判据的边都参与连通。抗噪的 DBSCAN 核心点语义作为独立扩展，不混入首版主路径。

### 1.4 输出

默认输出：

```text
cluster_id[src_i]
```

即 cluster id 与原始输入顺序对齐。无效 hit 使用独立的 invalid id。

首版不要求把完整 `ParsedData` 再按簇重排；只有下游明确需要“同簇连续”时，才增加可选的 grouped output。

---

## 2. 设计约束

本方案由以下约束共同决定。

### 2.1 数据极度稀疏

探测器平面很大，但实际命中只占极少位置。为所有 XYT 位置铺 dense 网格会让绝大多数带宽和内存消耗在空单元上，因此工作集必须随真实 hit 数量增长，而不是随探测器总体积增长。

### 2.2 输入时间乱序

DAQ 读取和解析后的 hit 不保证按到达时间排列。算法不能依赖输入局部顺序，也不能假设线性缓冲中的相邻 hit 在时空上相近。

### 2.3 单个局部时间区间可能很热

一个 slice 可能出现 5k、10k 甚至更多 hit。算法不能要求一个 slice 由一个 block 独占，也不能在热区内退化成 hit 的全对全比较。

### 2.4 slice 不是算法边界

物理 slice 用于数据采集和时间重建，但它与聚类时间窗口 `s` 不一定对齐。若把 slice 当作聚类拓扑边界，就必须额外处理 halo、跨 slice 同 key、slice radius 等特例。

因此，本方案只把 slice 用于：

- 重建 T0 内统一时间；
- 输入合法性检查；
- 统计、日志和故障定位。

复合键生成以后，slice 不再参与聚类关系。

### 2.5 AGX Orin 为共享内存带宽平台

AGX Orin 的 CPU 与 iGPU 共享 SoC DRAM，没有离散 GPU 的 PCIe H2D 路径，但排序、解析、heatmap 和 DAQ 仍会竞争同一内存带宽。

因此算法应满足：

- 只保存 O(N) 级稀疏数据；
- 尽量使用顺序、紧凑的数据遍历；
- 避免反复搬运完整 `ParsedData`；
- 中间阶段不依赖 CPU 参与；
- 在真实 DAQ 并发负载下验证，而不是只测孤立排序吞吐。

---

## 3. 核心算法思想：从 hit 图变成 group 图

### 3.1 时间分格

定义：

```text
W = s + 1

time_bin    = floor(t / W)
time_offset = t mod W
```

这个取值有两个关键性质。

**性质一：同一个 time bin 内，任意两个时间点都满足时间判据。**

同一 bin 的最大时间差为：

```text
W - 1 = s
```

**性质二：任意满足 `|Δt| <= s` 的两个 hit，最多只会落在同一个 bin 或相邻 bin。**

因此，算法永远不需要检查相隔两个及以上 time bin 的对象。

### 3.2 group 定义

把具有相同：

```text
(time_bin, pixel_id)
```

的所有 hit 压成一个 group，其中：

```text
pixel_id = y * detector_width + x
```

一个 group 可以保存以下概念信息：

- 所属 `time_bin`；
- 所属像素 `(x,y)`；
- 包含的 hit 范围和数量；
- 最早时间与最晚时间；
- 最终连通分量标识。

### 3.3 为什么 group 压缩不丢信息

同一 group 内：

- 所有 hit 位于同一像素，空间距离为 0；
- 所有 hit 位于同一宽度为 `s+1` 的 time bin，任意时间差不超过 `s`。

因此 group 内部是一张完全图，所有 hit 必然属于同一个连通分量。

在 `minPts=0` 的纯连通语义下，可以把整个 group 收缩成一个顶点，而不改变原 hit 图的连通分量划分。

这一步是**精确等价变换**，不是近似优化。

### 3.4 group 图

压缩以后：

- 每个 group 是一个顶点；
- 两个 group 之间只在满足精确时空条件时建立边；
- 最终 cluster 是 group 图的连通分量；
- 每个 hit 继承其 group 所属的连通分量。

当大量 hit 落在同一热像素和相近时间内时，group 数 `G` 会远小于 hit 数 `N`，从而显著减少图规模。

---

## 4. 总体数据流

```text
一个 T0 的 ParsedData[N]
        │
        ▼
┌──────────────────────────────────────────────┐
│ L1：有效性校验、坐标归一化、统一时间、键生成 │
└──────────────────────────────────────────────┘
        │  有效 hit 的 (sort_key, src_idx)
        ▼
┌──────────────────────────────────────────────┐
│ L2：按 (time_bin, pixel, time_offset) 全局排序│
└──────────────────────────────────────────────┘
        │  时空字典序 hit 序列
        ▼
┌──────────────────────────────────────────────┐
│ L3：相同 (time_bin,pixel) 做 RLE，形成 group │
│     并建立 active time-bin → group range 目录│
└──────────────────────────────────────────────┘
        │  稀疏 group 图顶点及时间目录
        ▼
┌──────────────────────────────────────────────┐
│ L4：显式枚举有限候选 key，精确查找并做 DSU │
└──────────────────────────────────────────────┘
        │  每个 group 的连通分量 root
        ▼
┌──────────────────────────────────────────────┐
│ L5：group root → dense cluster id → src 顺序 │
└──────────────────────────────────────────────┘
        │
        ▼
cluster_id[原始输入下标]
```

---

## 5. L1：命中归一化与复合键生成

### 5.1 目标

L1 将 DAQ/解析层的 `ParsedData` 转换为聚类算法唯一认可的标准记录。

它负责：

1. 判断 hit 是否有效；
2. 将芯片局部坐标转换为探测器全局坐标；
3. 从 SID、PID、slice 和局部 ToA 等信息重建 T0 内统一时间 `t`；
4. 检查坐标、时间和配置范围；
5. 生成排序键，并保留原始输入下标 `src_idx`。

### 5.2 排序键

排序逻辑顺序为：

```text
time_bin → pixel_id → time_offset
```

即：

```text
sort_key = (time_bin, pixel_id, time_offset)
```

键的物理打包方式属于实现细节；算法只要求这一字典序成立。

### 5.3 为什么 L1 不再输出完整聚类 SoA

旧方案需要先输出 `gx/gy/toa/slice/src_idx`，随后再按 slice 搬运和重排。

新方案中，后续主索引完全由复合键决定，因此 L1 只需产生：

```text
sort_key + src_idx
```

完整 hit 数据仍留在原始输入中，最终通过 `src_idx` 对齐输出。这样可以避免在共享 DRAM 上反复搬运体积更大的 `ParsedData`。

### 5.4 L1 算法不变量

完成 L1 后应满足：

- 每个有效 hit 恰好对应一条有效键值记录；
- `src_idx` 唯一指回原始输入位置；
- 所有键均可无歧义解码出 `time_bin`、`pixel_id` 和 `time_offset`；
- 无效 hit 不参与后续聚类；
- slice 的聚类职责在这里结束。

---

## 6. L2：整个 T0 的全局时空排序

### 6.1 目标

对一个 T0 内的所有有效记录按复合键排序，使得：

1. time bin 按时间递增排列；
2. 同一 time bin 内，pixel 按线性编号递增排列；
3. 同一 `(time_bin,pixel)` 内，hit 按时间偏移递增排列。

### 6.2 排序后的结构意义

排序不是为了依赖“相邻元素就是邻居”，而是为了构造一个可精确查询的稀疏字典。

排序后可以得到：

- 相同 group key 的 hit 必然连续；
- 同一 time bin 的所有 group 必然连续；
- 指定 `(time_bin,pixel)` 是否存在，可以在对应 time-bin 段中进行精确查找；
- group 的最早和最晚时间可以由其连续区间端点得到。

### 6.3 为什么采用全局排序，而不是 slice 分段排序

全局排序直接使用算法真正需要的时间量化 `time_bin`，因此不再需要：

- slice counting sort；
- slice offsets；
- 跨 slice halo；
- slice radius；
- 同一 group key 被 slice 切成两段后的特判。

这减少了一层人为时间边界，也降低了正确性验证难度。

### 6.4 CUB 的角色

算法只要求一个正确的全局 radix sort。工程实现可使用 CUB，但 CUB 是实现选择，不是算法语义的一部分。

在 AGX Orin 上，是否采用特定 CUB 版本应通过目标 JetPack/CUDA 环境的资格测试决定；即使未来替换排序实现，L1–L5 的算法结构也不需要改变。

### 6.5 L2 算法不变量

完成 L2 后应满足：

- 输出是输入有效记录的一个置换，不增不减；
- 复合键全局非降序；
- 任意相同 `(time_bin,pixel)` 的 hit 构成唯一连续区间；
- 不依赖原始输入顺序；
- 不把排序后的固定位置距离当作空间邻接依据。

---

## 7. L3：group 压缩与稀疏 time-bin 目录

### 7.1 目标

L3 将排序后的 hit 序列转换为 group 序列，并为每个实际存在的 time bin 建立目录。

### 7.2 group RLE

对排序序列中的：

```text
group_key = (time_bin, pixel_id)
```

做游程编码。每个连续游程生成一个 group。

概念输出为：

```text
group[g] = {
    time_bin,
    pixel_id,
    hit_begin,
    hit_end,
    min_time,
    max_time,
    count
}
```

同时，每个排序后 hit 知道自己属于哪个 group。

### 7.3 active time-bin 目录

T0 内并不是每个 time bin 都有命中，因此不建立覆盖全部时间范围的 dense 数组，而只记录实际出现的 time bin：

```text
active_bin[k] → group 范围 [begin, end)
```

目录的用途是：

- 快速定位当前 group 所属 time bin 的 group 范围；
- 判断数值上的 `time_bin+1` 是否实际存在；
- 将邻居查找限制在一个较小的有序 group 段内。

需要特别注意：

> 目录中的“下一个 active bin”不一定等于数值上的 `time_bin+1`。

若中间 time bin 为空，则两个 active bin 不能跨空洞建立时间边。

### 7.4 L3 算法不变量

完成 L3 后应满足：

- 每个有效 hit 恰好属于一个 group；
- 每个 group 对应唯一 `(time_bin,pixel)`；
- group 按 `(time_bin,pixel)` 严格递增排列；
- group 内 hit 在时间上有序；
- 每个 active time bin 对应一个连续且不重叠的 group 范围；
- 所有 group 范围的并集恰好覆盖全部 group。

---

## 8. L4：固定邻域 group 图与连通域合并

### 8.1 目标

L4 不再比较 hit 对，而是在 group 图上建立必要且充分的边，然后求连通分量。

### 8.2 空间候选

对一个像素 `(x,y)`，空间半径为 `d` 时，候选位置为：

```text
(x+dx, y+dy),  dx,dy ∈ [-d,+d]
```

每个候选都必须先在二维坐标上检查：

```text
0 <= x+dx < width
0 <= y+dy < height
```

然后才能编码为线性 `pixel_id`。

这一步是算法正确性要求，不只是 debug 检查；否则第 0 列向左会错误绕到上一行最后一列。

### 8.3 时间候选

由 `W=s+1` 的性质，group A 只可能连接：

1. 与 A 位于同一 time bin 的空间邻居 group；
2. 位于数值上下一相邻 time bin 的空间邻居 group。

为避免每条无向边被重复处理，算法只检查：

- 当前 time bin 中字典序“正向”的一半空间邻居；
- 数值上的下一个 time bin 中全部空间邻居，包括同一像素。

这样已经覆盖所有无向边，不需要再检查前一个 time bin。

候选 key 数量只由 `d` 决定：

```text
当前 bin：((2d+1)^2 - 1) / 2
下一 bin：(2d+1)^2
```

因此：

```text
d=1：4 + 9  = 13 个候选 key
d=2：12 + 25 = 37 个候选 key
```

候选数量与当前 slice 或 group 内的 hit 数无关。

### 8.4 精确 group 查询

对每个候选 `(target_time_bin,target_pixel)`：

1. 确认目标 time bin 数值上确实是当前 bin 或当前 bin+1；
2. 通过 active time-bin 目录找到目标 group 段；
3. 在该有序段中精确查找完整 group key；
4. 只有 key 完全相等时，才认为该候选 group 存在。

这里不能用：

- 排序后扫描固定窗口；
- Morton 编码的数值接近性；
- 只比较相邻若干元素。

因为排序位置接近不等于二维空间邻接，反之空间邻居也不保证落在固定长度的排序窗口内。

### 8.5 同一 time bin 的边

若两个 group：

- 位于同一 time bin；
- 像素满足空间半径 `d`；

则它们必然相连。

原因是同一 bin 内所有时间差都不超过 `s`。因此不需要再比较组内每个 hit 的时间。

### 8.6 相邻 time bin 的边

设 A 位于较早 bin，B 位于下一 bin。

两个 group 之间存在至少一条合法 hit 边，当且仅当：

```text
B.min_time - A.max_time <= s
```

这是充要条件：

- 左侧是两个 group 之间可能取得的最小时间差；
- 若它不超过 `s`，至少有一对 hit 可直接相连；
- 若它大于 `s`，任何 hit 对都不可能满足时间判据。

一旦存在一条跨 group 边，由于 A、B 各自内部已经连通，整个 A 和 B 可以直接合并，无需枚举两个 group 的笛卡尔积。

### 8.7 并查集的角色

所有合法 group 边交给并查集处理。并查集只负责求 group 图的连通分量，不参与邻居发现。

建议采用单调的 union-by-min 语义：

- 每次把较大 root 挂到较小 root；
- parent 值只向更小编号变化；
- 最终每个分量的 root 为其最小 group 编号。

这带来：

- parent 图不会形成环；
- 不存在 ABA 式来回变化；
- 相同输入的最终 root 和 cluster id 可保持确定性；
- 并发执行顺序不会改变集合划分。

### 8.8 L4 算法不变量

完成 L4 后应满足：

- 每个 group 的 parent 最终指向本连通分量的唯一 root；
- 同一分量内所有 group root 相同；
- 不同分量 root 不同；
- 所有建立的边都满足原始时空判据；
- 原始 hit 图中的所有合法边都被 group 图覆盖；
- 不存在像素行边界 wrap；
- 不存在跨空 time bin 的误合并；
- 不存在 hit×hit 的全局或桶内全扫。

---

## 9. L5：从 group 连通分量回到 hit 输出

### 9.1 目标

L5 把 group 图的结果还原成调用方需要的 hit 成员归属。

映射链为：

```text
排序后 hit
    → 所属 group
    → group root
    → 稠密 cluster id
    → 原始 src_idx
```

### 9.2 稠密 cluster id

并查集 root 是 group 编号，不一定从 0 连续。L5 将所有 root 按 group 顺序重新编号为：

```text
0, 1, 2, ..., cluster_count-1
```

由于 group 已按时空键排序，且并查集采用 union-by-min，cluster id 可以定义为按每个 cluster 最小 group key 的顺序排列，从而获得稳定、可复现的编号。

### 9.3 原始顺序输出

对每个有效 hit：

```text
cluster_id[src_idx] = dense_id(group_root)
```

因此下游可以直接把 `cluster_id[i]` 与原始 `ParsedData[i]` 配对，不需要首版再复制和重排完整 hit。

### 9.4 可选 grouped output

若 Kafka、ring 或后续算法明确要求同簇连续，可在 `cluster_id` 已得到后增加独立输出阶段：

```text
(cluster_id, src_idx) 排序
    → 同簇索引连续
    → 生成 cluster_offsets
    → 按需复制完整 ParsedData
```

这一阶段不属于聚类正确性的必要部分，也不应阻塞首版 membership-only 输出。

### 9.5 L5 算法不变量

- 每个有效 hit 恰好有一个合法 cluster id；
- 无效 hit 保持 invalid id；
- cluster id 稠密无洞；
- cluster 数等于 group 图的连通分量数；
- 输出顺序与输入顺序的对应关系不丢失。

---

## 10. 正确性说明

### 10.1 group 内压缩保持连通性

同一 group 内任意 hit 对都满足空间和时间条件，因此 group 内所有 hit 原本就在同一连通分量。把它们收缩为一个顶点不会合并原本不相连的分量，也不会拆开已有分量。

### 10.2 所有合法 hit 边都不会漏掉

任意一条合法 hit 边 `(u,v)`：

- 若 u、v 属于同一 group，已由 group 压缩覆盖；
- 若属于不同 group，则它们的像素一定在枚举的空间邻域内；
- `|Δt|<=s` 保证它们位于同一 time bin 或数值相邻 time bin；
- 同 bin 边由正向空间枚举覆盖一次；
- 跨 bin 边由较早 group 查询下一 bin 覆盖一次；
- 精确 key 查询会找到目标 group。

所以原 hit 图中的每条边都在 group 图中得到等价表示。

### 10.3 不会建立错误边

算法只在以下情况下合并 group：

- 候选二维坐标在探测器范围内；
- 目标 group key 精确存在；
- 空间距离满足 `d`；
- 同 bin 自动满足时间条件，或相邻 bin 的最小组间时间差不超过 `s`。

因此 group 图中的每条边都对应原 hit 图中至少一条真实合法边。

### 10.4 连通分量等价

由“所有合法边均被保留”和“没有增加错误边”可得：

> group 图的连通分量与原 hit 图的连通分量一一对应。

L5 只是把 group 分量标号回写到各 hit，不改变集合划分。

---

## 11. 复杂度与规模行为

设：

- `N`：有效 hit 数；
- `G`：group 数，`G <= N`；
- `B`：实际出现的 active time-bin 数；
- `C(d)`：每个 group 的固定候选 key 数。

### 11.1 时间复杂度

| 阶段 | 复杂度特征 |
|---|---|
| L1 键生成 | `O(N)` |
| L2 radix sort | 固定位宽下按若干 radix pass 线性扫描 N，工程上近似 `O(N)` |
| L3 group RLE 与目录 | `O(N + G)` |
| L4 候选枚举 | `O(G × C(d))` 次候选查询 |
| L4 精确查询 | 每次在目标 time-bin 的 group 段中查找，典型为 `O(log G_bin)` |
| L4 DSU | `O(E α(G))`，其中 E 为实际找到的 group 边 |
| L5 回写 | `O(N + G)` |

对于固定 `d`：

```text
C(1)=13
C(2)=37
```

因此算法规模由 N 和 G 线性主导，不再出现每个热桶的 `N_bucket²`。

### 11.2 空间复杂度

排序记录、group、目录、并查集和输出均随真实数据量增长：

```text
O(N + G + B)
```

由于 `G<=N`、`B<=G`，总体为 O(N)。不存在与完整 XYT 空间体积成比例的 dense 数组。

### 11.3 热点场景

假设一个时间局部区域有 5000 hit：

- 若全部位于同一像素和同一 time bin：`5000 hit → 1 group`，group 间无需比较；
- 若形成 5000 个不同 group，`d=1` 时也只需枚举约 `5000×13=65000` 个候选 key，而不是约 1250 万个无向 hit 对；
- 若空间上形成高密度连通块，边数量会增加，但仍由固定空间邻域限制，不会退化成任意点对全连。

---

## 12. 为什么不选择其他主方案

| 方案 | 不作为主路径的原因 |
|---|---|
| dense XYT 占据网格 | 数据极稀疏，内存和带宽主要浪费在空位置；每 T0 还需清理或版本化 |
| hit 级全对全比较 | 热桶直接退化为 `O(N²)` |
| 一个 block 处理一个 slice | 算法容量被 shared memory 和单 block 并行度限制，5k+ 热桶不可控 |
| slice counting sort + halo | slice 与 `s+1` time bin 不对齐，引入跨 slice 特例和双重时间量化 |
| Morton 编码后扫描固定窗口 | Morton 数值接近不等价于邻接；空间邻居也不保证落在固定窗口内 |
| 全局哈希表 | 可以实现，但排序后字典已经提供确定、紧凑、可验证的稀疏索引；哈希会引入容量、冲突和探测链问题 |
| 标签传播多轮迭代 | 需要未知轮数收敛，长链延迟不稳定；并查集更直接地表达连通分量 |
| 小桶/大桶两套算法 | 增加双实现和边界行为；首版统一走 group 图路径更容易验证和维护 |

---

## 13. AGX Orin 上的算法适配原则

本节只给出算法级原则，不规定具体 CUDA 内存 API。

### 13.1 CPU/GPU 边界与内部工作集分离

- DAQ 输入和最终输出可能需要 CPU/GPU 共同访问；
- 排序键、group、目录、parent 等中间数据只服务 GPU 算法；
- 中间工作集应保持紧凑，避免完整 `ParsedData` 在各阶段重复搬运。

### 13.2 共享物理内存不等于无需所有权管理

CPU 与 iGPU 虽共享 SoC DRAM，但输入被 GPU 使用时，CPU 不应同时修改；GPU 完成输出后，CPU 或下游才能读取。正确性仍依赖明确的生产者—消费者顺序。

### 13.3 性能主要看共享带宽和并发干扰

L2 全局排序是最明显的带宽阶段。评估必须同时包含：

- DAQ 接收；
- eventBuilder/parse；
- heatmap；
- 聚类；
- 输出消费者。

孤立排序很快不代表端到端能稳定满足 40ms 周期。

### 13.4 算法结构与排序库解耦

排序可由 CUB 实现，也可以未来替换。只要维持全局复合键字典序，L3–L5 的算法语义不变。

---

## 14. 抗噪扩展：DBSCAN 语义

首版 `minPts=0` 只解决精确连通。背景噪声可能形成细桥，把两个真实簇连接起来时，可在二期增加 DBSCAN 风格语义。

### 14.1 核心点必须按 hit 判定

虽然同一 group 内 hit 的像素和 time bin 相同，但它们的具体时间 offset 不同，时间邻域中的命中数量可能不同。

因此核心点判定必须是 per-hit，而不能简单用 group 的总 count 替代。

### 14.2 正确的连通规则

抗噪模式应采用：

1. 只有 core–core 边进入并查集，形成核心簇；
2. border hit 可以归属一个相邻核心簇；
3. border hit 不参与把两个核心簇继续 union；
4. 无相邻核心的非核心 hit 视为噪声或单独保留。

不能采用“边的一端是核心就 union”这一规则，否则一个 border 点仍可能把两个核心簇错误串联。

### 14.3 与首版关系

抗噪扩展可以复用：

- 全局复合键排序；
- group 和 time-bin 稀疏索引；
- 邻居 key 的精确查询机制。

但它会改变 group 压缩后直接 DSU 的语义，因此应作为单独阶段开发和验证，不应在首版纯连通路径中半实现。

---

## 15. 与当前旧主路径的关系

| 层 | 当前旧方案 | 本方案 |
|---|---|---|
| L1 | parse/filter 后输出 `gx/gy/toa/slice/src_idx` SoA | 校验、统一时间，直接输出复合键与 `src_idx` |
| L2 | 按 slice count/prefix/scatter | 整个 T0 全局复合键排序 |
| L3 | 每个 slice 内 hit 级 cell-list/DSU | group RLE + active time-bin 目录 |
| L4 | 相邻 slice halo union | 固定邻域 group 图 + 全局 DSU |
| L5 | 默认重排完整 `ParsedData` + offsets | 默认原始顺序 `cluster_id[]` |

因此这不是单独替换旧 L3 的“大桶优化”，而是 L1–L5 主路径重构。

可以复用的主要是：

- `parse64bit` 及有效 hit 判据；
- 坐标偏移和统一配置；
- CPU golden 的聚类语义；
- 测试数据生成器；
- union-by-min 的思想；
- stream、event、ring 和输入输出所有权经验。

不应继续扩展的旧主路径包括：

```text
slice counting sort
一 block 一 slice 的 hit DSU
跨 slice halo merge
slice_radius 与 slice 边界 group 特判
```

---

## 16. 算法级伪代码

```text
输入：一个 T0 内的 ParsedData[0..N-1]
输出：cluster_id[0..N-1]

1. records = 空
2. 对每个输入 hit i：
       若无效：cluster_id[i] = INVALID，跳过
       重建全局坐标 x,y 和 T0 内时间 t
       time_bin    = t / (s+1)
       time_offset = t % (s+1)
       pixel_id    = y*width + x
       records 加入 ((time_bin,pixel_id,time_offset), src=i)

3. 按 (time_bin,pixel_id,time_offset) 排序 records

4. 对相同 (time_bin,pixel_id) 做 RLE，生成 groups
   并建立 active time-bin 到 group 范围的目录

5. 初始化每个 group 为独立集合

6. 对每个 group A：
       枚举当前 time_bin 的正向空间邻居 key
       若目标 group 存在：union(A, target)

       若数值上的 time_bin+1 存在：
           枚举下一 bin 的全部空间邻居 key
           若目标 group B 存在，且 B.min_time-A.max_time <= s：
               union(A, B)

7. 压平并查集，得到每个 group 的 root

8. 按 root 顺序生成稠密 cluster id

9. 对每个排序后 hit：
       g   = hit 所属 group
       cid = dense_id(root(g))
       cluster_id[src] = cid
```

---

## 17. 设计验收标准

算法设计完成并进入实现前，应确认以下约束已经冻结：

### 17.1 语义

- `d` 的空间度量确认为 Chebyshev 距离；
- `s` 的单位及边界为 `<=s`；
- T0 内统一时间重建公式唯一；
- 首版是否明确禁止跨 T0 聚类；
- invalid hit 的输出语义明确。

### 17.2 正确性

- group 压缩仅用于 `minPts=0` 纯连通主路径；
- time bin 宽固定为 `s+1`；
- 像素候选先做二维边界检查；
- 只把数值上的相邻 time bin 视为候选；
- 跨 bin 使用最小组间时间差判据；
- 不使用排序固定窗口或 Morton 近邻假设。

### 17.3 规模

- 中间结构总量为 O(N)；
- 不存在一个 slice 必须进入一个 block 的约束；
- 不存在 hit×hit 的桶内全扫；
- `d=1` 时每 group 的候选 key 数有固定上限 13。

### 17.4 输出与集成

- 默认输出为原始顺序 `cluster_id[]`；
- `cluster_id` 与原始输入 ring 槽位的生命周期关系明确；
- grouped output 被定义为可选后处理，而不是首版聚类必经步骤。

### 17.5 平台

- 排序实现已在目标 AGX Orin 软件栈上资格验证；
- 性能测试包含真实 DAQ、解析、heatmap 和输出并发；
- 不能只以孤立 microbenchmark 作为 40ms 周期结论。

---

## 18. 一句话总结

> **先把整个 T0 的 hit 按真实聚类时间和像素建立全局有序稀疏字典，再把同一 `(time_bin,pixel)` 的完全连通 hit 无损压成 group；每个 group 只精确查询同 bin 和下一 bin 的有限空间邻居，最后在 group 图上求连通分量并映射回原始 hit。**

这个结构从算法上保证：

- 不依赖 slice 边界；
- 不依赖输入顺序；
- 不依赖单 block 容量；
- 不扫描固定排序窗口；
- 不建立 dense XYT 网格；
- 不发生热桶 `O(N²)`；
- 对 `minPts=0` 的原始时空连通聚类保持精确等价。
