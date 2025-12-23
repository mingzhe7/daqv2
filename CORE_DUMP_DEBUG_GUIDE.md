# Core Dump 调试完整指南

## 📝 概述

本指南说明如何配置编译选项和系统环境，以便在程序发生段错误时生成 core dump 文件，并使用 GDB 进行调试。

---

## 1️⃣ 编译配置（已完成）

### 已添加的编译选项

在 `monitorROSApp/src/Makefile` 中已添加以下调试选项：

#### C++ 编译选项：
```makefile
USR_CXXFLAGS += -std=c++17 -g3 -O0 -fPIC -pthread -rdynamic -fno-omit-frame-pointer
```

**选项说明：**
- `-g3`: 生成最详细的调试信息（包括宏定义）
- `-O0`: 关闭优化，确保调试时代码行号准确
- `-rdynamic`: 导出所有符号，便于动态库调试
- `-fno-omit-frame-pointer`: 保留栈帧指针，提供完整的函数调用栈

#### CUDA 编译选项：
```makefile
nvcc -g -G -Xcompiler -fPIC -shared ...
```

**选项说明：**
- `-g`: 生成主机代码的调试信息
- `-G`: 生成设备代码的调试信息（GPU 调试）

### 重新编译程序

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean
make
```

---

## 2️⃣ 系统配置：启用 Core Dump

### 方法 A：临时配置（当前 shell 会话）

```bash
# 允许生成无限大小的 core dump 文件
ulimit -c unlimited

# 验证配置
ulimit -c
# 应该输出: unlimited
```

### 方法 B：永久配置（推荐）

#### 1. 编辑 `/etc/security/limits.conf`

```bash
sudo nano /etc/security/limits.conf
```

在文件末尾添加：
```
*    soft    core    unlimited
*    hard    core    unlimited
```

#### 2. 配置 core dump 文件位置和命名

```bash
# 查看当前配置
cat /proc/sys/kernel/core_pattern

# 设置 core dump 文件命名格式（临时）
sudo sysctl -w kernel.core_pattern=/tmp/core-%e-%p-%t

# 永久配置：编辑 /etc/sysctl.conf
sudo nano /etc/sysctl.conf
```

在 `/etc/sysctl.conf` 中添加：
```
kernel.core_pattern = /tmp/core-%e-%p-%t
kernel.core_uses_pid = 1
```

**命名格式说明：**
- `%e`: 程序名
- `%p`: 进程 ID (PID)
- `%t`: 时间戳
- 示例：`/tmp/core-monitorROS-12345-1699123456`

#### 3. 应用配置

```bash
# 重新加载配置
sudo sysctl -p

# 重新登录或在当前 shell 中执行
ulimit -c unlimited
```

---

## 3️⃣ 运行程序并触发 Core Dump

### 正常运行程序

**方法 1：使用便捷启动脚本（推荐）**

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

这个脚本会自动检查和配置 core dump 设置，然后启动 IOC。

**方法 2：手动启动**

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ

# 确认 ulimit 配置
ulimit -c

# 运行 IOC
../../bin/linux-aarch64/monitorROS st.cmd
```

### 程序崩溃时

如果程序发生段错误（Segmentation fault），会自动生成 core dump 文件：

```
Segmentation fault (core dumped)
```

查找 core dump 文件：
```bash
ls -lht /tmp/core-* | head -5
# 或者在当前目录查找
ls -lht core* | head -5
```

---

## 4️⃣ 使用 GDB 分析 Core Dump

### 基本分析

```bash
# 启动 GDB 分析
gdb /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/bin/linux-aarch64/monitorROS /tmp/core-monitorROS-12345-1699123456

# 或者使用相对路径
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
gdb ./bin/linux-aarch64/monitorROS /tmp/core-*
```

### GDB 常用调试命令

进入 GDB 后：

```gdb
# 1. 查看崩溃位置
(gdb) bt
# 或更详细的回溯
(gdb) bt full

# 2. 查看当前栈帧的源代码
(gdb) list

# 3. 查看所有线程
(gdb) info threads

# 4. 切换到特定线程
(gdb) thread 2

# 5. 查看特定线程的回溯
(gdb) thread apply 2 bt

# 6. 查看所有线程的回溯
(gdb) thread apply all bt

# 7. 查看局部变量
(gdb) info locals

# 8. 查看特定变量
(gdb) print variable_name
(gdb) p *pointer_name

# 9. 查看寄存器
(gdb) info registers

# 10. 查看内存
(gdb) x/10x 0x地址

# 11. 查看函数参数
(gdb) info args

# 12. 切换到不同的栈帧
(gdb) frame 3
(gdb) up     # 向上一帧
(gdb) down   # 向下一帧

# 13. 查看对象成员
(gdb) p object->member
(gdb) p object.member

# 14. 退出 GDB
(gdb) quit
```

### 高级分析示例

```gdb
# 分析崩溃原因
(gdb) bt full
#0  0x00007f1234567890 in ConfigParser::deviceCtrl() at ConfigParser.cpp:123
#1  0x00007f1234567abc in registerDaqApplication() at ioc_registrar_new.cpp:169

# 查看崩溃时的代码
(gdb) frame 0
(gdb) list

# 查看相关变量
(gdb) print pRosMonitor
(gdb) print *pRosMonitor

# 检查空指针
(gdb) p g_pConfigParser
$1 = (ConfigParserPtr) 0x0     # <-- 空指针！

# 查看智能指针内容
(gdb) p g_pConfigParser.get()
```

---

## 5️⃣ 保存和分享调试信息

### 将 GDB 输出保存到文件

```bash
# 方法 1：在 GDB 中开启日志
gdb ./bin/linux-aarch64/monitorROS /tmp/core-*
(gdb) set logging on
(gdb) set logging file gdb_output.txt
(gdb) bt full
(gdb) thread apply all bt
(gdb) quit

# 方法 2：使用批处理模式
gdb --batch \
    -ex "bt full" \
    -ex "info threads" \
    -ex "thread apply all bt" \
    ./bin/linux-aarch64/monitorROS /tmp/core-* > gdb_output.txt 2>&1
```

### 创建自动化调试脚本

创建文件 `analyze_core.sh`：

```bash
#!/bin/bash

# 使用方法：./analyze_core.sh <core_dump_file>

CORE_FILE=$1
EXECUTABLE=/home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/bin/linux-aarch64/monitorROS

if [ -z "$CORE_FILE" ]; then
    echo "Usage: $0 <core_dump_file>"
    exit 1
fi

echo "Analyzing core dump: $CORE_FILE"
echo "========================================"

gdb --batch \
    -ex "set pagination off" \
    -ex "echo \n=== Basic Info ===\n" \
    -ex "info program" \
    -ex "echo \n=== Thread List ===\n" \
    -ex "info threads" \
    -ex "echo \n=== Current Backtrace ===\n" \
    -ex "bt full" \
    -ex "echo \n=== All Thread Backtraces ===\n" \
    -ex "thread apply all bt" \
    -ex "echo \n=== Registers ===\n" \
    -ex "info registers" \
    $EXECUTABLE $CORE_FILE | tee core_analysis_$(date +%Y%m%d_%H%M%S).txt
```

使用：
```bash
chmod +x analyze_core.sh
./analyze_core.sh /tmp/core-monitorROS-12345-1699123456
```

---

## 6️⃣ 针对当前项目的特殊考虑

### 多线程调试

你的程序使用了多线程，崩溃可能发生在任何线程：

```gdb
# 查看所有线程状态
(gdb) info threads
  Id   Target Id         Frame
* 1    Thread 0x7f12... main() at monitorROSMain.cpp:50
  2    Thread 0x7f11... ConfigParser::monitorThread() at ConfigParser.cpp:456
  3    Thread 0x7f10... HeatmapController::processData() at HeatmapController.cpp:234

# 切换到崩溃的线程
(gdb) thread 2
(gdb) bt full
```

### CUDA 相关崩溃

如果崩溃发生在 CUDA 代码中：

```bash
# 使用 cuda-gdb 代替普通 gdb
cuda-gdb ./bin/linux-aarch64/monitorROS /tmp/core-*
```

### 智能指针调试

检查智能指针是否为空：

```gdb
(gdb) p g_pConfigParser
(gdb) p g_pConfigParser.get()
(gdb) p g_pConfigParser.use_count()
```

---

## 7️⃣ 常见问题排查

### 问题 1: 没有生成 core dump

**检查：**
```bash
ulimit -c
```

**解决：**
```bash
ulimit -c unlimited
```

### 问题 2: core dump 文件太大

**解决：**
```bash
# 限制 core dump 大小（例如 1GB）
ulimit -c 1048576
```

### 问题 3: GDB 找不到源代码

**确保：**
- 在源码目录编译
- 使用绝对路径或在正确的目录运行 GDB

**在 GDB 中设置源码路径：**
```gdb
(gdb) directory /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/monitorROSApp/src
```

### 问题 4: 调试符号被剥离

**检查：**
```bash
file ./bin/linux-aarch64/monitorROS
# 应该显示 "not stripped"

# 或使用
nm ./bin/linux-aarch64/monitorROS | head
```

---

## 8️⃣ 实时调试（不等待崩溃）

如果你想在程序运行时附加调试器：

```bash
# 启动程序
../../bin/linux-aarch64/monitorROS st.cmd &

# 获取 PID
ps aux | grep monitorROS

# 附加 GDB
gdb -p <PID>

# 在 GDB 中
(gdb) continue      # 继续运行
(gdb) break ConfigParser.cpp:123  # 设置断点
(gdb) backtrace     # 查看调用栈
```

---

## 9️⃣ 快速参考

### 编译
```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean && make
```

### 配置 Core Dump
```bash
ulimit -c unlimited
sudo sysctl -w kernel.core_pattern=/tmp/core-%e-%p-%t
```

### 运行程序
```bash
cd iocBoot/iocmonitorDAQ
../../bin/linux-aarch64/monitorROS st.cmd
```

### 分析 Core Dump
```bash
gdb ./bin/linux-aarch64/monitorROS /tmp/core-*
(gdb) bt full
(gdb) thread apply all bt
```

---

## 📚 更多资源

- GDB 官方文档: https://sourceware.org/gdb/documentation/
- Core dump 分析: `man core`
- CUDA 调试: https://docs.nvidia.com/cuda/cuda-gdb/

---

**更新日期**: 2025-11-05
**适用版本**: Linux aarch64 / EPICS 7

