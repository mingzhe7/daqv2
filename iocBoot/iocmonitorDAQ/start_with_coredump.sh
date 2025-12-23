#!/bin/bash
#
# IOC 启动脚本（带 core dump 支持）
# 用法：./start_with_coredump.sh
#

set -e

echo "=========================================="
echo "IOC 启动脚本（Core Dump 调试模式）"
echo "=========================================="

# 1. 检查并设置 ulimit
echo "[1/3] 配置 core dump..."
CURRENT_ULIMIT=$(ulimit -c)

if [ "$CURRENT_ULIMIT" = "0" ]; then
    echo "  ⚠ 当前 ulimit -c 为 0，正在设置为 unlimited..."
    ulimit -c unlimited
    echo "  ✓ ulimit -c 已设置为 unlimited"
elif [ "$CURRENT_ULIMIT" = "unlimited" ]; then
    echo "  ✓ ulimit -c 已经是 unlimited"
else
    echo "  ℹ 当前 ulimit -c = $CURRENT_ULIMIT"
    echo "  → 设置为 unlimited..."
    ulimit -c unlimited
    echo "  ✓ ulimit -c 已设置为 unlimited"
fi

# 2. 检查 core_pattern
echo ""
echo "[2/3] 检查 core_pattern 配置..."
CORE_PATTERN=$(cat /proc/sys/kernel/core_pattern 2>/dev/null || echo "无法读取")
echo "  当前 core_pattern: $CORE_PATTERN"

if [[ "$CORE_PATTERN" != /tmp/core-* ]]; then
    echo "  ℹ 提示：建议运行顶层目录的 setup_coredump.sh 配置 core_pattern"
    echo "    cd ../.."
    echo "    ./setup_coredump.sh"
fi

# 3. 检查可执行文件
echo ""
echo "[3/3] 检查可执行文件..."
EXECUTABLE="../../bin/linux-aarch64/monitorROS"

if [ ! -f "$EXECUTABLE" ]; then
    echo "  ✗ 错误：找不到可执行文件 $EXECUTABLE"
    echo "  请先编译："
    echo "    cd ../.."
    echo "    make"
    exit 1
fi

if file "$EXECUTABLE" | grep -q "not stripped"; then
    echo "  ✓ 可执行文件包含调试符号"
else
    echo "  ⚠ 警告：可执行文件不包含调试符号"
    echo "    建议重新编译："
    echo "      cd ../.."
    echo "      make clean && make"
fi

echo ""
echo "=========================================="
echo "配置完成，正在启动 IOC..."
echo "=========================================="
echo ""
echo "如果程序崩溃，core dump 文件将保存在："
echo "  $CORE_PATTERN"
echo ""
echo "分析 core dump："
echo "  cd ../.."
echo "  ./analyze_core.sh /tmp/core-monitorROS-*"
echo ""
echo "=========================================="
echo ""

# 启动 IOC
exec "$EXECUTABLE" st.cmd


