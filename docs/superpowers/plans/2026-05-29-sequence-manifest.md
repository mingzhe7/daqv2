# 序列清单（manifest）单一来源 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 用一份共享 `manifest.json` 作为 IOC 与 GUI 的序列单一来源，消除两边对应漂移；并把序列定义文件迁出源码目录到 `iocBoot/iocmonitorDAQ/sequences/`。

**Architecture:** IOC 把序列/配置数据的解析基准 `getConfigBasePath()` 重指到新文件夹，`rosMonitor::init` 改为按 `manifest.json` 加载文件，再用现成的 `getCommandList()` 与清单声明做启动自校验（失配告警但不阻塞）。GUI 读同一份清单填下拉，显示 `name`、下发 `path`，读不到则兜底手输。校验逻辑抽成纯函数单测，解析逻辑靠 IOC 冒烟验证。

**Tech Stack:** C++17 + EPICS Makefile + RapidJSON（IOC）；Python 3 + PyQt5 + pytest/pytest-qt（GUI）。

---

## 执行前置条件与版本控制说明（务必先读）

1. **IOC 仓库有非本任务的未提交改动**：`asynROS_monitor_TPX4` 当前（分支 `feature/udpclient`）已修改 `monitorROSApp/src/ConfigParser.cpp`、`rbcpConfig.cpp`、`rbcpConfig.h`、`rosMonitor.cpp`。本计划还要再改 `rosMonitor.cpp`，会与既有改动混在同一文件。**开始前请先由用户提交或 `git stash` 这些改动**，否则各任务的 `git commit` 无法只提交本任务的内容（环境不支持 `git add -p` 交互式分块暂存）。Task 0 为此设门禁。
2. **GUI 不在任何可用 git 仓库内**：`gui/` 位于工作区顶层 `/home/egcs/scratch0/work/zhangmz/`，该处 `.git` 为空目录、非有效仓库。**GUI 相关任务（Task 4/5/6）的改动无法提交**，验证一律以 `pytest` 通过为准；如需版本管理，由用户另行决定是否在工作区 `git init`。
3. 路径约定：IOC 文件路径相对 `asynROS_monitor_TPX4/` 仓库根；GUI 文件路径相对工作区顶层（`gui/...`）。
4. 所有新增/修改文件用 UTF-8 无 BOM；注释与日志用简体中文。

---

## 文件结构（创建/修改一览）

**IOC（`asynROS_monitor_TPX4/` 仓库内）**
- 新建：`iocBoot/iocmonitorDAQ/sequences/`（文件夹）
- 新建：`iocBoot/iocmonitorDAQ/sequences/manifest.json`（清单，单一来源）
- 迁移：`monitorROSApp/src/*.json`（配置数据）→ `iocBoot/iocmonitorDAQ/sequences/`
- 新建：`monitorROSApp/src/manifestValidation.h` / `.cpp`（纯校验逻辑，可单测）
- 新建：`monitorROSApp/src/test_manifest_validation.cpp`（裸 g++ 单测）
- 修改：`monitorROSApp/src/rosMonitor.cpp`（重指 base path；`init` 改清单驱动 + 自校验；新增 `loadSequencesFromManifest`）
- 修改：`monitorROSApp/src/rosMonitor.h`（声明 `loadSequencesFromManifest`）
- 修改：`monitorROSApp/src/Makefile`（加入 `manifestValidation.cpp`）

**GUI（工作区顶层，无 git）**
- 新建：`gui/sequence_manifest.py`（读清单，纯逻辑）
- 新建：`gui/test_sequence_manifest.py`（pytest）
- 修改：`gui/tpx4_gui_main.py`（下拉用清单填充、显示 name/下发 path、兜底）
- 修改：`gui/tpx4gui.json`（新增 `sequence_manifest` 绝对路径键）
- 新建：`gui/test_manifest_consistency.py`（pytest：清单 path 与定义文件内容静态一致性）

---

## Task 0：执行前置门禁（清理 IOC 工作树）

**Files:** 无（仅检查工作树状态）

- [ ] **Step 1: 确认 IOC 仓库工作树是否干净**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
git status --short
```
Expected: 输出为空（干净）。

- [ ] **Step 2: 若非空则停下，请用户处理**

若 Step 1 列出 `ConfigParser.cpp`/`rbcpConfig.*`/`rosMonitor.cpp` 等改动：暂停执行，请用户先 `git commit` 或 `git stash` 这些改动，再继续。**不要**替用户提交他人的 WIP。

---

## Task 1：建文件夹、迁移配置 JSON、重指 base path

**Files:**
- Create: `iocBoot/iocmonitorDAQ/sequences/`
- Modify（git mv）: `monitorROSApp/src/*.json` → `iocBoot/iocmonitorDAQ/sequences/`
- Modify: `monitorROSApp/src/rosMonitor.cpp:48-50`

- [ ] **Step 1: 核对迁移清单（排除走其它解析器的文件）**

确认 `pv_config.json`、`pv_mapping.json` 走 `getSrcFilePath()`（`ioc_registrar_new.cpp:343-344`），`rbcp.json` 由 `rbcpConfig_old.cpp` 相对引用且 boot 目录已有副本——这三者**不迁移**。

Run（列出全部 json，确认无遗漏的其它引用）:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
ls monitorROSApp/src/*.json
grep -rn "getSrcFilePath\|getConfigFilePath\|getConfigBasePath" monitorROSApp/src/*.cpp | grep -v build
```
Expected: 仅 `getConfigFilePath`/`getConfigBasePath` 解析的文件需迁移；`pv_config.json`/`pv_mapping.json` 由 `getSrcFilePath` 解析（留原地）。

- [ ] **Step 2: 建文件夹并 git mv 迁移配置数据文件**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
mkdir -p iocBoot/iocmonitorDAQ/sequences
for f in CLK dataDriver map pixConfig pulse reg regmap regnet regset regsfp \
         regT0length regT0time Testpulse_100 Testpulse TpNum TPX4_pixConfigTop \
         TPX_Init TPX-Read; do
  git mv "monitorROSApp/src/$f.json" "iocBoot/iocmonitorDAQ/sequences/$f.json"
done
ls iocBoot/iocmonitorDAQ/sequences/
ls monitorROSApp/src/*.json
```
Expected: 上述文件出现在 `sequences/` 下；`monitorROSApp/src/` 仅剩 `pv_config.json`、`pv_mapping.json`。（若 `map.json` 经 Step 1 确认走其它解析器，则从循环中移除它。）

- [ ] **Step 3: 重指 `getConfigBasePath()` 到新文件夹**

修改 `monitorROSApp/src/rosMonitor.cpp:48-50`：

```cpp
std::string getConfigBasePath() {
    static const std::string base = joinPath(joinPath(joinPath(getTopPath(), "iocBoot"), "iocmonitorDAQ"), "sequences");
    return base;
}
```

- [ ] **Step 4: 编译 IOC，确认仍可构建**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
make 2>&1 | tail -20
```
Expected: 构建成功（`make` 无 error）。若失败且错误来自 `rosMonitor.cpp` 以外的既有 WIP，回到 Task 0。

- [ ] **Step 5: 启动冒烟——旧加载逻辑应能在新目录找到文件**

此时 `init()` 仍是硬编码加载，但经 `getConfigFilePath` → 新 base 解析，文件已在新目录。

Run（在一个终端启动 IOC，另一个发 INIT；或用现成脚本）:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ
TOP=/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4 ./start_debug.sh 2>&1 | grep -i "Loading configuration\|Failed to open\|error" | head -20
```
Expected: 出现 `Loading configuration for device: Device1`（来自 `configManager::loadConfigFile`），无 `Failed to open config file`。

- [ ] **Step 6: 提交**

```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
git add monitorROSApp/src/rosMonitor.cpp iocBoot/iocmonitorDAQ/sequences/
git status --short
git commit -m "refactor(monitor): 序列配置文件迁出源码目录至 iocBoot/iocmonitorDAQ/sequences/

getConfigBasePath 重指新目录；启动加载/运行时 loadConfig/File= 三条路径
随之迁移。pv_config/pv_mapping(getSrcFilePath) 与 rbcp.json 留原地。"
```
Expected: 仅提交 `rosMonitor.cpp` 与 `sequences/` 下文件。

---

## Task 2：抽出纯校验逻辑 `checkManifest`（C++，TDD）

**Files:**
- Create: `monitorROSApp/src/manifestValidation.h`
- Create: `monitorROSApp/src/manifestValidation.cpp`
- Test: `monitorROSApp/src/test_manifest_validation.cpp`

- [ ] **Step 1: 写失败测试**

`monitorROSApp/src/test_manifest_validation.cpp`：

```cpp
// 序列清单校验纯逻辑单测（裸 g++ 编译，不依赖 EPICS / rapidjson）
#include "manifestValidation.h"
#include <cassert>
#include <iostream>

using namespace seqmanifest;

int main() {
    // 场景一：2 条有效、1 条失配、1 条孤儿
    std::vector<std::string> declared = {
        "Device1.TPX-1111.Init", "Device1.CLK.Init", "Device1.Reg.WRONG"};
    std::vector<std::string> actual = {
        "Device1.TPX-1111.Init", "Device1.CLK.Init", "Device1.Reg.Init"};
    ManifestCheck r = checkManifest(declared, actual);
    assert(r.valid.size() == 2);
    assert(r.missing.size() == 1 && r.missing[0] == "Device1.Reg.WRONG");
    assert(r.orphan.size() == 1 && r.orphan[0] == "Device1.Reg.Init");

    // 场景二：完全一致
    ManifestCheck r2 = checkManifest({"A", "B"}, {"A", "B"});
    assert(r2.valid.size() == 2 && r2.missing.empty() && r2.orphan.empty());

    // 场景三：空清单 -> 全部为孤儿
    ManifestCheck r3 = checkManifest({}, {"A"});
    assert(r3.valid.empty() && r3.missing.empty() && r3.orphan.size() == 1);

    std::cout << "所有 manifestValidation 测试通过" << std::endl;
    return 0;
}
```

- [ ] **Step 2: 运行测试，确认编译失败（头/实现尚不存在）**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/monitorROSApp/src
g++ -std=c++17 test_manifest_validation.cpp manifestValidation.cpp -o /tmp/test_mv
```
Expected: 失败，`manifestValidation.h: No such file` 或链接错误。

- [ ] **Step 3: 写头文件**

`monitorROSApp/src/manifestValidation.h`：

```cpp
#ifndef MANIFEST_VALIDATION_H
#define MANIFEST_VALIDATION_H

#include <string>
#include <vector>

namespace seqmanifest {

// 清单声明的命令路径 与 IOC 内存真实命令列表 的比对结果。
struct ManifestCheck {
    std::vector<std::string> valid;    // 清单声明且内存中真实存在
    std::vector<std::string> missing;  // 清单声明但内存中缺失（失配）
    std::vector<std::string> orphan;   // 内存中存在但清单未声明
};

// 比对：declared 为清单 path 集合，actual 为 getCommandList() 输出。
ManifestCheck checkManifest(const std::vector<std::string>& declared,
                            const std::vector<std::string>& actual);

}  // namespace seqmanifest

#endif  // MANIFEST_VALIDATION_H
```

- [ ] **Step 4: 写最小实现**

`monitorROSApp/src/manifestValidation.cpp`：

```cpp
#include "manifestValidation.h"

#include <set>

namespace seqmanifest {

ManifestCheck checkManifest(const std::vector<std::string>& declared,
                            const std::vector<std::string>& actual) {
    ManifestCheck result;
    std::set<std::string> actualSet(actual.begin(), actual.end());
    std::set<std::string> declaredSet(declared.begin(), declared.end());

    for (const auto& d : declared) {
        if (actualSet.count(d)) {
            result.valid.push_back(d);
        } else {
            result.missing.push_back(d);
        }
    }
    for (const auto& a : actual) {
        if (!declaredSet.count(a)) {
            result.orphan.push_back(a);
        }
    }
    return result;
}

}  // namespace seqmanifest
```

- [ ] **Step 5: 运行测试，确认通过**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/monitorROSApp/src
g++ -std=c++17 test_manifest_validation.cpp manifestValidation.cpp -o /tmp/test_mv && /tmp/test_mv
```
Expected: 输出 `所有 manifestValidation 测试通过`，退出码 0。

- [ ] **Step 6: 提交**

```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
git add monitorROSApp/src/manifestValidation.h monitorROSApp/src/manifestValidation.cpp monitorROSApp/src/test_manifest_validation.cpp
git commit -m "feat(monitor): 新增序列清单校验纯逻辑 checkManifest + 单测"
```

---

## Task 3：`rosMonitor::init` 改为清单驱动加载 + 启动自校验

**Files:**
- Create: `iocBoot/iocmonitorDAQ/sequences/manifest.json`
- Modify: `monitorROSApp/src/rosMonitor.h:78`（加方法声明）
- Modify: `monitorROSApp/src/rosMonitor.cpp`（加 include、`loadSequencesFromManifest`、替换 init 加载段）
- Modify: `monitorROSApp/src/Makefile:146` 后（加入 `manifestValidation.cpp`）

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

- [ ] **Step 2: 在 Makefile 加入 `manifestValidation.cpp`**

`monitorROSApp/src/Makefile`，在第 146 行 `monitorROS_SRCS += ConfigParser.cpp` 之后新增一行：

```makefile
monitorROS_SRCS += manifestValidation.cpp
```

- [ ] **Step 3: 在 `rosMonitor.h` 声明方法**

`monitorROSApp/src/rosMonitor.h`，在第 78 行 `void fetchAndUpdateGuiCommands();` 之后新增：

```cpp
        void loadSequencesFromManifest();
```

- [ ] **Step 4: 在 `rosMonitor.cpp` 顶部加 include**

在 `rosMonitor.cpp` 已有 include 区追加（若已存在则跳过对应行）：

```cpp
#include "rapidjson/document.h"
#include "manifestValidation.h"
#include <fstream>
#include <sstream>
```

- [ ] **Step 5: 新增 `loadSequencesFromManifest` 实现**

在 `rosMonitor.cpp` 中（建议紧接 `fetchAndUpdateGuiCommands` 实现之后）新增：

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

    // 3) 启动自校验：清单声明 vs 内存真实命令
    std::vector<std::string> actual = pConfig->getCommandList(device);
    seqmanifest::ManifestCheck check = seqmanifest::checkManifest(declared, actual);

    std::cout << "[manifest] 清单 " << declared.size()
              << " 条，有效 " << check.valid.size()
              << " 条，失配 " << check.missing.size()
              << " 条，孤儿 " << check.orphan.size() << " 条" << std::endl;
    for (const auto& m : check.missing) {
        std::cerr << "[manifest][ERROR] 声明但未加载成功(失配): " << m << std::endl;
    }
    for (const auto& o : check.orphan) {
        std::cout << "[manifest][INFO] 内存有但清单未声明(孤儿): " << o << std::endl;
    }
}
```

- [ ] **Step 6: 替换 `init()` 中的硬编码加载段**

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

- [ ] **Step 7: 编译**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
make 2>&1 | tail -20
```
Expected: 构建成功。若 `rapidjson/document.h` 找不到，确认 `manifestValidation.cpp` 已在 SRCS、且 `rosMonitor.cpp` 与 `configManager.cpp` 使用相同 include 形式（`#include "rapidjson/document.h"`）。

- [ ] **Step 8: 启动冒烟——校验摘要应打印、9 条有效、0 失配**

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4/iocBoot/iocmonitorDAQ
TOP=/home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4 ./start_debug.sh 2>&1 | grep "\[manifest\]" | head -20
```
Expected: 出现 `[manifest] 清单 9 条，有效 9 条，失配 0 条，孤儿 ? 条`；无 `[manifest][ERROR]`。

- [ ] **Step 9: 负向冒烟——故意写错一条 path，确认告警且不崩**

临时把 manifest 中某条 `path` 改成错的（如 `Device1.Reg.WRONG`），重启 IOC，确认打印 `[manifest][ERROR] ... 失配: Device1.Reg.WRONG` 且 IOC 正常启动；随后**改回正确值**。

- [ ] **Step 10: 提交**

```bash
cd /home/egcs/scratch0/work/zhangmz/asynROS_monitor_TPX4
git add monitorROSApp/src/rosMonitor.cpp monitorROSApp/src/rosMonitor.h monitorROSApp/src/Makefile iocBoot/iocmonitorDAQ/sequences/manifest.json
git commit -m "feat(monitor): init 改为按 manifest 加载序列 + getCommandList 启动自校验

清单驱动加载替换硬编码文件名；失配仅告警不阻塞启动；移除废弃的
fetchAndUpdateGuiCommands 调用。"
```

---

## Task 4：GUI 清单读取模块 `sequence_manifest.py`（Python，TDD）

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

## Task 5：GUI 下拉接线——清单填充、显示 name/下发 path、兜底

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
def test_combo_population_shows_name_carries_path(tmp_path, qtbot, monkeypatch):
    """下拉应显示 name，itemData 携带 path；手输文本原样下发。"""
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
    # 选中项 -> 取 itemData 作为下发 path
    combo.setCurrentIndex(1)
    assert combo.itemData(combo.currentIndex()) == "Device1.CLK.Init"
```

Run:
```bash
cd /home/egcs/scratch0/work/zhangmz/gui
QT_QPA_PLATFORM=offscreen python -m pytest test_sequence_manifest.py::test_combo_population_shows_name_carries_path -v
```
Expected: 通过（此用例只验证 Qt 行为与清单读取的组合，不依赖被改的主窗口）。若 `qtbot` 缺失，确认 `pytest-qt` 已装（`requirements.txt` 已含）。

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

## Task 6：静态一致性测试（清单 path ⟺ 定义文件内容）

**Files:**
- Test: `gui/test_manifest_consistency.py`

> 该测试无需运行 IOC：直接解析清单引用的定义文件，按 IOC 同款规则（`Device1.<cata>.<动作>`）推导命令路径，与清单声明的 `path` 比对——等价于 IOC `getCommandList` 自校验的离线版。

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

GUI 三个测试文件（`test_sequence_manifest.py`、`test_manifest_consistency.py`）与改动的 `tpx4_gui_main.py`、`tpx4gui.json`、`sequence_manifest.py` 因 `gui/` 无可用仓库无法提交；如用户需要版本管理，请在工作区 `git init` 后统一纳入。IOC 侧改动已随 Task 1/2/3 提交至 `asynROS_monitor_TPX4`。

---

## 自检对照（Self-Review）

- **Spec 第 3 节 schema** → Task 3 Step 1 的 `manifest.json` 完全一致。
- **Spec 第 4 节 迁移 + 路径解析（重指 getConfigBasePath）** → Task 1。
- **Spec 第 5 节 IOC 清单驱动加载 + getCommandList 自校验 + 失配告警不阻塞** → Task 2（校验逻辑）+ Task 3（加载/校验/摘要/负向冒烟）。
- **Spec 第 6 节 GUI 读清单填下拉、显示 name/下发 path、兜底不回退硬编码** → Task 4（读取）+ Task 5（接线/兜底）。
- **Spec 第 8 节 测试计划（IOC 失配/缺文件、GUI 下拉、一致性）** → Task 2 Step1、Task 3 Step8-9、Task 5 Step2、Task 6。
- **Spec 第 9 节 不复活 fetchAndUpdateGuiCommands** → Task 3 Step6 移除其调用。
- **Spec 第 10 节 name 唯一性** → 未单独成任务；为保持范围聚焦，列为后续增强（IOC 校验可加重名检测），不阻塞本计划。
- **类型/命名一致性**：C++ `seqmanifest::checkManifest` / `ManifestCheck{valid,missing,orphan}` 在 Task 2 与 Task 3 一致；Python `load_sequence_manifest` 返回 `[{'name','path'}]` 在 Task 4/5 一致。
