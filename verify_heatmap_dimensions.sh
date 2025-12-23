#!/bin/bash
# 验证热力图维度常量一致性的脚本

echo "========================================"
echo "  热力图维度常量一致性验证"
echo "========================================"
echo ""

# 提取 heatmapProcessor.h 中的定义
echo "📄 heatmapProcessor.h 中的维度定义："
echo "----------------------------------------"
grep "static constexpr int HISTOGRAM" monitorROSApp/src/heatmapProcessor.h | sed 's/^[[:space:]]*/  /'
echo ""

# 提取 GlobalGpuHashTable.cu 中的定义
echo "📄 GlobalGpuHashTable.cu 中的维度定义："
echo "----------------------------------------"
grep "__constant__ int HISTOGRAM" monitorROSApp/src/GlobalGpuHashTable.cu | sed 's/^/  /'
echo ""

# 比较关键值
echo "✅ 一致性检查："
echo "----------------------------------------"

# 提取数值
H1D_CPU=$(grep "HISTOGRAM_BINS_1D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H1D_GPU=$(grep "HISTOGRAM_BINS_1D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

H2D_ROWS_CPU=$(grep "HISTOGRAM_ROWS_2D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H2D_ROWS_GPU=$(grep "HISTOGRAM_ROWS_2D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

H2D_COLS_CPU=$(grep "HISTOGRAM_COLS_2D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H2D_COLS_GPU=$(grep "HISTOGRAM_COLS_2D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

H3D_ROWS_CPU=$(grep "HISTOGRAM_ROWS_3D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H3D_ROWS_GPU=$(grep "HISTOGRAM_ROWS_3D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

H3D_COLS_CPU=$(grep "HISTOGRAM_COLS_3D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H3D_COLS_GPU=$(grep "HISTOGRAM_COLS_3D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

H3D_DEPTH_CPU=$(grep "HISTOGRAM_DEPTH_3D" monitorROSApp/src/heatmapProcessor.h | grep -oP '\d+')
H3D_DEPTH_GPU=$(grep "HISTOGRAM_DEPTH_3D" monitorROSApp/src/GlobalGpuHashTable.cu | grep -oP '\d+')

# 验证函数
check_equal() {
    local name=$1
    local val1=$2
    local val2=$3

    if [ "$val1" == "$val2" ]; then
        echo "  ✅ $name: $val1 == $val2"
        return 0
    else
        echo "  ❌ $name: $val1 != $val2  [不匹配!!!]"
        return 1
    fi
}

# 执行检查
errors=0
check_equal "HISTOGRAM_BINS_1D     " "$H1D_CPU" "$H1D_GPU" || ((errors++))
check_equal "HISTOGRAM_ROWS_2D     " "$H2D_ROWS_CPU" "$H2D_ROWS_GPU" || ((errors++))
check_equal "HISTOGRAM_COLS_2D     " "$H2D_COLS_CPU" "$H2D_COLS_GPU" || ((errors++))
check_equal "HISTOGRAM_ROWS_3D     " "$H3D_ROWS_CPU" "$H3D_ROWS_GPU" || ((errors++))
check_equal "HISTOGRAM_COLS_3D     " "$H3D_COLS_CPU" "$H3D_COLS_GPU" || ((errors++))
check_equal "HISTOGRAM_DEPTH_3D    " "$H3D_DEPTH_CPU" "$H3D_DEPTH_GPU" || ((errors++))

echo ""
echo "========================================"
if [ $errors -eq 0 ]; then
    echo "  🎉 所有维度常量一致！"
    echo "========================================"
    exit 0
else
    echo "  ⚠️  发现 $errors 个不匹配！"
    echo "========================================"
    exit 1
fi
