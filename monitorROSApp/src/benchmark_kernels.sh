#!/bin/bash
# benchmark_kernels.sh
# 用于对比原版本和 Warp 优化版本的性能

set -e

TOP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"

# 颜色输出
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

RESULT_FILE="kernel_benchmark_$(date +%Y%m%d_%H%M%S).txt"

echo -e "${BLUE}=== EventBuilder Kernel 性能对比测试 ===${NC}"
echo ""

function run_test() {
    local version=$1
    local executable=$2

    echo -e "${YELLOW}测试版本: ${version}${NC}"
    echo "----------------------------------------"

    # 这里应该运行您的实际测试程序
    # 示例：
    # ./your_executable --iterations 100

    echo "执行: ${executable}"
    echo ""

    # 使用 nvprof 进行性能分析（如果可用）
    if command -v nvprof &> /dev/null; then
        echo -e "${GREEN}使用 nvprof 进行性能分析...${NC}"

        nvprof --metrics gld_efficiency,gld_transactions,shared_efficiency \
               ${executable} 2>&1 | tee -a ${RESULT_FILE}
    else
        echo -e "${RED}nvprof 不可用，跳过详细分析${NC}"
        echo "请手动运行: nvprof --metrics gld_efficiency,gld_transactions ${executable}"
    fi

    echo ""
    echo "----------------------------------------"
    echo ""
}

# 打印系统信息
echo "测试环境信息:" | tee ${RESULT_FILE}
echo "  日期: $(date)" | tee -a ${RESULT_FILE}
echo "  主机: $(hostname)" | tee -a ${RESULT_FILE}
echo "  GPU: $(nvidia-smi --query-gpu=name --format=csv,noheader 2>/dev/null || echo 'Unknown')" | tee -a ${RESULT_FILE}
echo "" | tee -a ${RESULT_FILE}

# 提示用户手动切换版本并测试
echo -e "${YELLOW}请按照以下步骤进行性能对比测试:${NC}"
echo ""
echo "1. 切换到原始版本:"
echo "   ./switch_kernel_version.sh original"
echo "   cd ../../iocBoot/iocmonitorDAQ && ./start.sh"
echo ""
echo "2. 切换到 Warp 优化版本:"
echo "   ./switch_kernel_version.sh warp_opt"
echo "   cd ../../iocBoot/iocmonitorDAQ && ./start.sh"
echo ""
echo "3. 使用 nvprof 进行详细分析:"
echo "   nvprof --metrics gld_efficiency,gld_transactions,shared_efficiency ./executable"
echo ""
echo "4. 使用 cudaEvent 在代码中测量时间:"
echo "   参考 WARP_OPT_README.md 中的示例"
echo ""
echo -e "${BLUE}关键性能指标对比:${NC}"
echo "  - gld_transactions: 全局内存事务数（期望减少 30-50%）"
echo "  - gld_efficiency: 全局内存加载效率（期望提升 20-40%）"
echo "  - shared_efficiency: 共享内存效率（期望 > 80%）"
echo "  - 执行时间: Kernel 执行时间（期望减少 10-25%）"
echo ""
echo -e "${GREEN}结果将保存到: ${RESULT_FILE}${NC}"
