# 序列清单（manifest）单一来源 + 序列文件迁出源码目录 — 设计文档

- 日期：2026-05-29
- 范围：`asynROS_monitor_TPX4`（IOC）与 `gui`（PyQt GUI）
- 目标：
  1. 用一份共享 JSON 清单消除 IOC 序列与 GUI 下拉序列的对应漂移；
  2. 把序列定义文件从源码目录 `monitorROSApp/src/` 迁出，集中存放到 IOC 启动目录下的独立文件夹。

## 1. 背景与问题

GUI 有「下发序列」操作，IOC 加载对应的序列定义。当前两边各自维护列表，极易不对应。存在**三处会各自漂移、互不感知**的来源：

1. **IOC 实际加载哪些序列** —— `monitorROSApp/src/rosMonitor.cpp:930-940` 硬编码 11 行 `loadConfigFile(...)`，写死文件名。
2. **IOC 内存里真实存在的命令** —— `neutronROSApp/src/configManager.cpp:1382` 的 `getCommandList("Device1")` 遍历配置树生成 `Device1.<cata>.<action>` 真实命令路径。该函数可直接复用。
3. **GUI 下拉显示的序列** —— `gui/tpx4_gui_main.py:540-550` 与 `559-569` **另外硬编码** 9 个序列路径。

补充事实：

- IOC 原有「命令列表推送给 GUI」的链路（`rosMonitor.cpp:1017` 的 `fetchAndUpdateGuiCommands`）已被掏空，只剩注释 `// GUI stripped: skip command list update`，是旧 ImGui GUI 遗留，PyQt 版从未接入。本设计**不**复活它（见第 9 节）。
- 序列定义文件结构规整：**1 文件 = 1 序列**，形如 `{ "cata": "<分类>", "<动作>": { "index0": ... } }`，对应命令路径 `Device1.<cata>.<action>`，映射 1:1。
- `regmap.json`（约 29MB）是寄存器映射**参考数据**：要加载进内存供打包命令用，但不是下拉里的「序列」。`getCommandList` 已显式跳过 `registersMap`。
- `monitorROSApp/src/` 里还散落未被加载的序列类文件（`pulse.json`、`regsfp.json`、`regT0length.json`、`Testpulse_100.json` 等），是潜在漂移源，也不该留在源码目录。

## 2. 已确认的设计决策

| 项 | 决策 |
| --- | --- |
| 部署拓扑 | IOC 与 GUI 同机 / 同文件系统，可读同一份文件 |
| 清单角色 | 驱动两边 + IOC 启动自校验（清单为唯一索引） |
| 校验失配处理 | 告警但继续启动（跳过坏条目，用有效条目正常起） |
| 存放位置 | **新建 `iocBoot/iocmonitorDAQ/sequences/` 文件夹**，清单与序列定义文件均放此，迁出 `monitorROSApp/src/` |

## 3. 清单文件 schema

文件：`asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ/sequences/manifest.json`
（文件夹名 `sequences/`、清单名 `manifest.json` 均可按喜好改，不影响设计。）

```json
{
  "device": "Device1",
  "sequences": [
    { "name": "TPX4 初始化", "path": "Device1.TPX-1111.Init",      "file": "TPX_Init.json" },
    { "name": "时钟初始化",   "path": "Device1.CLK.Init",           "file": "CLK.json" },
    { "name": "寄存器初始化", "path": "Device1.Reg.Init",           "file": "reg.json" },
    { "name": "数据驱动",     "path": "Device1.TPX-1111.Driver",    "file": "dataDriver.json" },
    { "name": "测试脉冲",     "path": "Device1.TPX-1111.Pulse",     "file": "Testpulse.json" },
    { "name": "像素配置",     "path": "Device1.TPX-1111.PixConfig", "file": "pixConfig.json" },
    { "name": "网络初始化",   "path": "Device1.Reg.NetInit",        "file": "regnet.json" },
    { "name": "SFP 配置",     "path": "Device1.Reg.SFP",            "file": "regset.json" },
    { "name": "T0 时间",      "path": "Device1.Reg.T0Time",         "file": "regT0time.json" }
  ],
  "reference_files": ["regmap.json"]
}
```

字段：

- `device`：设备前缀（当前 `Device1`），用于校验 `path` 前缀。
- `sequences[]`：出现在 GUI 下拉、且 IOC 会加载并校验的序列。
  - `name`：下拉显示的友好名（**显示 `name`、下发 `path`**）。
  - `path`：实际下发命令，等于 `Device1.<cata>.<action>`，也正是 `getCommandList()` 产出的字符串。
  - `file`：定义该序列的 JSON 文件名（裸文件名，相对新文件夹）。
- `reference_files[]`：IOC 需加载、但**不进下拉**的参考数据（如 `regmap.json`）。

## 4. 文件迁移与路径解析（核心改动）

### 4.1 新文件夹及其内容

新建 `asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ/sequences/`，放入：

- `manifest.json`（本设计新增的清单）
- 9 个序列定义文件：`TPX_Init.json`、`CLK.json`、`reg.json`、`dataDriver.json`、`Testpulse.json`、`pixConfig.json`、`regnet.json`、`regset.json`、`regT0time.json`
- 参考数据：`regmap.json`
- **已决策：全迁走。** 当前散落在 `monitorROSApp/src/`、可被运行时 `loadConfig <名>` 加载的其它序列类文件（如 `pulse.json`、`regsfp.json`、`regT0length.json`、`Testpulse_100.json`、`TpNum.json`、`TPX-Read.json`、`TPX4_pixConfigTop.json` 等）全部迁入新文件夹，源码目录不再残留配置数据。这些文件**不进清单、不进下拉**（如日后需要，编辑 `manifest.json` 加入即可）。

迁移范围 = `monitorROSApp/src/` 下经 `getConfigBasePath()` 解析的全部配置数据 JSON；唯一例外是走 `getSrcFilePath()` 的 `pv_config.json`/`pv_mapping.json` 与相对引用的 `rbcp.json`（留原地）。确切文件清单在实现阶段用 `grep`/`start_search` 全量清点确认。

用 `git mv` 迁移，保留历史。

### 4.2 路径解析（已核实，只有一个基准要改）

- `getConfigBasePath()`（`rosMonitor.cpp:48`，现为 `$TOP/monitorROSApp/src`）是序列/配置数据的**唯一**解析基准，被三处使用：
  - 启动加载（930-940），
  - 运行时 `config=loadConfig <名>`（544），
  - 运行时 `File=<名>`（1048）。
- **改动**：把 `getConfigBasePath()` 重指为 `$TOP/iocBoot/iocmonitorDAQ/sequences`。一处改动，三条路径同时迁移，保持一致。
- **不受影响**：`pv_config.json`、`pv_mapping.json` 走另一个解析器 `getSrcFilePath()`（`ioc_registrar_new.cpp:343`），仍留在 `monitorROSApp/src/`，不动。`rbcp.json` 由 `rbcpConfig_old.cpp` 相对引用且 boot 目录已有副本，不在本次范围。
- 清单本身：IOC 直接用新基准定位 `manifest.json`（与序列文件同目录）。
- GUI：在 `gui/tpx4gui.json` 增加键 `"sequence_manifest"`，值为清单绝对路径（同机，例 `/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ/sequences/manifest.json`）。GUI 只读清单，不解析 `file`。

### 4.3 兼容性

GUI 测试/示例脚本（`gui/quick_test.py`、`command_examples.py`、`test_command_format.py`、`simple_test.py`）发送的是 `loadConfig <裸文件名>` 命令，由 IOC 按 `getConfigBasePath()` 解析。文件迁移 + 基准重指后，这些命令自动指向新文件夹，**无需改动**。

## 5. IOC 改造（`monitorROSApp/src/rosMonitor.cpp`）

1. `getConfigBasePath()`：基准路径改为 `$TOP/iocBoot/iocmonitorDAQ/sequences`。
2. 删除 `930-940` 段硬编码的 11 行 `loadConfigFile(...)`。
3. 新增清单驱动加载（替换上述删除段）：
   - 读取新文件夹下的 `manifest.json`（复用 `configManager`/RapidJSON）。
   - 遍历 `reference_files`：`getConfigFilePath(name)` → `loadConfigFile`。
   - 遍历 `sequences`：对每条 `file` 同样 `getConfigFilePath` → `loadConfigFile`。
   - 单文件加载失败（缺失/解析错误）→ 醒目错误日志，跳过该条，继续。
4. **启动自校验**（全部加载后）：
   - 调 `pConfig->getCommandList(device)` 得真实命令集合 `actual`。
   - 清单每个 `path`：`∉ actual` → 醒目 **ERROR** 日志 + 失配计数；命中 → 记入「有效序列」。
   - `actual` 有、清单无（孤儿序列）→ **INFO** 提醒。
   - 末尾打印摘要：`清单 N 条，有效 M 条，失配 K 条，孤儿 J 条`。
   - **失配不阻塞启动**（决策：告警继续）。
5. 不再调用废弃的 `fetchAndUpdateGuiCommands()`（保持掏空或顺手删除，实现阶段定）。

## 6. GUI 改造（`gui/tpx4_gui_main.py`）

1. 删除 `_get_sequence_candidates()` 内 `540-550` 与 `559-569` 的硬编码序列列表。
2. 改为读同一份清单：
   - 从 `tpx4gui.json` 取 `sequence_manifest` 路径（复用 `gui/config_manager.py:164` 的 JSON 读取）。
   - 解析 `sequences[]`，下拉 `addItems` 显示 `name`，记录 `name → path` 映射。
   - 选中后 `execute_sequence` 用映射取回 `path` 下发（保持 `seq_command=<path>` 协议，`control_communicator.py:357`）。
3. **兜底**：清单缺失/读取失败时，下拉保持可手输（combo 仍 `editable=True`）并给醒目提示，**不再**回退旧硬编码列表（防其再成隐性第三来源）。

## 7. 数据流

```
iocBoot/iocmonitorDAQ/sequences/manifest.json
   ├─> IOC 启动: 按 reference_files + sequences 加载 .json 进内存
   │            → getCommandList() 自校验 → 打印摘要
   └─> GUI 启动: 读 sequences[] 填下拉(显示 name / 记录 name→path)

操作员选「TPX4 初始化」→ 取回 path → seq_command=Device1.TPX-1111.Init → IOC 执行
```

单一来源 = `manifest.json`。增删改序列只动这一处，两边自动一致；IOC 自校验保证「清单声明」与「内存真实加载」对得上，对不上即告警。

## 8. 测试计划（本地 AI 执行，禁用 CI/远程）

- **IOC 单元/冒烟测试**：
  - 含 1 条故意写错 `path` 的清单 → 校验检出失配、计数正确、有效条目正常加载、IOC 不退出。
  - `file` 指向不存在文件 → 该条被跳过并告警，其余正常。
  - 正常清单 → `getCommandList()` 与清单 `path` 集合一致，孤儿/失配为 0。
- **GUI 单元测试**：
  - 给清单 → 下拉项数 / 显示 `name` / 选中后发送 `path` 均正确。
  - 清单缺失 → 走兜底（可手输 + 提示），不抛异常、不回退硬编码。
- **迁移回归**：IOC 启动后逐条执行各序列冒烟一次（或核对 `getCommandList` 输出），确认文件迁移 + 基准重指后命令仍可解析、可执行。
- **一致性测试**（小脚本）：用同一份 `manifest.json`，断言「GUI 显示的 path 集合」⊆「IOC 校验通过的 path 集合」。

## 9. 明确不做（YAGNI / 边界）

- 不复活 `fetchAndUpdateGuiCommands` 的 PV 下发链路（需改 C++、IOC 离线时 GUI 无列表，且不符合「一个文件两边读」）。
- 不迁移 `pv_config.json`/`pv_mapping.json`（属另一解析器 `getSrcFilePath`，且非序列）。
- 不动 `rbcp.json`（由 `rbcpConfig_old.cpp` 相对引用，boot 目录已有副本）。
- 不引入清单热重载（启动一次性加载；运行时换序列沿用现有 `config=loadConfig` 命令）。
- 不实现多设备（当前仅 `Device1`；`device` 字段为未来留口，本期不遍历多设备）。

## 10. 风险与开放问题

- **迁移文件清单需 grep 全量清点**：已决定全迁走，实现阶段用 `grep`/`start_search` 把 `monitorROSApp/src/` 下经 `getConfigBasePath()` 解析的配置 JSON 列全，并确认无别处按旧绝对/相对路径硬引用，逐一 `git mv`。`map.json` 等用途存疑的文件，确认其加载方式后归类（走 `getConfigBasePath` 则迁走，走其它解析器则留）。
- **`name` 唯一性**：下拉以 `name` 显示，重名会混淆。IOC 校验中加「`name`/`path` 重复」检查（告警级）。
- **`$TOP` 解析**：IOC 依赖环境变量 `TOP`（`rosMonitor.cpp:40`）；新基准 `$TOP/iocBoot/iocmonitorDAQ/sequences` 须在部署后真实存在。
- **GUI 清单绝对路径**：同机方案下 `tpx4gui.json` 写绝对路径最稳；若未来 GUI 与 IOC 分机，需改部署/同步或转向 PV 下发（见第 9 节），届时另开设计。
- **构建系统**：序列文件原在 `monitorROSApp/src/`，确认其是否被 EPICS Makefile 当作需安装/拷贝的产物；迁移后若有 install 规则引用旧路径，需同步更新。
