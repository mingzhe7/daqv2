#!/bin/bash
#
# Core Dump 自动分析脚本
# 用法：./analyze_core.sh <core_dump_file>
#

if [ $# -eq 0 ]; then
    echo "用法: $0 <core_dump_file>"
    echo ""
    echo "示例："
    echo "  $0 /tmp/core-monitorROS-12345-1699123456"
    echo ""
    echo "可用的 core dump 文件："
    ls -lht /tmp/core-* 2>/dev/null | head -5 || echo "  (未找到)"
    exit 1
fi

CORE_FILE="$1"
EXECUTABLE="./bin/linux-aarch64/monitorROS"
OUTPUT_FILE="core_analysis_$(date +%Y%m%d_%H%M%S).txt"

if [ ! -f "$CORE_FILE" ]; then
    echo "错误：找不到 core dump 文件: $CORE_FILE"
    exit 1
fi

if [ ! -f "$EXECUTABLE" ]; then
    echo "错误：找不到可执行文件: $EXECUTABLE"
    exit 1
fi

echo "=========================================="
echo "Core Dump 分析"
echo "=========================================="
echo "Core 文件: $CORE_FILE"
echo "可执行文件: $EXECUTABLE"
echo "输出文件: $OUTPUT_FILE"
echo "=========================================="
echo ""

gdb --batch \
    -ex "set pagination off" \
    -ex "set print pretty on" \
    -ex "echo \n========== 基本信息 ==========\n" \
    -ex "info program" \
    -ex "echo \n========== 崩溃位置 ==========\n" \
    -ex "where" \
    -ex "echo \n========== 详细回溯（当前线程）==========\n" \
    -ex "bt full" \
    -ex "echo \n========== 线程列表 ==========\n" \
    -ex "info threads" \
    -ex "echo \n========== 所有线程回溯 ==========\n" \
    -ex "thread apply all bt" \
    -ex "echo \n========== 寄存器状态 ==========\n" \
    -ex "info registers" \
    -ex "echo \n========== 局部变量 ==========\n" \
    -ex "info locals" \
    -ex "echo \n========== 函数参数 ==========\n" \
    -ex "info args" \
    "$EXECUTABLE" "$CORE_FILE" 2>&1 | tee "$OUTPUT_FILE"

echo ""
echo "=========================================="
echo "分析完成！"
echo "详细信息已保存到: $OUTPUT_FILE"
echo "=========================================="
