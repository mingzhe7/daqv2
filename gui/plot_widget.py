#!/usr/bin/env python3
"""
绘图模块
负责直方图显示和数据可视化
"""

import sys
import numpy as np
from typing import Dict, List, Any, Optional, Tuple
from dataclasses import dataclass
from enum import Enum
import logging

# 配置日志
logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

# 导入PyQt5
from PyQt5.QtWidgets import (QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
                             QPushButton, QComboBox, QLabel, QSpinBox,
                             QDoubleSpinBox, QCheckBox, QSlider, QFileDialog,
                             QMessageBox, QSplitter, QTabWidget)
from PyQt5.QtCore import Qt, QTimer, pyqtSignal, QObject
from PyQt5.QtGui import QFont, QPalette, QColor

# 导入matplotlib
import matplotlib
matplotlib.use('Qt5Agg')
from matplotlib.backends.backend_qt5agg import FigureCanvasQTAgg as FigureCanvas
from matplotlib.backends.backend_qt5agg import NavigationToolbar2QT as NavigationToolbar
from matplotlib.figure import Figure
import matplotlib.pyplot as plt

# 从pvaccess_client导入
from pvaccess_client import NDArrayData


class PlotType(Enum):
    """绘图类型"""
    HISTOGRAM_1D = "histogram_1d"
    HISTOGRAM_2D = "histogram_2d"
    SCATTER = "scatter"
    LINE = "line"
    IMAGE = "image"
    VOLUME_3D = "volume_3d"
    
    
@dataclass
class PlotConfig:
    """绘图配置"""
    plot_type: PlotType
    title: str
    x_label: str
    y_label: str
    bins: int = 100
    range_min: float = 0.0
    range_max: float = 100.0
    log_scale: bool = False
    auto_range: bool = True
    update_rate: int = 10  # Hz
    
    
class HistPlotWidget(QWidget):
    """直方图绘图部件"""
    
    # 信号定义
    plot_config_changed = pyqtSignal(dict)
    data_export_requested = pyqtSignal(str)
    
    def __init__(self, parent=None, plot_id: str = "plot_0"):
        """
        初始化直方图绘图部件
        
        Args:
            parent: 父部件
            plot_id: 绘图ID
        """
        super().__init__(parent)
        
        self.plot_id = plot_id
        self.plot_config = PlotConfig(
            plot_type=PlotType.IMAGE,  # 默认使用 Image Plot
            title=f"图床 {plot_id}",
            x_label="X (像素)",
            y_label="Y (像素)"
        )
        
        # 数据缓存
        self.current_data = None
        self.data_history = []
        self.max_history = 100
        
        # 绘图对象
        self.figure = None
        self.canvas = None
        self.axes = None
        self.line = None
        self.hist_data = None
        self.cmap_name = 'jet'  # 默认用于2D/Image的颜色映射
        self.colorbar = None  # 颜色条对象
        self.placeholder_image = None  # 占位图像对象
        
        # 控制状态
        self.is_plotting = False
        self.auto_update = True
        self.show_placeholder = True  # 是否显示占位图

        # 定时器
        self.update_timer = QTimer()
        self.update_timer.timeout.connect(self.update_plot)

        # 占位图定时器（100ms刷新）
        self.placeholder_timer = QTimer()
        self.placeholder_timer.timeout.connect(self.refresh_placeholder)
        self.placeholder_counter = 0  # 占位图刷新计数器
        
        # 颜色主题
        self.colors = {
            'background': '#2b2b2b',
            'foreground': '#ffffff',
            'grid': '#404040',
            'line': '#00ff00',
            'text': '#ffffff'
        }
        
        self.init_ui()
        self.setup_plot()
        
    def init_ui(self):
        """初始化用户界面"""
        layout = QHBoxLayout(self)
        
        # 左侧控制面板
        control_panel = self.create_control_panel()
        layout.addWidget(control_panel, 1)
        
        # 右侧绘图区域
        plot_area = self.create_plot_area()
        layout.addWidget(plot_area, 4)
        
        # 设置布局比例
        layout.setStretch(0, 1)
        layout.setStretch(1, 4)
        
    def create_control_panel(self) -> QWidget:
        """创建控制面板"""
        panel = QGroupBox("绘图控制")
        layout = QVBoxLayout()
        
        # 数据源选择
        source_group = QGroupBox("数据源")
        source_layout = QVBoxLayout()
        
        self.source_combo = QComboBox()
        self.source_combo.addItems([
            "Ring Buffer 0", "Ring Buffer 1", "Ring Buffer 2", "Ring Buffer 3",
            "Raw Data", "Processed Data", "Event Data"
        ])
        self.source_combo.currentTextChanged.connect(self.on_source_changed)
        source_layout.addWidget(QLabel("选择数据源:"))
        source_layout.addWidget(self.source_combo)
        
        source_group.setLayout(source_layout)
        layout.addWidget(source_group)
        
        # 绘图类型
        type_group = QGroupBox("绘图类型")
        type_layout = QVBoxLayout()
        
        self.type_combo = QComboBox()
        self.type_combo.addItems([
            "1D Histogram", "2D Histogram", "Scatter Plot",
            "Line Plot", "Image Plot", "3D Volume"
        ])
        self.type_combo.currentTextChanged.connect(self.on_plot_type_changed)
        type_layout.addWidget(QLabel("绘图类型:"))
        type_layout.addWidget(self.type_combo)
        
        type_group.setLayout(type_layout)
        layout.addWidget(type_group)
        
        # 直方图设置
        hist_group = QGroupBox("直方图设置")
        hist_layout = QVBoxLayout()
        
        # Bin数量
        bin_layout = QHBoxLayout()
        bin_layout.addWidget(QLabel("Bin数:"))
        self.bin_spin = QSpinBox()
        self.bin_spin.setRange(10, 10000)
        self.bin_spin.setValue(self.plot_config.bins)
        self.bin_spin.valueChanged.connect(self.on_bins_changed)
        bin_layout.addWidget(self.bin_spin)
        hist_layout.addLayout(bin_layout)
        
        # 范围设置
        range_layout = QVBoxLayout()
        range_layout.addWidget(QLabel("范围:"))
        
        min_layout = QHBoxLayout()
        min_layout.addWidget(QLabel("最小:"))
        self.range_min_spin = QDoubleSpinBox()
        self.range_min_spin.setRange(-10000, 10000)
        self.range_min_spin.setValue(self.plot_config.range_min)
        self.range_min_spin.valueChanged.connect(self.on_range_changed)
        min_layout.addWidget(self.range_min_spin)
        range_layout.addLayout(min_layout)
        
        max_layout = QHBoxLayout()
        max_layout.addWidget(QLabel("最大:"))
        self.range_max_spin = QDoubleSpinBox()
        self.range_max_spin.setRange(-10000, 10000)
        self.range_max_spin.setValue(self.plot_config.range_max)
        self.range_max_spin.valueChanged.connect(self.on_range_changed)
        max_layout.addWidget(self.range_max_spin)
        range_layout.addLayout(max_layout)
        
        hist_layout.addLayout(range_layout)
        
        # 自动范围
        self.auto_range_check = QCheckBox("自动范围")
        self.auto_range_check.setChecked(self.plot_config.auto_range)
        self.auto_range_check.toggled.connect(self.on_auto_range_toggled)
        hist_layout.addWidget(self.auto_range_check)
        
        # 对数刻度
        self.log_scale_check = QCheckBox("对数刻度")
        self.log_scale_check.setChecked(self.plot_config.log_scale)
        self.log_scale_check.toggled.connect(self.on_log_scale_toggled)
        hist_layout.addWidget(self.log_scale_check)
        
        hist_group.setLayout(hist_layout)
        layout.addWidget(hist_group)
        
        # 更新控制
        update_group = QGroupBox("更新控制")
        update_layout = QVBoxLayout()
        
        # 自动更新
        self.auto_update_check = QCheckBox("自动更新")
        self.auto_update_check.setChecked(self.auto_update)
        self.auto_update_check.toggled.connect(self.on_auto_update_toggled)
        update_layout.addWidget(self.auto_update_check)
        
        # 更新频率
        rate_layout = QHBoxLayout()
        rate_layout.addWidget(QLabel("更新频率 (Hz):"))
        self.rate_spin = QSpinBox()
        self.rate_spin.setRange(1, 60)
        self.rate_spin.setValue(self.plot_config.update_rate)
        self.rate_spin.valueChanged.connect(self.on_update_rate_changed)
        rate_layout.addWidget(self.rate_spin)
        update_layout.addLayout(rate_layout)
        
        # 手动更新按钮
        self.update_btn = QPushButton("手动更新")
        self.update_btn.clicked.connect(self.update_plot)
        update_layout.addWidget(self.update_btn)
        
        update_group.setLayout(update_layout)
        layout.addWidget(update_group)
        
        # 控制按钮
        control_group = QGroupBox("控制")
        control_layout = QVBoxLayout()
        
        self.clear_btn = QPushButton("清除")
        self.clear_btn.clicked.connect(self.clear_plot)
        control_layout.addWidget(self.clear_btn)
        
        self.reset_btn = QPushButton("重置")
        self.reset_btn.clicked.connect(self.reset_plot)
        control_layout.addWidget(self.reset_btn)
        
        self.export_btn = QPushButton("导出数据")
        self.export_btn.clicked.connect(self.export_data)
        control_layout.addWidget(self.export_btn)
        
        control_group.setLayout(control_layout)
        layout.addWidget(control_group)
        
        # 添加弹性空间
        layout.addStretch()
        
        panel.setLayout(layout)
        return panel
        
    def create_plot_area(self) -> QWidget:
        """创建绘图区域"""
        panel = QWidget()
        layout = QVBoxLayout()

        # 创建图形
        self.figure = Figure(figsize=(8, 6), dpi=100)
        self.canvas = FigureCanvas(self.figure)

        # 设置颜色主题
        self.figure.patch.set_facecolor(self.colors['background'])

        # 创建工具栏
        self.toolbar = NavigationToolbar(self.canvas, self)

        # 添加到布局
        layout.addWidget(self.toolbar)
        layout.addWidget(self.canvas)

        # 3D切片控制面板（默认隐藏）
        self.slice_control_group = QGroupBox("切片控制")
        slice_layout = QHBoxLayout()

        # 切片轴选择
        slice_layout.addWidget(QLabel("切片轴:"))
        self.slice_axis_combo = QComboBox()
        self.slice_axis_combo.addItems(["Z (TOF)", "Y (Row)", "X (Col)"])
        self.slice_axis_combo.currentIndexChanged.connect(self._on_slice_axis_changed)
        slice_layout.addWidget(self.slice_axis_combo)

        # 切片索引滑块
        slice_layout.addWidget(QLabel("切片:"))
        self.slice_slider = QSlider(Qt.Horizontal)
        self.slice_slider.setMinimum(0)
        self.slice_slider.setMaximum(0)
        self.slice_slider.setValue(0)
        self.slice_slider.valueChanged.connect(self._on_slice_changed)
        slice_layout.addWidget(self.slice_slider, 1)

        # 切片信息标签
        self.slice_label = QLabel("0 / 0")
        self.slice_label.setMinimumWidth(80)
        slice_layout.addWidget(self.slice_label)

        self.slice_control_group.setLayout(slice_layout)
        self.slice_control_group.setVisible(False)
        layout.addWidget(self.slice_control_group)

        # 3D体数据缓存
        self._volume_data = None  # 缓存的3D numpy数组
        self._slice_axis = 2     # 默认沿Z轴切片（axis=2, TOF）
        self._slice_index = 0    # 当前切片索引

        panel.setLayout(layout)
        return panel
        
    def setup_plot(self):
        """设置绘图"""
        self.figure.clear()
        self.axes = self.figure.add_subplot(111)

        # 设置颜色
        self.axes.set_facecolor(self.colors['background'])
        self.axes.tick_params(colors=self.colors['text'])
        self.axes.xaxis.label.set_color(self.colors['text'])
        self.axes.yaxis.label.set_color(self.colors['text'])
        self.axes.title.set_color(self.colors['text'])

        # 设置网格
        self.axes.grid(True, color=self.colors['grid'], alpha=0.3)

        # 设置标签
        self.axes.set_xlabel(self.plot_config.x_label)
        self.axes.set_ylabel(self.plot_config.y_label)
        self.axes.set_title(self.plot_config.title)

        # 初始化线条
        self.line = None
        self.hist_data = None

        # 生成占位图像
        self.show_placeholder_image()

        self.canvas.draw()

    def show_placeholder_image(self):
        """显示蓝色占位图像并启动刷新"""
        try:
            # 根据绘图类型生成不同的占位图
            if self.plot_config.plot_type in (PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D):
                # 2D热力图占位：256x256的初始值为0
                placeholder_data = np.zeros((256, 256))  # 初始值为0

                # 显示蓝色占位图
                self.placeholder_image = self.axes.imshow(placeholder_data, cmap='Blues',
                                                          aspect='auto', interpolation='nearest',
                                                          vmin=0, vmax=255)

                # 添加颜色条
                if not hasattr(self, 'colorbar') or self.colorbar is None:
                    self.colorbar = self.figure.colorbar(self.placeholder_image, ax=self.axes)
                    self.colorbar.ax.tick_params(colors=self.colors['text'])

                # 启动占位图刷新定时器（3秒后刷新一次）
                self.placeholder_timer.setSingleShot(True)  # 只触发一次
                self.placeholder_timer.start(3000)  # 3秒 = 3000ms

            elif self.plot_config.plot_type == PlotType.HISTOGRAM_1D:
                # 1D直方图占位：空柱状图
                self.axes.set_xlim(self.plot_config.range_min, self.plot_config.range_max)
                self.axes.set_ylim(0, 100)

            logger.info(f"[{self.plot_id}] 已显示蓝色占位图像，3秒后将刷新为能量150")

        except Exception as e:
            logger.error(f"[{self.plot_id}] 生成占位图像失败: {e}")

    def refresh_placeholder(self):
        """刷新占位图像（3秒后调用一次，设置为能量150）"""
        if not self.show_placeholder or self.current_data is not None:
            # 如果已有真实数据，停止占位图刷新
            return

        try:
            if self.plot_config.plot_type in (PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D):
                # 设置为能量150的均匀图像
                placeholder_data = np.full((256, 256), 150.0)

                # 更新图像数据
                if hasattr(self, 'placeholder_image') and self.placeholder_image is not None:
                    self.placeholder_image.set_data(placeholder_data)
                    self.canvas.draw_idle()  # 使用draw_idle提高性能
                    logger.info(f"[{self.plot_id}] 占位图已更新为能量150")

        except Exception as e:
            logger.error(f"[{self.plot_id}] 刷新占位图像失败: {e}")
        
    def set_data(self, data: NDArrayData):
        """设置数据"""
        self.current_data = data

        # 停止占位图刷新（已有真实数据）
        if self.show_placeholder:
            self.show_placeholder = False
            self.placeholder_timer.stop()
            logger.info(f"[{self.plot_id}] 接收到真实数据，停止占位图刷新")

        # 添加到历史
        self.data_history.append(data)
        if len(self.data_history) > self.max_history:
            self.data_history.pop(0)

        # 自动更新
        if self.auto_update:
            self.update_plot()
    
    def update_data(self, data, channel_name: str = None):
        """
        更新数据（兼容性方法）
        
        Args:
            data: numpy数组或NDArrayData对象
            channel_name: 通道名称（可选）
        """
        logger.info(f"[{self.plot_id}] 接收到数据更新: channel={channel_name}, type={type(data)}")
        
        # 如果data已经是NDArrayData，直接使用
        if isinstance(data, NDArrayData):
            logger.debug(f"[{self.plot_id}] 使用NDArrayData: {data.data.shape}")
            self.set_data(data)
        else:
            # 否则，将numpy数组包装为NDArrayData
            import time
            nd_data = NDArrayData(
                data=data if isinstance(data, np.ndarray) else np.array(data),
                dimensions=list(data.shape) if hasattr(data, 'shape') else [len(data)],
                data_type=str(data.dtype) if hasattr(data, 'dtype') else 'float64',
                timestamp=time.time(),
                unique_id=int(time.time() * 1000000) % 1000000,
                attributes={
                    'channel': channel_name if channel_name else 'unknown',
                    'mean': float(np.mean(data)),
                    'std': float(np.std(data)),
                    'count': int(len(data.flatten()))
                }
            )
            logger.debug(f"[{self.plot_id}] 包装为NDArrayData: {nd_data.data.shape}")
            self.set_data(nd_data)
            
    def update_plot(self):
        """更新绘图"""
        if self.current_data is None:
            return
            
        try:
            self.is_plotting = True
            
            # 清除当前绘图
            self.axes.clear()
            
            # 清除旧的颜色条（如果存在且需要重新创建）
            if hasattr(self, 'colorbar') and self.colorbar is not None:
                if self.plot_config.plot_type in [PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D]:
                    # 对于2D/3D图，保留颜色条对象，稍后更新
                    pass
                else:
                    # 对于1D图，移除颜色条
                    try:
                        self.colorbar.remove()
                        self.colorbar = None
                    except:
                        pass

            # 根据绘图类型更新
            if self.plot_config.plot_type == PlotType.HISTOGRAM_1D:
                self._update_histogram_1d()
            elif self.plot_config.plot_type == PlotType.HISTOGRAM_2D:
                self._update_histogram_2d()
            elif self.plot_config.plot_type == PlotType.SCATTER:
                self._update_scatter()
            elif self.plot_config.plot_type == PlotType.LINE:
                self._update_line()
            elif self.plot_config.plot_type == PlotType.IMAGE:
                self._update_image()
            elif self.plot_config.plot_type == PlotType.VOLUME_3D:
                self._update_volume_3d()
                
            # 重新设置样式
            self.axes.set_facecolor(self.colors['background'])
            self.axes.tick_params(colors=self.colors['text'])
            self.axes.xaxis.label.set_color(self.colors['text'])
            self.axes.yaxis.label.set_color(self.colors['text'])
            self.axes.title.set_color(self.colors['text'])
            
            # 设置网格（2D/3D图已经在各自方法中设置了）
            if self.plot_config.plot_type not in [PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D]:
                self.axes.grid(True, color=self.colors['grid'], alpha=0.3)

            # 设置标签（2D/3D图已经在各自方法中设置了，不要覆盖）
            if self.plot_config.plot_type not in [PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D]:
                self.axes.set_xlabel(self.plot_config.x_label)
                self.axes.set_ylabel(self.plot_config.y_label)
                self.axes.set_title(self.plot_config.title)
            
            # 应用对数刻度（但对2D/3D图不要应用，因为这会影响坐标轴）
            if self.plot_config.plot_type not in [PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D]:
                if self.plot_config.log_scale:
                    self.axes.set_yscale('log')
                else:
                    self.axes.set_yscale('linear')
                
            # 重绘画布
            self.canvas.draw()
            
            # 对于2D/3D图，在draw后再次强制设置坐标轴范围（防止被matplotlib重置）
            if self.plot_config.plot_type in [PlotType.HISTOGRAM_2D, PlotType.IMAGE, PlotType.VOLUME_3D]:
                if hasattr(self, '_saved_xlim') and hasattr(self, '_saved_ylim'):
                    self.axes.set_xlim(self._saved_xlim)
                    self.axes.set_ylim(self._saved_ylim)
                    self.axes.autoscale(enable=False)
                    self.canvas.draw_idle()  # 使用draw_idle避免完全重绘
                    logger.info(f"[{self.plot_id}] draw后重新设置坐标轴: xlim={self._saved_xlim}, ylim={self._saved_ylim}")
            
        except Exception as e:
            logger.error(f"更新绘图失败: {e}")
        finally:
            self.is_plotting = False
            
    def _update_histogram_1d(self):
        """更新1D直方图"""
        data = self.current_data.data.flatten()
        
        # 计算范围
        if self.plot_config.auto_range:
            range_min, range_max = np.min(data), np.max(data)
        else:
            range_min = self.plot_config.range_min
            range_max = self.plot_config.range_max
            
        # 计算直方图
        hist, bin_edges = np.histogram(data, 
                                     bins=self.plot_config.bins,
                                     range=(range_min, range_max))
        
        # 绘制直方图
        self.hist_data = self.axes.hist(bin_edges[:-1], 
                                      bin_edges, 
                                      weights=hist,
                                      color=self.colors['line'],
                                      alpha=0.7,
                                      edgecolor='white',
                                      linewidth=0.5)
        
    def _reshape_to_2d(self, data: np.ndarray, dimensions: list) -> Optional[np.ndarray]:
        """根据NTNDArray维度信息将数据重塑为2D数组

        Args:
            data: 原始numpy数组（可能是展平的1D）
            dimensions: 从IOC的NTNDArray dimension字段提取的真实维度列表，如 [512, 450]

        Returns:
            重塑后的2D numpy数组，失败返回None
        """
        # 情况1：数据已经是2D且非扁平
        if data.ndim == 2 and data.shape[0] > 1 and data.shape[1] > 1:
            return data

        # 展平数据用于后续reshape
        flat = data.flatten()
        total = len(flat)

        # 情况2：dimensions包含有效的多维信息（来自IOC的NTNDArray dimension字段）
        if dimensions and len(dimensions) >= 2:
            target_rows, target_cols = dimensions[0], dimensions[1]
            expected = target_rows * target_cols
            if expected == total:
                reshaped = flat.reshape(target_rows, target_cols)
                logger.info(f"[{self.plot_id}] 使用NTNDArray维度 {dimensions} reshape: {data.shape} → {reshaped.shape}")
                return reshaped
            elif expected <= total:
                # 数据多于预期维度，截取前面部分
                reshaped = flat[:expected].reshape(target_rows, target_cols)
                logger.info(f"[{self.plot_id}] 使用NTNDArray维度 {dimensions} 截取reshape: {total} → {reshaped.shape}")
                return reshaped
            else:
                logger.warning(f"[{self.plot_id}] NTNDArray维度 {dimensions} 需要 {expected} 个元素，但只有 {total} 个")

        # 情况3：dimensions只有1个维度（1D直方图），或无有效维度信息，尝试正方形回退
        side = int(np.sqrt(total))
        if side * side == total:
            reshaped = flat.reshape(side, side)
            logger.info(f"[{self.plot_id}] 回退正方形reshape: {data.shape} → {reshaped.shape}")
            return reshaped

        logger.warning(f"[{self.plot_id}] 无法将数据 ({total} 个元素) reshape为2D，"
                       f"dimensions={dimensions}")
        return None

    def _update_histogram_2d(self):
        """更新2D直方图 - X/Y位置，颜色代表能量"""
        data = self.current_data.data
        dimensions = self.current_data.dimensions
        logger.info(f"[{self.plot_id}] 2D直方图数据形状: {data.shape}, dimensions: {dimensions}")

        energy_map = self._reshape_to_2d(data, dimensions)
        if energy_map is None:
            return

        logger.info(f"[{self.plot_id}] energy_map形状: {energy_map.shape}")
        logger.info(f"[{self.plot_id}] 数据范围: min={energy_map.min()}, max={energy_map.max()}, mean={energy_map.mean():.2f}")

        # 绘制2D能量图，设置像素范围
        rows, cols = energy_map.shape
        logger.info(f"[{self.plot_id}] rows={rows}, cols={cols}")

        # 使用对数归一化来增强对比度，让亮点更明显
        from matplotlib.colors import LogNorm
        vmin = max(energy_map.min(), 1)  # 避免log(0)
        vmax = energy_map.max()

        im = self.axes.imshow(energy_map,
                            origin='lower',
                            cmap=self.cmap_name,
                            aspect='equal',  # 改为 equal 保持像素比例
                            interpolation='nearest',
                            extent=[0, cols, 0, rows],  # 设置坐标范围
                            norm=LogNorm(vmin=vmin, vmax=vmax))  # 对数归一化

        # 明确设置坐标轴范围，并禁用自动缩放
        self.axes.set_xlim(0, cols)
        self.axes.set_ylim(0, rows)
        self.axes.autoscale(enable=False)  # 禁用自动缩放

        # 保存坐标轴范围，用于draw后恢复
        self._saved_xlim = (0, cols)
        self._saved_ylim = (0, rows)

        # 验证坐标轴范围
        actual_xlim = self.axes.get_xlim()
        actual_ylim = self.axes.get_ylim()
        logger.info(f"[{self.plot_id}] 设置后的坐标轴范围: xlim={actual_xlim}, ylim={actual_ylim}")

        # 设置坐标轴标签
        self.axes.set_xlabel(f'col (0-{cols})', fontsize=10, color=self.colors['text'])
        self.axes.set_ylabel(f'row (0-{rows})', fontsize=10, color=self.colors['text'])
        self.axes.set_title(self.plot_config.title + f' - {rows}×{cols} 能量分布图',
                          fontsize=12, color=self.colors['text'])

        # 添加/更新颜色条
        if not hasattr(self, 'colorbar') or self.colorbar is None:
            self.colorbar = self.figure.colorbar(im, ax=self.axes, label='能量 (ADC值)')
            self.colorbar.ax.yaxis.label.set_color(self.colors['text'])
            self.colorbar.ax.tick_params(colors=self.colors['text'])
        else:
            self.colorbar.update_normal(im)
            
        # 添加网格以便看清像素位置
        self.axes.grid(True, color=self.colors['grid'], alpha=0.2, linestyle='--')
            
    def _update_scatter(self):
        """更新散点图"""
        data = self.current_data.data
        
        if data.ndim == 1:
            x = np.arange(len(data))
            y = data
        else:
            x = data[:, 0]
            y = data[:, 1]
            
        self.axes.scatter(x, y, 
                         c=self.colors['line'], 
                         alpha=0.6, 
                         s=20)
        
    def _update_line(self):
        """更新线图"""
        data = self.current_data.data.flatten()
        x = np.arange(len(data))
        
        if self.line is None:
            self.line, = self.axes.plot(x, data, 
                                      color=self.colors['line'], 
                                      linewidth=1)
        else:
            self.line.set_data(x, data)
            
        # 更新坐标轴范围
        self.axes.relim()
        self.axes.autoscale_view()
        
    def _update_image(self):
        """更新图像 - X/Y位置，颜色代表能量"""
        data = self.current_data.data
        dimensions = self.current_data.dimensions
        logger.info(f"[{self.plot_id}] 图像数据形状: {data.shape}, dimensions: {dimensions}")

        image_data = self._reshape_to_2d(data, dimensions)
        if image_data is None:
            return
            
        # 显示图像，设置像素范围
        rows, cols = image_data.shape
        im = self.axes.imshow(image_data, 
                            cmap=self.cmap_name,
                            aspect='equal',  # 改为 equal 保持像素比例
                            origin='lower',
                            interpolation='nearest',  # 保留像素边界，避免细柱条被模糊
                            extent=[0, cols, 0, rows])  # 设置坐标范围
        
        # 明确设置坐标轴范围，并禁用自动缩放
        self.axes.set_xlim(0, cols)
        self.axes.set_ylim(0, rows)
        self.axes.autoscale(enable=False)  # 禁用自动缩放
        
        # 保存坐标轴范围，用于draw后恢复
        self._saved_xlim = (0, cols)
        self._saved_ylim = (0, rows)
        
        # 设置坐标轴标签
        self.axes.set_xlabel(f'col (0-{cols})', fontsize=10, color=self.colors['text'])
        self.axes.set_ylabel(f'row (0-{rows})', fontsize=10, color=self.colors['text'])
        self.axes.set_title(self.plot_config.title + f' - {rows}×{cols} 探测器图像', 
                          fontsize=12, color=self.colors['text'])
        
        # 添加/更新颜色条
        if not hasattr(self, 'colorbar') or self.colorbar is None:
            self.colorbar = self.figure.colorbar(im, ax=self.axes, label='能量 (ADC值)')
            self.colorbar.ax.yaxis.label.set_color(self.colors['text'])
            self.colorbar.ax.tick_params(colors=self.colors['text'])
        else:
            self.colorbar.update_normal(im)
            
    def _reshape_to_3d(self, data: np.ndarray, dimensions: list) -> Optional[np.ndarray]:
        """根据NTNDArray维度信息将数据重塑为3D数组

        Args:
            data: 原始numpy数组（通常是展平的1D）
            dimensions: 从IOC的NTNDArray dimension字段提取的维度列表，如 [128, 128, 64]

        Returns:
            重塑后的3D numpy数组，失败返回None
        """
        # 已经是3D
        if data.ndim == 3:
            return data

        flat = data.flatten()
        total = len(flat)

        # 使用NTNDArray提供的3个维度
        if dimensions and len(dimensions) >= 3:
            d0, d1, d2 = dimensions[0], dimensions[1], dimensions[2]
            expected = d0 * d1 * d2
            if expected == total:
                reshaped = flat.reshape(d0, d1, d2)
                logger.info(f"[{self.plot_id}] 使用NTNDArray维度 {dimensions} reshape为3D: {reshaped.shape}")
                return reshaped
            elif expected <= total:
                reshaped = flat[:expected].reshape(d0, d1, d2)
                logger.info(f"[{self.plot_id}] 使用NTNDArray维度 {dimensions} 截取reshape为3D: {reshaped.shape}")
                return reshaped
            else:
                logger.warning(f"[{self.plot_id}] NTNDArray维度 {dimensions} 需要 {expected} 个元素，但只有 {total} 个")

        # 回退：尝试立方体
        side = int(round(total ** (1.0 / 3.0)))
        if side ** 3 == total:
            reshaped = flat.reshape(side, side, side)
            logger.info(f"[{self.plot_id}] 回退立方体reshape: {data.shape} → {reshaped.shape}")
            return reshaped

        logger.warning(f"[{self.plot_id}] 无法将数据 ({total} 个元素) reshape为3D，dimensions={dimensions}")
        return None

    def _update_volume_3d(self):
        """更新3D体数据的切片视图"""
        data = self.current_data.data
        dimensions = self.current_data.dimensions

        logger.info(f"[{self.plot_id}] 3D体数据形状: {data.shape}, dimensions: {dimensions}")

        # 重塑为3D
        volume = self._reshape_to_3d(data, dimensions)
        if volume is None:
            return

        self._volume_data = volume

        # 更新切片滑块范围
        max_slice = volume.shape[self._slice_axis] - 1
        self.slice_slider.blockSignals(True)
        self.slice_slider.setMaximum(max_slice)
        if self._slice_index > max_slice:
            self._slice_index = max_slice // 2
        self.slice_slider.setValue(self._slice_index)
        self.slice_slider.blockSignals(False)

        # 渲染当前切片
        self._render_slice()

    def _render_slice(self):
        """渲染当前选中的切片"""
        if self._volume_data is None:
            return

        volume = self._volume_data
        axis = self._slice_axis
        idx = self._slice_index

        # 沿指定轴取切片
        if axis == 0:
            slice_data = volume[idx, :, :]
            axis_names = ("Y (Row)", "Z (TOF)")
            slice_axis_name = "X (Col)"
        elif axis == 1:
            slice_data = volume[:, idx, :]
            axis_names = ("X (Col)", "Z (TOF)")
            slice_axis_name = "Y (Row)"
        else:  # axis == 2
            slice_data = volume[:, :, idx]
            axis_names = ("X (Col)", "Y (Row)")
            slice_axis_name = "Z (TOF)"

        rows, cols = slice_data.shape

        # 更新标签
        max_idx = volume.shape[axis] - 1
        self.slice_label.setText(f"{idx} / {max_idx}")

        # 清除并重绘
        self.axes.clear()

        from matplotlib.colors import LogNorm
        vmin = max(float(slice_data.min()), 1)
        vmax = float(slice_data.max())
        if vmax <= vmin:
            vmax = vmin + 1

        im = self.axes.imshow(slice_data,
                              origin='lower',
                              cmap=self.cmap_name,
                              aspect='equal',
                              interpolation='nearest',
                              extent=[0, cols, 0, rows],
                              norm=LogNorm(vmin=vmin, vmax=vmax))

        self.axes.set_xlim(0, cols)
        self.axes.set_ylim(0, rows)
        self.axes.autoscale(enable=False)
        self._saved_xlim = (0, cols)
        self._saved_ylim = (0, rows)

        self.axes.set_xlabel(axis_names[0], fontsize=10, color=self.colors['text'])
        self.axes.set_ylabel(axis_names[1], fontsize=10, color=self.colors['text'])
        self.axes.set_title(
            f"{self.plot_config.title} - {slice_axis_name}={idx} "
            f"({volume.shape[0]}×{volume.shape[1]}×{volume.shape[2]})",
            fontsize=12, color=self.colors['text'])

        # colorbar
        if not hasattr(self, 'colorbar') or self.colorbar is None:
            self.colorbar = self.figure.colorbar(im, ax=self.axes, label='计数')
            self.colorbar.ax.yaxis.label.set_color(self.colors['text'])
            self.colorbar.ax.tick_params(colors=self.colors['text'])
        else:
            self.colorbar.update_normal(im)

        self.axes.grid(True, color=self.colors['grid'], alpha=0.2, linestyle='--')

        # 样式
        self.axes.set_facecolor(self.colors['background'])
        self.axes.tick_params(colors=self.colors['text'])

        self.canvas.draw()

    def _on_slice_axis_changed(self, index: int):
        """切片轴变更"""
        # combo顺序: "Z (TOF)"=0 → axis=2, "Y (Row)"=1 → axis=1, "X (Col)"=2 → axis=0
        axis_map = {0: 2, 1: 1, 2: 0}
        self._slice_axis = axis_map.get(index, 2)

        if self._volume_data is not None:
            max_slice = self._volume_data.shape[self._slice_axis] - 1
            self._slice_index = min(self._slice_index, max_slice)
            self.slice_slider.blockSignals(True)
            self.slice_slider.setMaximum(max_slice)
            self.slice_slider.setValue(self._slice_index)
            self.slice_slider.blockSignals(False)
            self._render_slice()

    def _on_slice_changed(self, value: int):
        """切片索引变更"""
        self._slice_index = value
        if self._volume_data is not None:
            self._render_slice()

    def clear_plot(self):
        """清除绘图"""
        self.axes.clear()
        
        # 清除颜色条
        if hasattr(self, 'colorbar') and self.colorbar is not None:
            try:
                self.colorbar.remove()
            except (AttributeError, KeyError, ValueError):
                # 忽略颜色条删除错误
                pass
            finally:
                self.colorbar = None
            
        self.current_data = None
        self.data_history.clear()
        self.setup_plot()
        
    def reset_plot(self):
        """重置绘图"""
        self.plot_config = PlotConfig(
            plot_type=PlotType.HISTOGRAM_1D,
            title=f"Histogram {self.plot_id}",
            x_label="ADC Value",
            y_label="Counts"
        )
        
        # 重置控件
        self.bin_spin.setValue(self.plot_config.bins)
        self.range_min_spin.setValue(self.plot_config.range_min)
        self.range_max_spin.setValue(self.plot_config.range_max)
        self.auto_range_check.setChecked(self.plot_config.auto_range)
        self.log_scale_check.setChecked(self.plot_config.log_scale)
        
        self.clear_plot()
        
    def export_data(self):
        """导出数据"""
        if self.current_data is None:
            QMessageBox.warning(self, "警告", "没有数据可导出")
            return
            
        filename, _ = QFileDialog.getSaveFileName(
            self, "导出数据", "", "CSV Files (*.csv);;Text Files (*.txt)")
            
        if filename:
            try:
                # 导出数据
                if filename.endswith('.csv'):
                    np.savetxt(filename, self.current_data.data, delimiter=',')
                else:
                    np.savetxt(filename, self.current_data.data)
                    
                QMessageBox.information(self, "成功", f"数据已导出到: {filename}")
                self.data_export_requested.emit(filename)
                
            except Exception as e:
                QMessageBox.critical(self, "错误", f"导出数据失败: {str(e)}")
                
    def on_source_changed(self, source: str):
        """数据源变更处理"""
        config_update = {
            'data_source': source,
            'plot_id': self.plot_id
        }
        self.plot_config_changed.emit(config_update)
        
    def on_plot_type_changed(self, plot_type: str):
        """绘图类型变更处理"""
        type_mapping = {
            "1D Histogram": PlotType.HISTOGRAM_1D,
            "2D Histogram": PlotType.HISTOGRAM_2D,
            "Scatter Plot": PlotType.SCATTER,
            "Line Plot": PlotType.LINE,
            "Image Plot": PlotType.IMAGE,
            "3D Volume": PlotType.VOLUME_3D
        }

        if plot_type in type_mapping:
            self.plot_config.plot_type = type_mapping[plot_type]
            # 切换切片控制面板的可见性
            is_3d = (type_mapping[plot_type] == PlotType.VOLUME_3D)
            if hasattr(self, 'slice_control_group'):
                self.slice_control_group.setVisible(is_3d)
            self.update_plot()
            
    def on_bins_changed(self, bins: int):
        """Bin数变更处理"""
        self.plot_config.bins = bins
        self.update_plot()

    # 便捷方法：设置颜色映射
    def set_cmap(self, cmap_name: str):
        self.cmap_name = cmap_name
        self.update_plot()
        
    def on_range_changed(self):
        """范围变更处理"""
        self.plot_config.range_min = self.range_min_spin.value()
        self.plot_config.range_max = self.range_max_spin.value()
        self.update_plot()
        
    def on_auto_range_toggled(self, enabled: bool):
        """自动范围切换处理"""
        self.plot_config.auto_range = enabled
        
        # 启用/禁用范围控件
        self.range_min_spin.setEnabled(not enabled)
        self.range_max_spin.setEnabled(not enabled)
        
        self.update_plot()
        
    def on_log_scale_toggled(self, enabled: bool):
        """对数刻度切换处理"""
        self.plot_config.log_scale = enabled
        self.update_plot()
        
    def on_auto_update_toggled(self, enabled: bool):
        """自动更新切换处理"""
        self.auto_update = enabled
        
        if enabled:
            self.update_timer.start(1000 // self.plot_config.update_rate)
        else:
            self.update_timer.stop()
            
    def on_update_rate_changed(self, rate: int):
        """更新频率变更处理"""
        self.plot_config.update_rate = rate
        
        if self.auto_update:
            self.update_timer.setInterval(1000 // rate)
            
    def get_configuration(self) -> Dict[str, Any]:
        """获取当前配置"""
        return {
            'plot_id': self.plot_id,
            'plot_type': self.plot_config.plot_type.value,
            'title': self.plot_config.title,
            'x_label': self.plot_config.x_label,
            'y_label': self.plot_config.y_label,
            'bins': self.plot_config.bins,
            'range_min': self.plot_config.range_min,
            'range_max': self.plot_config.range_max,
            'log_scale': self.plot_config.log_scale,
            'auto_range': self.plot_config.auto_range,
            'update_rate': self.plot_config.update_rate,
            'auto_update': self.auto_update
        }
        
    def set_configuration(self, config: Dict[str, Any]):
        """设置配置"""
        if 'bins' in config:
            self.plot_config.bins = config['bins']
            self.bin_spin.setValue(config['bins'])
            
        if 'range_min' in config:
            self.plot_config.range_min = config['range_min']
            self.range_min_spin.setValue(config['range_min'])
            
        if 'range_max' in config:
            self.plot_config.range_max = config['range_max']
            self.range_max_spin.setValue(config['range_max'])
            
        if 'log_scale' in config:
            self.plot_config.log_scale = config['log_scale']
            self.log_scale_check.setChecked(config['log_scale'])
            
        if 'auto_range' in config:
            self.plot_config.auto_range = config['auto_range']
            self.auto_range_check.setChecked(config['auto_range'])
            
        if 'update_rate' in config:
            self.plot_config.update_rate = config['update_rate']
            self.rate_spin.setValue(config['update_rate'])
            
        if 'auto_update' in config:
            self.auto_update = config['auto_update']
            self.auto_update_check.setChecked(config['auto_update'])
            
        self.update_plot()


class PlotManager(QObject):
    """绘图管理器"""
    
    # 信号定义
    plot_created = pyqtSignal(str, HistPlotWidget)
    plot_closed = pyqtSignal(str)
    plot_config_changed = pyqtSignal(dict)
    
    def __init__(self):
        super().__init__()
        
        self.plots = {}  # 存储所有绘图部件
        self.plot_counter = 0
        
        # 默认配置
        self.default_config = {
            'plot_type': 'histogram_1d',
            'bins': 100,
            'auto_range': True,
            'log_scale': False,
            'update_rate': 10
        }
        
    def create_plot(self, plot_id: str = None, parent=None) -> HistPlotWidget:
        """
        创建新的绘图部件
        
        Args:
            plot_id: 绘图ID，如果为None则自动生成
            parent: 父部件
            
        Returns:
            绘图部件
        """
        if plot_id is None:
            plot_id = f"plot_{self.plot_counter}"
            self.plot_counter += 1
            
        # 创建绘图部件
        plot_widget = HistPlotWidget(parent, plot_id)
        plot_widget.set_configuration(self.default_config)
        
        # 连接信号
        plot_widget.plot_config_changed.connect(self.on_plot_config_changed)
        plot_widget.data_export_requested.connect(self.on_data_export)
        
        # 保存引用
        self.plots[plot_id] = plot_widget
        
        # 发送信号
        self.plot_created.emit(plot_id, plot_widget)
        
        logger.info(f"创建绘图部件: {plot_id}")
        return plot_widget
        
    def close_plot(self, plot_id: str) -> bool:
        """
        关闭绘图部件
        
        Args:
            plot_id: 绘图ID
            
        Returns:
            是否成功关闭
        """
        if plot_id in self.plots:
            plot_widget = self.plots[plot_id]
            plot_widget.close()
            del self.plots[plot_id]
            
            self.plot_closed.emit(plot_id)
            logger.info(f"关闭绘图部件: {plot_id}")
            return True
            
        return False
        
    def get_plot(self, plot_id: str) -> Optional[HistPlotWidget]:
        """
        获取绘图部件
        
        Args:
            plot_id: 绘图ID
            
        Returns:
            绘图部件或None
        """
        return self.plots.get(plot_id)
        
    def update_plot_data(self, plot_id: str, data: NDArrayData) -> bool:
        """
        更新绘图数据
        
        Args:
            plot_id: 绘图ID
            data: 数据
            
        Returns:
            是否成功更新
        """
        if plot_id in self.plots:
            self.plots[plot_id].set_data(data)
            return True
        return False
        
    def set_plot_configuration(self, plot_id: str, config: Dict[str, Any]) -> bool:
        """
        设置绘图配置
        
        Args:
            plot_id: 绘图ID
            config: 配置字典
            
        Returns:
            是否成功设置
        """
        if plot_id in self.plots:
            self.plots[plot_id].set_configuration(config)
            return True
        return False
        
    def get_plot_configuration(self, plot_id: str) -> Optional[Dict[str, Any]]:
        """
        获取绘图配置
        
        Args:
            plot_id: 绘图ID
            
        Returns:
            配置字典或None
        """
        if plot_id in self.plots:
            return self.plots[plot_id].get_configuration()
        return None
        
    def close_all_plots(self):
        """关闭所有绘图"""
        for plot_id in list(self.plots.keys()):
            self.close_plot(plot_id)
            
    def on_plot_config_changed(self, config: Dict[str, Any]):
        """绘图配置变更处理"""
        self.plot_config_changed.emit(config)
        
    def on_data_export(self, filename: str):
        """数据导出处理"""
        logger.info(f"数据导出: {filename}")
        
    def list_plots(self) -> List[str]:
        """
        获取所有绘图ID列表
        
        Returns:
            绘图ID列表
        """
        return list(self.plots.keys())
        
    def get_active_plots(self) -> Dict[str, HistPlotWidget]:
        """
        获取活动绘图
        
        Returns:
            活动绘图字典
        """
        return self.plots.copy()
        
    def export_all_data(self, directory: str) -> List[str]:
        """
        导出所有绘图数据
        
        Args:
            directory: 导出目录
            
        Returns:
            导出的文件列表
        """
        exported_files = []
        
        for plot_id, plot_widget in self.plots.items():
            if plot_widget.current_data is not None:
                filename = f"{directory}/{plot_id}_data.txt"
                try:
                    np.savetxt(filename, plot_widget.current_data.data)
                    exported_files.append(filename)
                except Exception as e:
                    logger.error(f"导出数据失败 {plot_id}: {e}")
                    
        return exported_files


# 全局绘图管理器实例
plot_manager = PlotManager()
