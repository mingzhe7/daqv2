#!/bin/bash
#
# Core Dump 配置脚本
# 用法：./setup_coredump.sh [--permanent]
#
# 不带参数：临时配置（仅当前 shell）
# --permanent：永久配置（需要 sudo 权限）
#

set -e

CORE_DIR="/tmp"
CORE_PATTERN="${CORE_DIR}/core-%e-%p-%t"

echo "=========================================="
echo "Core Dump 配置脚本"
echo "=========================================="

# 检查是否请求永久配置
PERMANENT=false
if [[ "$1" == "--permanent" ]]; then
    PERMANENT=true
    echo "模式：永久配置（需要 sudo 权限）"
else
    echo "模式：临时配置（仅当前 shell）"
    echo "提示：使用 --permanent 参数进行永久配置"
fi
echo ""

# ============================================
# 1. 设置 ulimit
# ============================================
echo "[1/4] 配置 ulimit..."

if $PERMANENT; then
    # 检查是否在 limits.conf 中已配置
    if ! grep -q "^[*] *soft *core *unlimited" /etc/security/limits.conf 2>/dev/null; then
        echo "  → 添加配置到 /etc/security/limits.conf"
        sudo tee -a /etc/security/limits.conf > /dev/null <<EOF

# Core dump configuration (added by setup_coredump.sh)
*    soft    core    unlimited
*    hard    core    unlimited
EOF
        echo "  ✓ 已添加到 /etc/security/limits.conf"
    else
        echo "  ✓ /etc/security/limits.conf 已配置"
    fi
    
    # 对当前 shell 也生效
    ulimit -c unlimited 2>/dev/null || true
else
    # 临时配置
    ulimit -c unlimited
    echo "  ✓ 当前 shell ulimit 已设置为 unlimited"
fi

# 验证当前配置
CURRENT_ULIMIT=$(ulimit -c)
echo "  当前 ulimit -c: $CURRENT_ULIMIT"
echo ""

# ============================================
# 2. 配置 core dump 文件位置
# ============================================
echo "[2/4] 配置 core dump 文件位置..."

# 确保目录存在
if [ ! -d "$CORE_DIR" ]; then
    sudo mkdir -p "$CORE_DIR"
    echo "  ✓ 创建目录: $CORE_DIR"
fi

# 设置权限（允许所有用户写入）
sudo chmod 1777 "$CORE_DIR" 2>/dev/null || true

if $PERMANENT; then
    # 永久配置
    echo "  → 添加配置到 /etc/sysctl.conf"
    
    # 备份原配置
    if [ -f /etc/sysctl.conf ]; then
        sudo cp /etc/sysctl.conf /etc/sysctl.conf.bak.$(date +%Y%m%d_%H%M%S) 2>/dev/null || true
    fi
    
    # 移除旧的 core_pattern 配置（如果存在）
    sudo sed -i '/^kernel.core_pattern/d' /etc/sysctl.conf 2>/dev/null || true
    sudo sed -i '/^kernel.core_uses_pid/d' /etc/sysctl.conf 2>/dev/null || true
    
    # 添加新配置
    sudo tee -a /etc/sysctl.conf > /dev/null <<EOF

# Core dump configuration (added by setup_coredump.sh on $(date))
kernel.core_pattern = $CORE_PATTERN
kernel.core_uses_pid = 1
EOF
    
    # 应用配置
    sudo sysctl -p > /dev/null 2>&1 || sudo sysctl -w kernel.core_pattern="$CORE_PATTERN" > /dev/null 2>&1
    
    echo "  ✓ 已添加到 /etc/sysctl.conf"
else
    # 临时配置
    sudo sysctl -w kernel.core_pattern="$CORE_PATTERN" > /dev/null 2>&1 || \
        echo "$CORE_PATTERN" | sudo tee /proc/sys/kernel/core_pattern > /dev/null
    
    echo "  ✓ 临时设置 core_pattern"
fi

# 验证当前配置
CURRENT_PATTERN=$(cat /proc/sys/kernel/core_pattern 2>/dev/null || echo "无法读取")
echo "  当前 core_pattern: $CURRENT_PATTERN"
echo ""

# ============================================
# 3. 检查调试符号
# ============================================
echo "[3/4] 检查可执行文件..."

EXECUTABLE_PATH="./bin/linux-aarch64/monitorROS"

if [ -f "$EXECUTABLE_PATH" ]; then
    echo "  → 检查调试符号"
    
    # 检查是否包含调试信息
    if file "$EXECUTABLE_PATH" | grep -q "not stripped"; then
        echo "  ✓ 可执行文件包含调试符号（not stripped）"
    else
        echo "  ⚠ 警告：可执行文件不包含调试符号（stripped）"
        echo "    建议重新编译：cd $(pwd) && make clean && make"
    fi
    
    # 检查是否为动态链接
    if file "$EXECUTABLE_PATH" | grep -q "dynamically linked"; then
        echo "  ✓ 动态链接可执行文件"
    fi
else
    echo "  ⚠ 未找到可执行文件: $EXECUTABLE_PATH"
    echo "    请先编译：cd $(pwd) && make"
fi
echo ""

# ============================================
# 4. 创建测试和分析脚本
# ============================================
echo "[4/4] 创建辅助脚本..."

# 创建 core dump 分析脚本
cat > analyze_core.sh <<'ANALYZE_EOF'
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
ANALYZE_EOF

chmod +x analyze_core.sh
echo "  ✓ 创建 analyze_core.sh (分析脚本)"

# 创建测试崩溃程序（用于验证配置）
cat > test_segfault.c <<'TEST_EOF'
#include <stdio.h>
#include <stdlib.h>

int main() {
    printf("测试程序：即将触发段错误...\n");
    printf("如果配置正确，应该会生成 core dump 文件\n");
    
    // 故意触发段错误
    int *p = NULL;
    *p = 42;
    
    return 0;
}
TEST_EOF

# 编译测试程序
if command -v gcc &> /dev/null; then
    gcc -g -O0 test_segfault.c -o test_segfault 2>/dev/null
    if [ $? -eq 0 ]; then
        echo "  ✓ 创建 test_segfault (测试程序)"
    fi
fi

# 创建快速查看脚本
cat > show_cores.sh <<'SHOW_EOF'
#!/bin/bash
echo "最近的 core dump 文件："
ls -lht /tmp/core-* 2>/dev/null | head -10 || echo "未找到 core dump 文件"
SHOW_EOF

chmod +x show_cores.sh
echo "  ✓ 创建 show_cores.sh (查看 core 文件)"

echo ""

# ============================================
# 完成
# ============================================
echo "=========================================="
echo "✓ 配置完成！"
echo "=========================================="
echo ""
echo "配置摘要："
echo "  • ulimit -c: $(ulimit -c)"
echo "  • core_pattern: $(cat /proc/sys/kernel/core_pattern)"
echo ""
echo "下一步操作："
echo ""
echo "1. 重新编译程序（如果还没有）："
echo "   cd $(pwd)"
echo "   make clean && make"
echo ""
echo "2. 运行你的程序："
echo "   cd iocBoot/iocmonitorDAQ"
echo "   ../../bin/linux-aarch64/monitorROS st.cmd"
echo ""
echo "3. 如果程序崩溃，查找 core dump 文件："
echo "   ./show_cores.sh"
echo "   # 或"
echo "   ls -lht /tmp/core-* | head -5"
echo ""
echo "4. 分析 core dump："
echo "   ./analyze_core.sh /tmp/core-monitorROS-xxxxx-xxxxx"
echo "   # 或手动使用 gdb："
echo "   gdb ./bin/linux-aarch64/monitorROS /tmp/core-*"
echo ""
echo "5. (可选) 测试配置是否正确："
echo "   ./test_segfault"
echo "   # 应该看到 'Segmentation fault (core dumped)'"
echo "   # 然后可以分析生成的 core 文件："
echo "   ./analyze_core.sh /tmp/core-test_segfault-*"
echo ""

if $PERMANENT; then
    echo "⚠ 注意：永久配置需要重新登录才能完全生效"
    echo "   或者在当前 shell 执行："
    echo "   ulimit -c unlimited"
else
    echo "ℹ 提示：当前配置仅对本 shell 会话有效"
    echo "   如需永久配置，请运行："
    echo "   ./setup_coredump.sh --permanent"
fi

echo ""
echo "=========================================="

