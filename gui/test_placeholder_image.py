#!/usr/bin/env python3
"""
测试占位图像功能
"""

import sys
from PyQt5.QtWidgets import QApplication
from plot_widget import HistPlotWidget, PlotType, PlotConfig

def test_2d_placeholder():
    """测试2D热力图占位图像"""
    app = QApplication(sys.argv)

    # 创建2D热力图
    plot_config = PlotConfig(
        plot_type=PlotType.HISTOGRAM_2D,
        title="TPX4 2D热力图测试",
        x_label="X (像素)",
        y_label="Y (像素)"
    )

    plot_widget = HistPlotWidget(plot_id="test_2d")
    plot_widget.plot_config = plot_config
    plot_widget.setup_plot()
    plot_widget.setWindowTitle("2D热力图占位测试")
    plot_widget.resize(1000, 700)
    plot_widget.show()

    sys.exit(app.exec_())

def test_1d_placeholder():
    """测试1D直方图占位图像"""
    app = QApplication(sys.argv)

    # 创建1D直方图
    plot_config = PlotConfig(
        plot_type=PlotType.HISTOGRAM_1D,
        title="TPX4 能量谱测试",
        x_label="能量 (ADC)",
        y_label="计数",
        bins=100,
        range_min=0,
        range_max=4096
    )

    plot_widget = HistPlotWidget(plot_id="test_1d")
    plot_widget.plot_config = plot_config
    plot_widget.setup_plot()
    plot_widget.setWindowTitle("1D直方图占位测试")
    plot_widget.resize(1000, 700)
    plot_widget.show()

    sys.exit(app.exec_())

if __name__ == "__main__":
    print("测试选项:")
    print("1. 测试2D热力图占位")
    print("2. 测试1D直方图占位")

    choice = input("请选择 (1/2): ").strip()

    if choice == "1":
        test_2d_placeholder()
    elif choice == "2":
        test_1d_placeholder()
    else:
        print("无效选择，默认测试2D热力图")
        test_2d_placeholder()
