# 序列清单（manifest）单一来源 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 用一份共享 `manifest.json` 作为 IOC 与 GUI 的序列单一来源，消除两边对应漂移；并把序列定义文件迁出源码目录到 `iocBoot/iocmonitorDAQ/sequences/`。

**Architecture:** IOC 把序列/配置数据的解析基准 `getConfigBasePath()` 重指到新文件夹，`rosMonitor::init` 改为按 `manifest.json` 加载文件，再用现成的 `getCommandList()` 与清单声明做启动自校验（失配告警但不阻塞）——校验为一次内联集合比对，不另开文件/函数库。GUI 读同一份清单填下拉，显示 `name`、下发 `path`，读不到则兜底手输。

**Tech Stack:** C++17 + EPICS Makefile + RapidJSON（IOC）；Python 3 + PyQt5 + pytest/pytest-qt（GUI）。

---

## 执行前置条件与版本控制说明（务必先读）

1. **IOC 仓库的 WIP 已由用户提交**：开工前 `asynROS_monitor_TPX4`（分支 `feature/udpclient`）的既有未提交改动已由用户提交（`e4f3fae`），工作树干净。各任务可独立干净提交。环境不支持 `git add -p`，故仍只暂存本任务相关文件。
2. **GUI 不在任何可用 git 仓库内**：`gui/` 位于工作区顶层 `/home/egcs/scratch0/work/zhangmz/`，该处 `.git` 为空目录、非有效仓库。**GUI 相关任务（Task 3/4/5）的改动无法提交**，验证一律以 `pytest` 通过为准。
3. 路径约定：IOC 文件路径相对 `asynROS_monitor_TPX4/` 仓库根；GUI 文件路径相对工作区顶层（`gui/...`）。
4. 所有新增/修改文件用 UTF-8 无 BOM；注释与日志用简体中文。
5. **简单优先**：校验逻辑（声明 vs 实际命令的比对）就是一次集合比对，内联在加载函数里完成，**不**新建 `.h/.cpp`、不抽象成独立库、不写独立 C++ 单测。其端到端正确性由 IOC 构建 + 启动冒烟 + Task 5 的离线一致性测试覆盖。

---

## 文件结构（创建/修改一览）

**IOC（`asynROS_monitor_TPX4/` 仓库内）**
- 新建：`iocBoot/iocmonitorDAQ/sequences/`（文件夹，Task 1 已建并迁入配置文件）
- 新建：`iocBoot/iocmonitorDAQ/sequences/manifest.json`（清单，单一来源）
- 修改：`monitorROSApp/src/rosMonitor.cpp`（Task 1 已重指 base path；本轮：`init` 改清单驱动 + 新增 `loadSequencesFromManifest`，内含内联自校验）
- 修改：`monitorROSApp/src/rosMonitor.h`（声明 `loadSequencesFromManifest`）

**GUI（工作区顶层，无 git）**
- 新建：`gui/sequence_manifest.py`（读清单，纯逻辑）
- 新建：`gui/test_sequence_manifest.py`（pytest）
- 修改：`gui/tpx4_gui_main.py`（下拉用清单填充、显示 name/下发 path、兜底）
- 修改：`gui/tpx4gui.json`（新增 `sequence_manifest` 绝对路径键）
- 新建：`gui/test_manifest_consistency.py`（pytest：清单 path 与定义文件内容静态一致性）

---

## Task 1 ✅（已完成）：建文件夹、迁移配置 JSON、重指 base path

提交 `68562be`。18 个配置 JSON 经 `git mv` 迁入 `iocBoot/iocmonitorDAQ/sequences/`，`pv_config.json`/`pv_mapping.json`/`rbcp.json` 留在 `monitorROSApp/src/`；`getConfigBasePath()` 重指 `$TOP/iocBoot/iocmonitorDAQ/sequences`；`make` 构建通过。规格审查 ✅、质量审查 Approved。

---

## Task 2：`rosMonitor::init` 改为清单驱动加载 + 内联启动自校验

**Files:**
- Create: `iocBoot/iocmonitorDAQ/sequences/manifest.json`
- Modify: `monitorROSApp/src/rosMonitor.h:78`（加方法声明）
- Modify: `monitorROSApp/src/rosMonitor.cpp`（加 include、新增 `loadSequencesFromManifest`、替换 init 加载段）

- [ ] **Step 1: 写清单文件**

`iocBoot/iocmonitorDAQ/sequences/manifest.json`：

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

- [ ] **Step 2: 在 `rosMonitor.h` 声明方法**

`monitorROSApp/src/rosMonitor.h`，在第 78 行 `void fetchAndUpdateGuiCommands();` 之后新增：

```cpp
        void loadSequencesFromManifest();
```

- [ ] **Step 3: 在 `rosMonitor.cpp` 顶部加 include**

在 `rosMonitor.cpp` 已有 include 区追加（若已存在则跳过对应行）：

```cpp
#include "rapidjson/document.h"
#include <fstream>
#include <set>
```
（`rapidjson/document.h` 与 `configManager.cpp`/`CommandHandler.cpp` 同款写法，加进既有 SRCS 的本文件自动继承其 include 路径，无需关心头文件物理位置。）

- [ ] **Step 4: 新增 `loadSequencesFromManifest` 实现**

在 `rosMonitor.cpp` 中（建议紧接 `fetchAndUpdateGuiCommands` 实现之后）新增。校验为内联集合比对，不另设函数：

```cpp
void rosMonitor::loadSequencesFromManifest() {
    const std::string device = "Device1";
    const std::string manifestPath = getConfigFilePath("manifest.json");

    std::ifstream in(manifestPath);
    if (!in.is_open()) {
        std::cerr << "[manifest][ERROR] 无法打开序列清单: " << manifestPath << std::endl;
        return;
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    in.close();

    rapidjson::Document doc;
    doc.Parse(text.c_str());
    if (doc.HasParseError() || !doc.IsObject()) {
        std::cerr << "[manifest][ERROR] 清单解析失败: " << manifestPath << std::endl;
        return;
    }

    // 1) 参考数据：加载进内存但不进下拉
    if (doc.HasMember("reference_files") && doc["reference_files"].IsArray()) {
        for (auto& v : doc["reference_files"].GetArray()) {
            if (!v.IsString()) continue;
            const std::string fname = v.GetString();
            try {
                pConfig->loadConfigFile(getConfigFilePath(fname), device);
            } catch (const std::exception& e) {
                std::cerr << "[manifest][ERROR] 参考文件加载失败 " << fname
                          << ": " << e.what() << std::endl;
            }
        }
    }

    // 2) 序列文件：逐个加载，收集声明的命令路径
    std::vector<std::string> declared;
    if (doc.HasMember("sequences") && doc["sequences"].IsArray()) {
        for (auto& item : doc["sequences"].GetArray()) {
            if (!item.IsObject()) continue;
            if (!item.HasMember("file") || !item["file"].IsString()) continue;
            const std::string fname = item["file"].GetString();
            try {
                pConfig->loadConfigFile(getConfigFilePath(fname), device);
            } catch (const std::exception& e) {
                std::cerr << "[manifest][ERROR] 序列文件加载失败 " << fname
                          << ": " << e.what() << std::endl;
                continue;
            }
            if (item.HasMember("path") && item["path"].IsString()) {
                declared.push_back(item["path"].GetString());
            }
        }
    }

    // 3) 启动自校验：清单声明 vs 内存真实命令（内联比对，不另设函数/文件）
    std::vector<std::string> actual = pConfig->getCommandList(device);
    std::set<std::string> actualSet(actual.begin(), actual.end());
    std::set<std::string> declaredSet(declared.begin(), declared.end());

    int validCnt = 0, missingCnt = 0, orphanCnt = 0;
    for (const auto& d : declared) {
        if (actualSet.count(d)) {
            ++validCnt;
        } else {
            ++missingCnt;
            std::cerr << "[manifest][ERROR] 声明但未加载成功(失配): " << d << std::endl;
        }
    }
    for (const auto& a : actual) {
        if (!declaredSet.count(a)) {
            ++orphanCnt;
            std::cout << "[manifest][INFO] 内存有但清单未声明(孤儿): " << a << std::endl;
        }
    }
    std::cout << "[manifest] 清单 " << declared.size()
              << " 条，有效 " << validCnt
              << " 条，失配 " << missingCnt
              << " 条，孤儿 " << orphanCnt << " 条" << std::endl;
}
```

- [ ] **Step 5: 替换 `init()` 中的硬编码加载段**

`rosMonitor.cpp` `init()` 内，将下面这段（约 928-940 行，含末尾 `fetchAndUpdateGuiCommands();`）：

```cpp
    pConfig->loadConfigFile(getConfigFilePath("TPX_Init.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("regmap.json"), "Device1");

    pConfig->loadConfigFile(getConfigFilePath("CLK.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("reg.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("dataDriver.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("Testpulse.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("pixConfig.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("regnet.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("regset.json"), "Device1");
    pConfig->loadConfigFile(getConfigFilePath("regT0time.json"), "Device1");
    fetchAndUpdateGuiCommands();
```

替换为：

```cpp
    loadSequencesFromManifest();
```

- [ ] **Step 6: 编译**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
make 2>&1 | tail -20
```
Expected: 构建成功。若 `rapidjson/document.h` 找不到，确认 `rosMonitor.cpp` 与 `configManager.cpp` 使用相同 include 形式（`#include "rapidjson/document.h"`）。

- [ ] **Step 7: 启动冒烟（best-effort）——校验摘要应打印、9 条有效、0 失配**

无硬件环境下 `start_debug.sh`/`caput` 可能阻塞；**若无法运行或会挂起，不要卡死**，标 concern 跳过，靠 Task 5 离线一致性测试兜底。可运行时：
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ
TOP=/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4 ./start_debug.sh 2>&1 | grep "\[manifest\]" | head -20
```
Expected: `[manifest] 清单 9 条，有效 9 条，失配 0 条，孤儿 ? 条`；无 `[manifest][ERROR]`。

- [ ] **Step 8: 提交**

```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
git add monitorROSApp/src/rosMonitor.cpp monitorROSApp/src/rosMonitor.h iocBoot/iocmonitorDAQ/sequences/manifest.json
git commit -m "feat(monitor): init 改为按 manifest 加载序列 + 内联启动自校验

清单驱动加载替换硬编码文件名；用 getCommandList 比对清单声明与内存真实
命令，失配仅告警不阻塞启动；移除废弃的 fetchAndUpdateGuiCommands 调用。"
```

---

## Task 3：GUI 清单读取模块 `sequence_manifest.py`（Python，TDD）

**Files:**
- Create: `gui/sequence_manifest.py`
- Test: `gui/test_sequence_manifest.py`

> 版本控制：`gui/` 无可用仓库，本任务不提交，验证以 pytest 通过为准。

- [ ] **Step 1: 写失败测试**

`gui/test_sequence_manifest.py`：

```python
"""序列清单读取模块单测。"""
import json
import pytest
from sequence_manifest import load_sequence_manifest


def test_loads_name_path_pairs(tmp_path):
    p = tmp_path / "manifest.json"
    p.write_text(json.dumps({
        "device": "Device1",
        "sequences": [
            {"name": "TPX4 初始化", "path": "Device1.TPX-1111.Init", "file": "TPX_Init.json"},
            {"name": "时钟初始化", "path": "Device1.CLK.Init", "file": "CLK.json"},
        ],
        "reference_files": ["regmap.json"],
    }, ensure_ascii=False), encoding="utf-8")
    entries = load_sequence_manifest(str(p))
    assert entries == [
        {"name": "TPX4 初始化", "path": "Device1.TPX-1111.Init"},
        {"name": "时钟初始化", "path": "Device1.CLK.Init"},
    ]


def test_skips_malformed_entries(tmp_path):
    p = tmp_path / "manifest.json"
    p.write_text(json.dumps({
        "sequences": [
            {"name": "ok", "path": "Device1.A.B"},
            {"name": "缺path"},
            "字符串条目",
            {"path": "Device1.C.D"},
        ]
    }, ensure_ascii=False), encoding="utf-8")
    entries = load_sequence_manifest(str(p))
    assert entries == [{"name": "ok", "path": "Device1.A.B"}]


def test_missing_file_raises(tmp_path):
    with pytest.raises(FileNotFoundError):
        load_sequence_manifest(str(tmp_path / "nope.json"))
```

- [ ] **Step 2: 运行测试，确认失败**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
python -m pytest test_sequence_manifest.py -v
```
Expected: 失败，`ModuleNotFoundError: No module named 'sequence_manifest'`。

- [ ] **Step 3: 写实现**

`gui/sequence_manifest.py`：

```python
"""序列清单读取：解析 IOC 与 GUI 共享的 manifest.json，供下拉填充使用。

清单结构见 iocBoot/iocmonitorDAQ/sequences/manifest.json：
sequences[] 每条含 name(显示名)、path(下发命令)、file(IOC 用，GUI 忽略)。
"""
import json
from pathlib import Path
from typing import Dict, List


def load_sequence_manifest(manifest_path: str) -> List[Dict[str, str]]:
    """读取清单，返回 [{'name':..., 'path':...}, ...]。

    文件不存在抛 FileNotFoundError，JSON 非法抛 json.JSONDecodeError，
    由调用方决定兜底。缺少 name 或 path 的条目被跳过。
    """
    path = Path(manifest_path)
    if not path.exists():
        raise FileNotFoundError(f"序列清单不存在: {manifest_path}")
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)

    entries: List[Dict[str, str]] = []
    for item in data.get("sequences", []):
        if not isinstance(item, dict):
            continue
        name = item.get("name")
        seq_path = item.get("path")
        if (isinstance(name, str) and name.strip()
                and isinstance(seq_path, str) and seq_path.strip()):
            entries.append({"name": name.strip(), "path": seq_path.strip()})
    return entries
```

- [ ] **Step 4: 运行测试，确认通过**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
python -m pytest test_sequence_manifest.py -v
```
Expected: 3 passed。

---

## Task 4：GUI 下拉接线——清单填充、显示 name/下发 path、兜底

**Files:**
- Modify: `gui/tpx4gui.json`（新增 `sequence_manifest`）
- Modify: `gui/tpx4_gui_main.py`（`_refresh_sequence_controls`、`execute_sequence_from_toolbar`，移除硬编码列表）
- Test: `gui/test_sequence_manifest.py`（追加一个 pytest-qt 用例）

> 版本控制：不提交，验证以 pytest 通过为准。

- [ ] **Step 1: 在 `tpx4gui.json` 顶层加清单路径**

`gui/tpx4gui.json`，在最外层对象内（紧跟 `"mode"` 行后）新增一行：

```json
  "sequence_manifest": "/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ/sequences/manifest.json",
```
（确保是合法 JSON：该行末尾逗号，后面仍有其它键。）

- [ ] **Step 2: 写 pytest-qt 失败测试（下拉按清单填充、name→path）**

在 `gui/test_sequence_manifest.py` 末尾追加：

```python
def test_combo_population_shows_name_carries_path(tmp_path, qtbot):
    """下拉应显示 name，itemData 携带 path。"""
    import json as _json
    from PyQt5.QtWidgets import QComboBox

    manifest = tmp_path / "manifest.json"
    manifest.write_text(_json.dumps({
        "sequences": [
            {"name": "TPX4 初始化", "path": "Device1.TPX-1111.Init", "file": "x.json"},
            {"name": "时钟初始化", "path": "Device1.CLK.Init", "file": "y.json"},
        ]
    }, ensure_ascii=False), encoding="utf-8")

    from sequence_manifest import load_sequence_manifest
    entries = load_sequence_manifest(str(manifest))

    combo = QComboBox()
    qtbot.addWidget(combo)
    combo.setEditable(True)
    for e in entries:
        combo.addItem(e["name"], e["path"])

    assert combo.count() == 2
    assert combo.itemText(0) == "TPX4 初始化"
    assert combo.itemData(0) == "Device1.TPX-1111.Init"
    combo.setCurrentIndex(1)
    assert combo.itemData(combo.currentIndex()) == "Device1.CLK.Init"
```

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
QT_QPA_PLATFORM=offscreen python -m pytest test_sequence_manifest.py::test_combo_population_shows_name_carries_path -v
```
Expected: 通过（验证 Qt 行为与清单读取的组合）。需 `pytest-qt`（`requirements.txt` 已含）。

- [ ] **Step 3: 重写 `_refresh_sequence_controls` 用清单填充 + 兜底**

`gui/tpx4_gui_main.py`，将 `_refresh_sequence_controls`（约 581-596 行）整体替换为：

```python
    def _refresh_sequence_controls(self):
        """用共享清单 manifest.json 填充下拉：显示 name、itemData 存 path。

        读不到清单时清空下拉、保持可手输并提示，不回退硬编码列表。
        """
        if not hasattr(self, 'sequence_combo'):
            return
        current = self.sequence_combo.currentText().strip()
        cfg = self.current_config if isinstance(self.current_config, dict) else {}
        manifest_path = cfg.get('sequence_manifest')

        entries = []
        if manifest_path:
            try:
                from sequence_manifest import load_sequence_manifest
                entries = load_sequence_manifest(str(manifest_path))
            except Exception as e:
                logger.warning(f"序列清单读取失败，转为手动输入: {e}")

        self.sequence_combo.blockSignals(True)
        self.sequence_combo.clear()
        for entry in entries:
            self.sequence_combo.addItem(entry['name'], entry['path'])
        if not entries:
            self.sequence_combo.lineEdit().setPlaceholderText('序列清单未加载，请手动输入命令路径')
        if current:
            self.sequence_combo.setEditText(current)
        self.sequence_combo.blockSignals(False)
```

- [ ] **Step 4: 重写 `execute_sequence_from_toolbar` 取 path 而非显示名**

`gui/tpx4_gui_main.py`，将 `execute_sequence_from_toolbar`（约 662-664 行）替换为：

```python
    def execute_sequence_from_toolbar(self):
        if not hasattr(self, 'sequence_combo'):
            return
        combo = self.sequence_combo
        idx = combo.currentIndex()
        text = combo.currentText().strip()
        # 选中清单项时用其 itemData(=path)；手输或文本与项不符时按文本下发
        if idx >= 0 and combo.itemText(idx) == text and combo.itemData(idx):
            seq = str(combo.itemData(idx)).strip()
        else:
            seq = text
        self.execute_sequence(seq)
```

- [ ] **Step 5: 移除 `_get_sequence_candidates` 的硬编码列表**

`gui/tpx4_gui_main.py`：`_refresh_sequence_controls` 不再调用 `_get_sequence_candidates`。先确认无其它调用方：

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
grep -rn "_get_sequence_candidates" .
```
Expected: 仅定义处（与已删除的旧调用）。若无其它调用方，删除整个 `_get_sequence_candidates` 方法（约 513-579 行）；若存在其它调用方，改为返回 `[e['path'] for e in load_sequence_manifest(...)]` 并去除 540-550、559-569 的硬编码块。

- [ ] **Step 6: 运行 GUI 相关测试**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
QT_QPA_PLATFORM=offscreen python -m pytest test_sequence_manifest.py -v
python -c "import ast; ast.parse(open('tpx4_gui_main.py', encoding='utf-8').read()); print('语法 OK')"
```
Expected: 全部 pytest 通过；`语法 OK`。

---

## Task 5：静态一致性测试（清单 path ⟺ 定义文件内容）

**Files:**
- Test: `gui/test_manifest_consistency.py`

> 该测试无需运行 IOC：直接解析清单引用的定义文件，按 IOC 同款规则（`Device1.<cata>.<动作>`）推导命令路径，与清单声明的 `path` 比对——等价于 IOC 启动自校验的离线版，也是放弃 C++ 单测后对校验语义的主要覆盖。

- [ ] **Step 1: 写测试**

`gui/test_manifest_consistency.py`：

```python
"""离线一致性校验：清单每条 path 必须与其 file 内容推导出的命令路径一致。

推导规则与 IOC getCommandList 一致：Device.<cata>.<动作>，
其中 file JSON 形如 {"cata": "<cata>", "<动作>": {...}}。
"""
import json
from pathlib import Path

MANIFEST = Path(
    "/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/"
    "iocBoot/iocmonitorDAQ/sequences/manifest.json"
)


def _derive_path(device, file_json_path):
    data = json.loads(Path(file_json_path).read_text(encoding="utf-8"))
    cata = data["cata"]
    actions = [k for k in data.keys() if k != "cata"]
    assert len(actions) == 1, f"{file_json_path} 应恰好含 1 个动作，实得 {actions}"
    return f"{device}.{cata}.{actions[0]}"


def test_manifest_paths_match_file_contents():
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    device = manifest.get("device", "Device1")
    base = MANIFEST.parent
    mismatches = []
    for entry in manifest["sequences"]:
        derived = _derive_path(device, base / entry["file"])
        if derived != entry["path"]:
            mismatches.append((entry["file"], entry["path"], derived))
    assert not mismatches, f"清单 path 与文件内容不一致: {mismatches}"
```

- [ ] **Step 2: 运行测试，确认通过**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
python -m pytest test_manifest_consistency.py -v
```
Expected: 1 passed（9 条全部一致）。

- [ ] **Step 3: 收尾说明**

GUI 三个测试/改动文件因 `gui/` 无可用仓库无法提交；如用户需要版本管理，请在工作区 `git init` 后统一纳入。IOC 侧改动已随 Task 1/2 提交至 `asynROS_monitor_TPX4`。

---

## 自检对照（Self-Review）

- **Spec 第 3 节 schema** → Task 2 Step 1 的 `manifest.json` 完全一致。
- **Spec 第 4 节 迁移 + 重指 getConfigBasePath** → Task 1（已完成）。
- **Spec 第 5 节 IOC 清单驱动加载 + getCommandList 自校验 + 失配告警不阻塞** → Task 2（加载 + 内联比对 + 摘要 + 负向行为）。校验为内联集合比对，不再单开文件/单测（简单优先）。
- **Spec 第 6 节 GUI 读清单填下拉、显示 name/下发 path、兜底不回退硬编码** → Task 3（读取）+ Task 4（接线/兜底）。
- **Spec 第 8 节 测试计划** → Task 2 Step7（IOC 冒烟）、Task 3（GUI 读取）、Task 4 Step2（下拉）、Task 5（离线一致性，覆盖校验语义）。
- **Spec 第 9 节 不复活 fetchAndUpdateGuiCommands** → Task 2 Step5 移除其调用。
- **Spec 第 10 节 name 唯一性** → 列为后续增强，不阻塞本计划。
- **命名一致性**：C++ 仅一个 `loadSequencesFromManifest` 方法（无额外类型/函数）；Python `load_sequence_manifest` 返回 `[{'name','path'}]` 在 Task 3/4 一致。
