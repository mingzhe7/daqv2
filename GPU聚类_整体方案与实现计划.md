# GPU 像素聚类:整体方案与分步实现计划

> 日期:2026-06-08
> 修订:2026-06-10——集成位置改为串行接入(dataPacker 之后、eventBuild 之前,聚类自己 parse),见 §2;算法部分(L1-L5)不变
> 适用代码:GitHub `mingzhe7/daqv2` 分支 `feature/udpclient`(本地 CSNS2 副本为旧版,勿据其改动)
> 目标读者:实现者(含未来的自己)

---

## 第一部分 · 整体方案

### 1. 目标与输出契约

**目标**:在 GPU 上对 Timepix4 像素命中做实时聚类,把 XYT 相近的命中聚成簇,每个 T0(约 40ms)跑一次,节奏与 heatmap 一致。

**聚类判据**(全部可配置):
- 空间:`Col/Row` 上 **8 邻接连通**(含对角线,d=1;预留 d≤2 桥接死像素)。
- 时间:同簇像素 **`ToA` 接近**,`|ΔToA| ≤ s`(`ToA` 是到达时间;`ToT` 是能量,不参与时间判据)。

**输出**:只要**成员归属**,不要质心。形态为——
- 一个**按簇重排**的有效命中数组(元素仍是 `ParsedData`,或精简后的命中结构);
- 一个**簇分界 offset 数组**(`cluster_offsets[k]` = 第 k 簇在数组中的起始下标),同簇命中连续。
- 等价地,也可给每个命中附一个 `cluster_id` 字段。两种形态二选一或都给。

**非目标**:不算质心、不算能量谱、不做跨 T0 的簇跟踪。

---

### 2. 集成点与数据流

**(2026-06-10 修订)** 聚类**串行接入**在 dataPacker 之后、eventBuild 之前,作为 DataDispatcher 流水线中 eventBuild 的上游;parse 工作前移到聚类模块(与 eventBuilder 共用 parse device 函数),eventBuild 改造为读聚类输出的新 ring:

```
dataPacker → cudaRing1D(raw bytes) → PixelCluster(本模块: parse + L1~L5)
           → 新ring(按簇分组的 ParsedData[] + 簇偏移表) → eventBuild(改读新 ring)
           → targetRing(ParsedData) → heatmap / Kafka / EPICS
```

- **输入**:raw bar(来自 `cudaRing1D` 的原始字节,与现 eventBuild 同源);聚类 kernel 自己做 64-bit 解析,复用 `eventBuilder_kernel.cu` 的 parse device 函数,parse 全程只做一次。
- **执行**:在传入的 `cudaStream_t` 上异步跑,统一内存,无显式 H2D 拷贝(与 `cudaRing`/`DirectHistogram` 一致)。
- **输出**:新 ring 的 `bar.data` = 按 cluster_id 重排的 `ParsedData[]`,`bar.aux` = `[NC, offset_0, ..., offset_NC]`(CSR 偏移表),`bar.mark` 备用。
- **eventBuild 改造**:从"读 raw + parse"改为"读新 ring 的已解析、已分簇数据",原 parse 阶段移除;改造放在 Step 7 集成阶段。
- **编译**:单独 `libpixelCluster.so`(每个 `.cu` 编一个 `.so`,沿用现有 Makefile 风格)。

---

### 3. 架构总览

四层(第 4 层抗噪可选,默认关):

| 层 | 名称 | 做什么 | 解决什么 |
|---|---|---|---|
| L1 | **过滤 + 提取** | 滤掉无效/Pileup 命中,抽出聚类要用的字段成紧凑 SoA | 少算、防假簇 |
| L2 | **粗排序(计数排序)** | 按 slice/时间桶把命中分桶,桶间时间有序 | 修复乱序、免哈希、可流式、O(N) |
| L3 | **桶内空间聚类** | 每个 slice 桶(+halo)内,8 邻接 + `\|ΔToA\|≤s` 并查集合并 | 真正的聚类 |
| L4 | **跨桶边界合并** | 相邻 slice 边界上的簇接缝 | 跨 slice 的簇不被切断 |
| L5 | **输出** | 按 cluster_id 重排,生成分界 offset | 交付形态 |
| (L0) | **抗噪(可选)** | DBSCAN 核心点判据:非核心点不向外传播标签 | 断噪声桥、防哑铃/超大簇 |

**为什么是这个形状**(对照早期 dense 3D + 哈希表方案):
- **不用 dense 3D 占据网格**:数据极稀疏,dense 会重新引入 GB 级浪费和差缓存。
- **不用哈希表**:时间键小、连续、单调,直接数组分桶(计数排序)即可,无哈希函数、无探测链 —— 与 `DirectHistogram` 甩掉哈希表同理。
- **计数排序 O(N) 两遍**:无论每 T0 是几百万还是上亿命中都线性缩放,抹平"规模决定架构"的岔路。

---

### 4. 各层详细设计

#### L1 · 解析 + 过滤 + 提取(SoA)

**(2026-06-10 修订)** 输入是 raw bar,L1 先做 64-bit 解析(复用 `eventBuilder_kernel.cu` 的 parse device 函数),再做有效性判定(沿用现有判据:Pileup、`EoC` 越界、全零)。同时把聚类要用的字段抽成 **SoA**,避免后续反复搬 80 字节的整个 `ParsedData`:

```cpp
struct ClusterInputSoA {
    int*      gx;      // 全局列 = Col + CHIP_OFFSET_COL[TPX4_ID]
    int*      gy;      // 全局行 = Row + CHIP_OFFSET_ROW[TPX4_ID]
    uint16_t* toa;     // 时间(符合判据用)
    int32_t*  slice;   // 时间桶号(见 L2;来自包头 SID/PID 重建的全局时间)
    int32_t*  src_idx; // 指回原始 ParsedData 下标(输出时取回完整命中)
};
```

- 多芯片坐标偏移沿用 `CHIP_OFFSET_*` 的 `__constant__` 方案。
- `src_idx` 让排序/聚类只搬 int,最后凭它取回完整 `ParsedData` 输出(解析后的完整 `ParsedData[]` 在 L1 落到本模块的中间缓冲,供 L5 取回)。

#### L2 · 粗排序:计数排序按 slice 分桶

**桶键 = slice 号**。slice 号从包头(`SID`/`PID`)重建的全局时间得到,范围 ~8000、小且连续,**直接当数组下标,不碰 16-bit `ToA` 回绕**。

三趟计数排序(无动态分配、零溢出):
1. **计数**:`atomicAdd(&count[slice], 1)`,用 `__match_any_sync` 同桶 warp 合并压原子(同 `DirectHistogram` 套路)。
2. **前缀和**:对 `count[]` 做 exclusive scan → `offset[]`(8000 元素,单 block 扫描即可)。
3. **散射**:`slot = atomicAdd(&cursor[slice], 1)`,写到 `sorted[offset[slice] + slot]`。

产出:命中按 slice 分组、组间时间有序、内存恰好 N。乱序命中被归到正确 slice 桶;跨桶的少量乱序由 L4 的 halo 兜。

> 备选:若某 T0 的 slice 数远超 8000 或想免前缀和,可改用"内存池 + chunk 链表"(每 slice 一串 chunk,填满再要)。但桶数小的情况下计数排序更简单更快,作为默认。

#### L3 · 桶内空间聚类(并查集)

**映射:一个 CUDA block 处理一个 slice 桶**(时间窄 → 一个桶只覆盖很少 slice → 命中收拢在一起)。这正是早期"block 窗口"设想的正确版本——窗口现在按时间切,不再按固定 256 hit 跨几十 slice。

block 内流程:
1. 把本桶命中载入 shared memory。
2. 建**局部空间索引**:按 `(gy/cell, gx/cell)`(cell=d)桶内二次排序,得到 cell-list;命中少时也可直接 block 内 bitonic 排序按 `POS`。
3. **并查集合并**:每个命中查自己 cell 的 8 邻接 cell,对 `|ΔToA|≤s` 且空间相邻的命中做 `union`。
   - `label[i]` 初始 = 全局唯一命中 index(保证跨 block/跨桶不撞号)。
   - 用 Stava-Beneš / Komura 风格的 `atomicMin` union + 路径压缩(单调 → 无 ABA;原子量 ∝ 跨 cell 边数,不会原子风暴)。
   - 去重:只与"更大 index"方向的邻居 union,避免对称重复。

> 大桶 fallback:单个 slice 命中超出一个 block + shared memory 容量时,拆给多 block 或退回全局内存并查集。计划阶段实现并测。

#### L4 · 跨桶边界合并

簇可能跨 slice 边界(`|ΔToA|≤s` 落在两个相邻桶)。做法:
- 每个 slice 桶处理时,带入相邻桶边界 `s` 时间内的命中作 **halo**,在接缝处按同一 union 规则合并。
- 因为 L2 已让 slice 时间有序,halo 就是数组里相邻的一小段,代价小。

#### L5 · 输出

- 并查集收敛后,每命中 `find` 到 root = `cluster_id`。
- 按 `cluster_id` 排序(或哈希紧凑)→ 同簇连续;生成 `cluster_offsets[]` 分界。
- 凭 `src_idx` 取回完整 `ParsedData` 写出。无效命中默认丢弃(可配置保留为"未聚类"段)。

#### L0 · 抗噪(可选,默认关)

背底噪声明显时启用 **DBSCAN 核心点判据**:
- 命中的 d 邻域(+`|ΔToA|≤s`)内命中数 ≥ `minPts` 才算**核心点**;
- 只有核心点能**向外传播/扩张簇**;非核心点可被并入邻近核心(边界点),但不串联两个核团 → **噪声桥被断开**。
- 不删点、不用长宽比(长宽比会误杀长径迹;密度判据不会,因径迹沿途稠密)。
- `minPts=0` 即退化为纯连通(关抗噪)。

---

### 5. 关键数据结构

| 结构 | 用途 | 量级 |
|---|---|---|
| `ClusterInputSoA` | L1 提取的紧凑输入 | N_valid 命中 |
| `count[] / offset[] / cursor[]` | L2 计数排序 | ~8000 桶 |
| `sorted[]`(SoA 重排后) | L2 产出 | N_valid |
| `label[]` | L3 并查集 parent | N_valid |
| `cluster_offsets[]` | L5 簇分界 | 簇数 |

全部 O(N_valid) 或 O(桶数),**无 GB 级 dense 网格**。

---

### 6. 参数化配置(沿用 `__constant__` + 从 config 同步)

| 参数 | 含义 | 默认 | 备注 |
|---|---|---|---|
| `d` | 空间连通半径(像素) | 1(8 邻接) | 可设 2 桥接死像素 |
| `s` | 时间符合窗口(ToA tick) | 待实测 | 同中子像素 ToA 散布决定 |
| `slice_width` | 时间桶宽 | 1 slice | 影响桶数与 halo |
| `minPts` | 抗噪核心点阈值 | 0(关) | >0 启用 DBSCAN 抗噪 |
| `cell` | 空间索引格边 | = d | cell-list 用 |

仿 `syncDirectHistogramDims()` 写一个 `syncClusterParams()` 把上述同步到 GPU `__constant__`。

---

### 7. 复用现有代码与风格对齐

| 复用 | 来源 | 用法 |
|---|---|---|
| 有效性过滤 | heatmap `valid_flags` | L1 直接用 |
| warp-merge 原子 | `DirectHistogram.cu:89-99` `__match_any_sync`+leader | L2 计数、L3 union 压原子 |
| `__constant__` 配置同步 | `syncDirectHistogramDims` | L6 参数同步 |
| 多芯片坐标偏移 | `CHIP_OFFSET_*` | L1 全局坐标 |
| 流式缓冲 | `cudaRing` | 输出给 Kafka/下游 |
| 256 线程/block、grid-stride | eventBuilder/DirectHistogram | 全模块 |

风格:统一内存、手写 kernel、UTF-8 中文注释、`.cu`→`.so`。

---

### 8. 平台与依赖

- **平台**:Jetson Orin(sm_87),统一内存(`cudaMallocManaged`)。
- **依赖**:**默认不引入 cub/thrust**(与现有代码一致),计数排序/前缀和/桶内排序手写。
  - 例外预案:若 L5 的全局按簇排序成为瓶颈且 N 很大,再评估引入 `cub::DeviceRadixSort`(随 CUDA 自带,header-only),届时单独论证。

---

## 第二部分 · 分步实现计划

原则:**渐进式,每步可编译、可验证、可回滚**。每步都先有 CPU 参考实现(golden)做对拍,GPU 结果与 CPU 逐簇比对。

### Step 0 · 骨架 + CPU golden + 测试数据
- **产出**:`ParsedData`→聚类的 CPU 串行参考实现(任意可读版并查集);合成测试数据生成器(可控簇数/簇大小/噪声率/乱序度)。
- **验证**:CPU golden 在合成数据上给出正确分簇(肉眼+断言)。
- **意义**:后续所有 GPU 步骤的正确性标尺。

### Step 1 · L1 解析 + 过滤 + SoA 提取(GPU)
- **产出**:`extractClusterInputKernel`,输入 raw bar,复用 eventBuilder 的 parse device 函数,输出完整 `ParsedData[]` 中间缓冲 + `ClusterInputSoA` + N_valid。
- **验证**:GPU 解析+提取的有效命中集合 == CPU 参考实现(同一 raw 输入)的过滤结果;解析结果与现 eventBuild 输出逐字段一致。

### Step 2 · L2 计数排序按 slice(GPU)
- **产出**:计数/前缀和/散射三 kernel。
- **验证**:输出按 slice 非降序;每桶命中集合与输入一致(排序是置换,不增不减);乱序输入也能正确归桶。

### Step 3 · L3 桶内并查集聚类(GPU,单桶)
- **产出**:`clusterWithinBucketKernel`(一 block 一桶,shared memory cell-list + 并查集),先不做 halo。
- **验证**:对"簇不跨 slice 边界"的合成数据,GPU 分簇 == CPU golden。

### Step 4 · L4 跨桶边界合并(GPU)
- **产出**:halo 携带 + 接缝 union。
- **验证**:对"簇故意跨 slice 边界"的数据,GPU == CPU;关掉 halo 能复现切断错误(反向验证 halo 生效)。

### Step 5 · L5 按簇输出 + 分界(GPU)
- **产出**:`cluster_id` 重排 + `cluster_offsets[]`;凭 `src_idx` 取回 `ParsedData`。
- **验证**:输出数组同簇连续;offset 边界正确;总命中数守恒。

### Step 6 · L0 抗噪(可选)
- **产出**:核心点判定 + 非核心不传播;`minPts` 开关。
- **验证**:构造"两真簇 + 一串噪声桥",`minPts=0` 时被粘成一个(哑铃),`minPts>0` 时分开且径迹不被误杀。

### Step 7 · 集成 + 性能
- **产出**:接入 DataDispatcher 流水线(聚类串在 eventBuild 之前,新 ring 承载分簇输出),eventBuild 改造为读新 ring(原 parse 阶段移除),`syncClusterParams` 配置入口,`.so` + Makefile。
- **验证**:端到端真实/仿真数据跑通(heatmap/Kafka 输出与改造前一致);用 Nsight 量测各 kernel 实际耗时,确认一个 T0 在 40ms 预算内,并与下一包接收/解析重叠。**性能以实测为准,不预设数字。**

---

## 第三部分 · 风险与待定

| 项 | 状态 | 处理 |
|---|---|---|
| `s` 的具体 tick 值 | 待实测 | 参数化,默认值上线后调 |
| 单 slice 命中过多(超 block 容量) | 待测 | Step 3 实现大桶 fallback |
| slice 号从包头重建的精确公式 | 需对照真实数据 | Step 2 用真实包验证 |
| 全局按簇排序在超大 N 下的开销 | 待测 | 必要时评估引入 cub |
| `ToA` 回绕与 slice 边界量化 | 已规避(用 slice 号分桶) | Step 2 验证边界命中 |

---

### 一句话回顾架构演进

> 早期想法(dense 3D 网格 + 哈希表 + 扫雷计数 + DSU)→ 收敛为:**计数排序按时间粗分桶(替哈希表)→ 桶内 8 邻接并查集(替扫雷)→ 按簇输出**,稀疏、O(N)、贴合 Orin 与现有 `DirectHistogram` 风格。
