#!/bin/bash
# switch_kernel_version.sh
# 用于在原版本和 Warp 优化版本之间切换

set -e

TOP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LIB_DIR="${TOP_DIR}/lib/linux-aarch64"
SRC_DIR="${TOP_DIR}/monitorROSApp/src"

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

function print_usage() {
    echo "用法: $0 [original|warp_opt|status]"
    echo ""
    echo "选项:"
    echo "  original   - 切换到原始版本"
    echo "  warp_opt   - 切换到 Warp 优化版本"
    echo "  status     - 显示当前使用的版本"
    echo ""
    exit 1
}

function check_files() {
    if [ ! -f "${LIB_DIR}/libeventBuilder_kernel.so" ]; then
        echo -e "${RED}错误: 原版本库文件不存在${NC}"
        exit 1
    fi

    if [ ! -f "${LIB_DIR}/libeventBuilder_kernel_warp_opt.so" ]; then
        echo -e "${RED}错误: Warp 优化版本库文件不存在${NC}"
        exit 1
    fi
}

function get_current_version() {
    if [ -L "${LIB_DIR}/libeventBuilder_kernel_active.so" ]; then
        local target=$(readlink "${LIB_DIR}/libeventBuilder_kernel_active.so")
        if [[ "$target" == *"warp_opt"* ]]; then
            echo "warp_opt"
        else
            echo "original"
        fi
    else
        echo "unknown"
    fi
}

function show_status() {
    echo -e "${YELLOW}=== EventBuilder Kernel 版本状态 ===${NC}"
    echo ""

    local current=$(get_current_version)

    echo "当前使用版本: "
    if [ "$current" == "warp_opt" ]; then
        echo -e "  ${GREEN}✓ Warp 优化版本${NC}"
    elif [ "$current" == "original" ]; then
        echo -e "  ${GREEN}✓ 原始版本${NC}"
    else
        echo -e "  ${RED}✗ 未设置（请运行切换命令）${NC}"
    fi

    echo ""
    echo "可用版本:"

    if [ -f "${LIB_DIR}/libeventBuilder_kernel.so" ]; then
        local size=$(ls -lh "${LIB_DIR}/libeventBuilder_kernel.so" | awk '{print $5}')
        echo -e "  ${GREEN}✓${NC} 原始版本 (${size})"
    else
        echo -e "  ${RED}✗${NC} 原始版本 (不存在)"
    fi

    if [ -f "${LIB_DIR}/libeventBuilder_kernel_warp_opt.so" ]; then
        local size=$(ls -lh "${LIB_DIR}/libeventBuilder_kernel_warp_opt.so" | awk '{print $5}')
        echo -e "  ${GREEN}✓${NC} Warp 优化版本 (${size})"
    else
        echo -e "  ${RED}✗${NC} Warp 优化版本 (不存在)"
    fi

    echo ""
}

function switch_to_original() {
    echo -e "${YELLOW}正在切换到原始版本...${NC}"

    # 创建符号链接
    ln -sf libeventBuilder_kernel.so "${LIB_DIR}/libeventBuilder_kernel_active.so"

    echo -e "${GREEN}✓ 已切换到原始版本${NC}"
    echo ""
    echo "说明:"
    echo "  - 在 eventBuild.cpp 中使用: #include \"eventBuilder_kernel.h\""
    echo "  - 或在 Makefile 中: monitorROS_LIBS += eventBuilder_kernel"
}

function switch_to_warp_opt() {
    echo -e "${YELLOW}正在切换到 Warp 优化版本...${NC}"

    # 创建符号链接
    ln -sf libeventBuilder_kernel_warp_opt.so "${LIB_DIR}/libeventBuilder_kernel_active.so"

    echo -e "${GREEN}✓ 已切换到 Warp 优化版本${NC}"
    echo ""
    echo "说明:"
    echo "  - 在 eventBuild.cpp 中使用: #include \"eventBuilder_kernel_warp_opt.h\""
    echo "  - 或在 Makefile 中: monitorROS_LIBS += eventBuilder_kernel_warp_opt"
}

# 主逻辑
if [ $# -eq 0 ]; then
    print_usage
fi

check_files

case "$1" in
    original)
        switch_to_original
        ;;
    warp_opt)
        switch_to_warp_opt
        ;;
    status)
        show_status
        ;;
    *)
        print_usage
        ;;
esac

echo ""
echo "完成！重新编译应用程序以使更改生效。"
