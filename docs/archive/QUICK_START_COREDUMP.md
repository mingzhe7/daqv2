# Core Dump 调试快速开始

## 🚀 快速配置（3 步完成）

### 第 1 步：运行配置脚本

```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz

# 临时配置（推荐先测试）
./setup_coredump.sh

# 或永久配置（需要 sudo）
./setup_coredump.sh --permanent
```

### 第 2 步：重新编译程序

```bash
make clean
make
```

### 第 3 步：正常运行你的程序

**方法 1：使用便捷启动脚本（推荐）**

```bash
cd iocBoot/iocmonitorDAQ
./start_with_coredump.sh
```

这个脚本会自动检查配置并启动 IOC。

**方法 2：手动启动**

```bash
cd iocBoot/iocmonitorDAQ
../../bin/linux-aarch64/monitorROS st.cmd
```

---

## 💥 程序崩溃后

### 查找 core dump 文件

```bash
# 使用自动生成的脚本
./show_cores.sh

# 或手动查找
ls -lht /tmp/core-* | head -5
```

### 分析 core dump

```bash
# 方法 1：使用自动分析脚本（推荐）
./analyze_core.sh /tmp/core-monitorROS-12345-1699123456

# 方法 2：手动使用 gdb
gdb ./bin/linux-aarch64/monitorROS /tmp/core-monitorROS-12345-1699123456
```

### GDB 基本命令

进入 GDB 后：

```gdb
(gdb) bt            # 查看调用栈
(gdb) bt full       # 查看详细调用栈（包含变量）
(gdb) list          # 查看源代码
(gdb) info threads  # 查看所有线程
(gdb) thread apply all bt  # 所有线程的调用栈
(gdb) print variable_name  # 查看变量值
(gdb) quit          # 退出
```

---

## 🧪 测试配置

验证配置是否正确：

```bash
# 运行测试程序（会故意崩溃）
./test_segfault

# 应该看到：
# Segmentation fault (core dumped)

# 查看生成的 core 文件
ls -lht /tmp/core-test_segfault-*

# 分析它
./analyze_core.sh /tmp/core-test_segfault-*
```

---

## 📋 常见问题

### Q: 程序崩溃但没有生成 core dump

**检查配置：**
```bash
ulimit -c
# 应该显示: unlimited

cat /proc/sys/kernel/core_pattern
# 应该显示: /tmp/core-%e-%p-%t
```

**如果显示 0 或其他值，重新运行：**
```bash
./setup_coredump.sh
```

### Q: 找不到 core dump 文件

**可能的位置：**
```bash
# 1. /tmp 目录
ls -lht /tmp/core-* | head -5

# 2. 程序运行目录
ls -lht core* | head -5

# 3. 查看系统配置
cat /proc/sys/kernel/core_pattern
```

### Q: GDB 显示 "No debugging symbols found"

**重新编译：**
```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz
make clean
make
```

**验证编译选项：**
```bash
file ./bin/linux-aarch64/monitorROS
# 应该显示 "not stripped"
```

---

## 📚 更多信息

详细文档请参考：`CORE_DUMP_DEBUG_GUIDE.md`

---

**更新日期**: 2025-11-05

