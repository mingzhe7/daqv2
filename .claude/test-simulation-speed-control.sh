#!/bin/bash
#
# 测试 TPX4:Control PV 的模拟速度控制功能
# 用法：./test-simulation-speed-control.sh
#

set -e

echo "========================================"
echo "测试 TPX4:Control 模拟速度控制"
echo "========================================"
echo ""

# 测试1：查询当前状态
echo "[1/5] 查询模拟模式状态..."
pvput TPX4:Control.Request "simctrl=status"
sleep 0.5
pvget TPX4:Control.Response
echo ""

# 测试2：设置间隔为 10us（高速）
echo "[2/5] 设置间隔为 10us（约 17 MB/s）..."
pvput TPX4:Control.Request "simctrl=interval 10"
sleep 0.5
pvget TPX4:Control.Response
echo ""
echo "等待 5 秒观察写入速度..."
sleep 5
echo ""

# 测试3：设置间隔为 100us（中速）
echo "[3/5] 设置间隔为 100us（约 1.7 MB/s）..."
pvput TPX4:Control.Request "simctrl=interval 100"
sleep 0.5
pvget TPX4:Control.Response
echo ""
echo "等待 5 秒观察写入速度..."
sleep 5
echo ""

# 测试4：设置间隔为 1000us（低速，默认值）
echo "[4/5] 设置间隔为 1000us（约 0.17 MB/s，默认值）..."
pvput TPX4:Control.Request "simctrl=interval 1000"
sleep 0.5
pvget TPX4:Control.Response
echo ""
echo "等待 5 秒观察写入速度..."
sleep 5
echo ""

# 测试5：再次查询状态
echo "[5/5] 再次查询模拟模式状态..."
pvput TPX4:Control.Request "simctrl=status"
sleep 0.5
pvget TPX4:Control.Response
echo ""

echo "========================================"
echo "✓ 测试完成！"
echo "========================================"
echo ""
echo "请检查 IOC 终端输出，应该看到："
echo "  [rosMonitor] Simulation interval set to <值> us."
echo "  Ring[0] 写入速度: <速度> MB/s (SIM)"
echo ""
echo "如果速度变化明显，说明功能正常工作。"
echo ""
