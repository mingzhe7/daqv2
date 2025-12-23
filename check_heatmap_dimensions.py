#!/usr/bin/env python3
"""
热力图维度常量一致性验证脚本

用途：确保 heatmapProcessor.h 和 GlobalGpuHashTable.cu 中的维度常量保持一致
运行：python3 check_heatmap_dimensions.py
"""

import re
import sys
from pathlib import Path

def extract_const(content, name):
    """从源代码中提取常量值"""
    pattern = rf'{name}\s*=\s*(\d+)'
    match = re.search(pattern, content)
    return int(match.group(1)) if match else None

def main():
    # 文件路径
    cpu_file = Path('monitorROSApp/src/heatmapProcessor.h')
    gpu_file = Path('monitorROSApp/src/GlobalGpuHashTable.cu')

    # 检查文件是否存在
    if not cpu_file.exists():
        print(f"❌ 错误：找不到文件 {cpu_file}")
        return 1
    if not gpu_file.exists():
        print(f"❌ 错误：找不到文件 {gpu_file}")
        return 1

    # 读取文件内容
    cpu_content = cpu_file.read_text()
    gpu_content = gpu_file.read_text()

    # 需要检查的常量
    constants = [
        'HISTOGRAM_BINS_1D',
        'HISTOGRAM_ROWS_2D',
        'HISTOGRAM_COLS_2D',
        'HISTOGRAM_ROWS_3D',
        'HISTOGRAM_COLS_3D',
        'HISTOGRAM_DEPTH_3D'
    ]

    print("=" * 60)
    print("           热力图维度常量一致性验证")
    print("=" * 60)
    print()

    errors = 0
    mismatches = []

    for const in constants:
        cpu_val = extract_const(cpu_content, const)
        gpu_val = extract_const(gpu_content, const)

        if cpu_val is None:
            print(f"⚠️  警告：在 CPU 文件中找不到 {const}")
            errors += 1
            continue

        if gpu_val is None:
            print(f"⚠️  警告：在 GPU 文件中找不到 {const}")
            errors += 1
            continue

        match = cpu_val == gpu_val
        status = "✅" if match else "❌"
        print(f"{status} {const:25s}: CPU={cpu_val:5d}, GPU={gpu_val:5d}")

        if not match:
            errors += 1
            mismatches.append((const, cpu_val, gpu_val))

    print()
    print("=" * 60)

    if errors == 0:
        print("  🎉 验证通过：所有维度常量一致！")
        print("=" * 60)
        return 0
    else:
        print(f"  ⚠️  验证失败：发现 {errors} 个问题")
        print("=" * 60)

        if mismatches:
            print()
            print("不匹配详情：")
            for const, cpu_val, gpu_val in mismatches:
                print(f"  - {const}: CPU={cpu_val}, GPU={gpu_val}")
            print()
            print("修复建议：")
            print("  1. 检查 monitorROSApp/src/GlobalGpuHashTable.cu 中的 __constant__ 定义")
            print("  2. 检查 monitorROSApp/src/heatmapProcessor.h 中的 static constexpr 定义")
            print("  3. 确保两个文件中的值完全一致")

        return 1

if __name__ == '__main__':
    sys.exit(main())
