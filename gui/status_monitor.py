#!/usr/bin/env python3
"""
状态监控模块
负责监控系统状态、设备状态和DAQ状态
"""

import sys
import time
import json
from typing import Dict, List, Any, Optional, Callable
from dataclasses import dataclass, field
from enum import Enum
import threading
import queue
import logging

# 配置日志
logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

from PyQt5.QtCore import QObject, pyqtSignal, QThread, QTimer
from PyQt5.QtWidgets import (QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
                             QLabel, QProgressBar, QTableWidget, QTableWidgetItem,
                             QTabWidget, QTextEdit, QCheckBox, QPushButton)
from PyQt5.QtGui import QFont, QColor


class SystemState(Enum):
    """系统状态"""
    IDLE = "idle"
    INITIALIZING = "initializing"
    READY = "ready"
    RUNNING = "running"
    PAUSED = "paused"
    ERROR = "error"
    SHUTDOWN = "shutdown"
    
    
class DeviceState(Enum):
    """设备状态"""
    OFFLINE = "offline"
    CONNECTING = "connecting"
    ONLINE = "online"
    CONFIGURING = "configuring"
    ACTIVE = "active"
    ERROR = "error"
    
    
@dataclass
class SystemStatus:
    """系统状态信息"""
    state: SystemState = SystemState.IDLE
    timestamp: float = 0.0
    uptime: float = 0.0
    event_count: int = 0
    data_rate: float = 0.0
    buffer_usage: float = 0.0
    cpu_usage: float = 0.0
    memory_usage: float = 0.0
    error_count: int = 0
    warnings: List[str] = field(default_factory=list)
    
    
@dataclass
class DeviceStatus:
    """设备状态信息"""
    device_id: str = ""
    state: DeviceState = DeviceState.OFFLINE
    temperature: float = 0.0
    voltage: float = 0.0
    current: float = 0.0
    fpga_status: str = "unknown"
    link_status: str = "unknown"
    calibration_status: str = "unknown"
    error_flags: List[str] = field(default_factory=list)
    
    
@dataclass
class ChannelStatus:
    """通道状态信息"""
    channel_id: str = ""
    enabled: bool = False
    event_rate: float = 0.0
    threshold_level: float = 0.0
    baseline: float = 0.0
    noise_level: float = 0.0
    overflow_count: int = 0
    underflow_count: int = 0
    
    
class StatusMonitor(QObject):
    """状态监控器"""
    
    # 信号定义
    system_status_updated = pyqtSignal(SystemStatus)
    device_status_updated = pyqtSignal(str, DeviceStatus)
    channel_status_updated = pyqtSignal(str, ChannelStatus)
    alarm_triggered = pyqtSignal(str, str)  # 告警类型, 消息
    error_occurred = pyqtSignal(str)
    
    def __init__(self, update_interval: float = 1.0):
        """
        初始化状态监控器
        
        Args:
            update_interval: 更新间隔（秒）
        """
        super().__init__()
        
        self.update_interval = update_interval
        self.monitoring_active = False
        
        # 状态缓存
        self.system_status = SystemStatus()
        self.device_statuses = {}  # device_id -> DeviceStatus
        self.channel_statuses = {}  # channel_id -> ChannelStatus
        
        # 告警阈值
        self.alarm_thresholds = {
            'temperature_high': 60.0,
            'temperature_low': 0.0,
            'data_rate_high': 1000.0,
            'data_rate_low': 1.0,
            'cpu_usage_high': 80.0,
            'memory_usage_high': 90.0,
            'buffer_usage_high': 95.0,
            'voltage_high': 5.5,
            'voltage_low': 4.5,
            'error_count_threshold': 10
        }
        
        # 状态历史
        self.status_history = []
        self.max_history_size = 1000
        
        # 监控线程
        self.monitor_thread = None
        self.monitor_queue = queue.Queue()
        
        # 定时器
        self.update_timer = QTimer()
        self.update_timer.timeout.connect(self._update_status)
        
        logger.info(f"状态监控器初始化完成，更新间隔: {update_interval}s")
        
    def start_monitoring(self):
        """开始监控"""
        if self.monitoring_active:
            return
            
        self.monitoring_active = True
        self.update_timer.start(int(self.update_interval * 1000))
        
        # 启动监控线程
        self.monitor_thread = threading.Thread(target=self._monitor_loop)
        self.monitor_thread.daemon = True
        self.monitor_thread.start()
        
        logger.info("状态监控已启动")
        
    def stop_monitoring(self):
        """停止监控"""
        self.monitoring_active = False
        self.update_timer.stop()
        
        if self.monitor_thread:
            self.monitor_thread.join(timeout=5.0)
            self.monitor_thread = None
            
        logger.info("状态监控已停止")
        
    def update_system_status(self, status: SystemStatus):
        """
        更新系统状态
        
        Args:
            status: 系统状态
        """
        self.system_status = status
        
        # 检查告警
        self._check_system_alarms(status)
        
        # 添加到历史
        self._add_to_history('system', status)
        
        # 发送信号
        self.system_status_updated.emit(status)
        
    def update_device_status(self, device_id: str, status: DeviceStatus):
        """
        更新设备状态
        
        Args:
            device_id: 设备ID
            status: 设备状态
        """
        self.device_statuses[device_id] = status
        
        # 检查告警
        self._check_device_alarms(device_id, status)
        
        # 添加到历史
        self._add_to_history(f'device_{device_id}', status)
        
        # 发送信号
        self.device_status_updated.emit(device_id, status)
        
    def update_channel_status(self, channel_id: str, status: ChannelStatus):
        """
        更新通道状态
        
        Args:
            channel_id: 通道ID
            status: 通道状态
        """
        self.channel_statuses[channel_id] = status
        
        # 检查告警
        self._check_channel_alarms(channel_id, status)
        
        # 添加到历史
        self._add_to_history(f'channel_{channel_id}', status)
        
        # 发送信号
        self.channel_status_updated.emit(channel_id, status)
        
    def get_system_status(self) -> SystemStatus:
        """
        获取系统状态
        
        Returns:
            系统状态
        """
        return self.system_status
        
    def get_device_status(self, device_id: str) -> Optional[DeviceStatus]:
        """
        获取设备状态
        
        Args:
            device_id: 设备ID
            
        Returns:
            设备状态或None
        """
        return self.device_statuses.get(device_id)
        
    def get_channel_status(self, channel_id: str) -> Optional[ChannelStatus]:
        """
        获取通道状态
        
        Args:
            channel_id: 通道ID
            
        Returns:
            通道状态或None
        """
        return self.channel_statuses.get(channel_id)
        
    def get_all_device_statuses(self) -> Dict[str, DeviceStatus]:
        """
        获取所有设备状态
        
        Returns:
            设备状态字典
        """
        return self.device_statuses.copy()
        
    def get_all_channel_statuses(self) -> Dict[str, ChannelStatus]:
        """
        获取所有通道状态
        
        Returns:
            通道状态字典
        """
        return self.channel_statuses.copy()
        
    def set_alarm_threshold(self, alarm_type: str, threshold: float):
        """
        设置告警阈值
        
        Args:
            alarm_type: 告警类型
            threshold: 阈值
        """
        self.alarm_thresholds[alarm_type] = threshold
        logger.info(f"设置告警阈值: {alarm_type} = {threshold}")
        
    def get_alarm_threshold(self, alarm_type: str) -> Optional[float]:
        """
        获取告警阈值
        
        Args:
            alarm_type: 告警类型
            
        Returns:
            阈值或None
        """
        return self.alarm_thresholds.get(alarm_type)
        
    def get_status_history(self, item_type: str, item_id: str = None, 
                          time_range: float = None) -> List[Any]:
        """
        获取状态历史
        
        Args:
            item_type: 项目类型 (system, device, channel)
            item_id: 项目ID
            time_range: 时间范围（秒）
            
        Returns:
            状态历史列表
        """
        current_time = time.time()
        filtered_history = []
        
        for entry in self.status_history:
            entry_time = entry.get('timestamp', 0)
            entry_type = entry.get('type', '')
            
            # 时间过滤
            if time_range and (current_time - entry_time) > time_range:
                continue
                
            # 类型过滤
            if item_type == 'system' and entry_type == 'system':
                filtered_history.append(entry['data'])
            elif item_type == 'device' and entry_type == f'device_{item_id}':
                filtered_history.append(entry['data'])
            elif item_type == 'channel' and entry_type == f'channel_{item_id}':
                filtered_history.append(entry['data'])
                
        return filtered_history
        
    def _monitor_loop(self):
        """监控循环"""
        while self.monitoring_active:
            try:
                # 模拟状态更新
                self._simulate_status_updates()
                
                # 处理监控队列
                try:
                    item = self.monitor_queue.get(timeout=1.0)
                    self._process_monitor_item(item)
                except queue.Empty:
                    pass
                    
            except Exception as e:
                logger.error(f"监控循环错误: {e}")
                
    def _update_status(self):
        """更新状态"""
        # 这里应该从实际的DAQ系统获取状态
        # 目前使用模拟数据
        self._simulate_status_updates()
        
    def _simulate_status_updates(self):
        """模拟状态更新"""
        import random
        
        current_time = time.time()
        
        # 更新系统状态
        system_status = SystemStatus(
            state=SystemState.RUNNING,
            timestamp=current_time,
            uptime=current_time - 1000,
            event_count=random.randint(10000, 100000),
            data_rate=random.uniform(10, 500),
            buffer_usage=random.uniform(20, 80),
            cpu_usage=random.uniform(10, 70),
            memory_usage=random.uniform(30, 80),
            error_count=random.randint(0, 5),
            warnings=[]
        )
        
        self.update_system_status(system_status)
        
        # 更新设备状态
        for device_id in ['device0', 'device1']:
            device_status = DeviceStatus(
                device_id=device_id,
                state=DeviceState.ACTIVE,
                temperature=random.uniform(25, 55),
                voltage=random.uniform(4.8, 5.2),
                current=random.uniform(0.5, 2.0),
                fpga_status='configured',
                link_status='up',
                calibration_status='calibrated',
                error_flags=[]
            )
            
            self.update_device_status(device_id, device_status)
            
        # 更新通道状态
        for i in range(16):
            channel_id = f'ch{i}'
            channel_status = ChannelStatus(
                channel_id=channel_id,
                enabled=random.choice([True, False]),
                event_rate=random.uniform(0, 1000),
                threshold_level=random.uniform(0.5, 2.0),
                baseline=random.uniform(-0.1, 0.1),
                noise_level=random.uniform(0.01, 0.1),
                overflow_count=random.randint(0, 100),
                underflow_count=random.randint(0, 10)
            )
            
            self.update_channel_status(channel_id, channel_status)
            
    def _process_monitor_item(self, item: Dict[str, Any]):
        """处理监控项"""
        # 这里可以处理特定的监控任务
        pass
        
    def _check_system_alarms(self, status: SystemStatus):
        """检查系统告警"""
        # 温度告警
        if status.cpu_usage > self.alarm_thresholds['cpu_usage_high']:
            self._trigger_alarm('cpu_high', f"CPU使用率过高: {status.cpu_usage:.1f}%")
            
        if status.memory_usage > self.alarm_thresholds['memory_usage_high']:
            self._trigger_alarm('memory_high', f"内存使用率过高: {status.memory_usage:.1f}%")
            
        if status.data_rate > self.alarm_thresholds['data_rate_high']:
            self._trigger_alarm('data_rate_high', f"数据速率过高: {status.data_rate:.1f} MB/s")
            
        if status.data_rate < self.alarm_thresholds['data_rate_low']:
            self._trigger_alarm('data_rate_low', f"数据速率过低: {status.data_rate:.1f} MB/s")
            
        if status.buffer_usage > self.alarm_thresholds['buffer_usage_high']:
            self._trigger_alarm('buffer_high', f"缓冲区使用率过高: {status.buffer_usage:.1f}%")
            
        if status.error_count > self.alarm_thresholds['error_count_threshold']:
            self._trigger_alarm('error_count', f"错误计数过高: {status.error_count}")
            
    def _check_device_alarms(self, device_id: str, status: DeviceStatus):
        """检查设备告警"""
        # 温度告警
        if status.temperature > self.alarm_thresholds['temperature_high']:
            self._trigger_alarm('temperature_high', 
                              f"设备 {device_id} 温度过高: {status.temperature:.1f}°C")
            
        if status.temperature < self.alarm_thresholds['temperature_low']:
            self._trigger_alarm('temperature_low',
                              f"设备 {device_id} 温度过低: {status.temperature:.1f}°C")
            
        # 电压告警
        if status.voltage > self.alarm_thresholds['voltage_high']:
            self._trigger_alarm('voltage_high',
                              f"设备 {device_id} 电压过高: {status.voltage:.2f}V")
            
        if status.voltage < self.alarm_thresholds['voltage_low']:
            self._trigger_alarm('voltage_low',
                              f"设备 {device_id} 电压过低: {status.voltage:.2f}V")
            
        # 状态告警
        if status.state == DeviceState.ERROR:
            self._trigger_alarm('device_error',
                              f"设备 {device_id} 处于错误状态")
            
        if status.error_flags:
            self._trigger_alarm('device_error_flags',
                              f"设备 {device_id} 错误标志: {', '.join(status.error_flags)}")
            
    def _check_channel_alarms(self, channel_id: str, status: ChannelStatus):
        """检查通道告警"""
        # 事件率告警
        if status.event_rate > 5000:  # 高事件率告警
            self._trigger_alarm('channel_rate_high',
                              f"通道 {channel_id} 事件率过高: {status.event_rate:.1f} Hz")
            
        # 溢出告警
        if status.overflow_count > 100:
            self._trigger_alarm('channel_overflow',
                              f"通道 {channel_id} 溢出计数过高: {status.overflow_count}")
            
    def _trigger_alarm(self, alarm_type: str, message: str):
        """触发告警"""
        logger.warning(f"告警触发: {alarm_type} - {message}")
        self.alarm_triggered.emit(alarm_type, message)
        
    def _add_to_history(self, item_type: str, data: Any):
        """添加到历史记录"""
        entry = {
            'type': item_type,
            'timestamp': time.time(),
            'data': data
        }
        
        self.status_history.append(entry)
        
        # 限制历史记录大小
        if len(self.status_history) > self.max_history_size:
            self.status_history.pop(0)
            

class StatusDisplayWidget(QWidget):
    """状态显示部件"""
    
    def __init__(self, status_monitor: StatusMonitor, parent=None):
        """
        初始化状态显示部件
        
        Args:
            status_monitor: 状态监控器
            parent: 父部件
        """
        super().__init__(parent)
        
        self.status_monitor = status_monitor
        self.init_ui()
        self.setup_connections()
        
    def init_ui(self):
        """初始化用户界面"""
        layout = QVBoxLayout(self)
        
        # 创建标签页
        self.tab_widget = QTabWidget()
        layout.addWidget(self.tab_widget)
        
        # 系统状态页
        system_tab = self.create_system_status_tab()
        self.tab_widget.addTab(system_tab, "系统状态")
        
        # 设备状态页
        device_tab = self.create_device_status_tab()
        self.tab_widget.addTab(device_tab, "设备状态")
        
        # 通道状态页
        channel_tab = self.create_channel_status_tab()
        self.tab_widget.addTab(channel_tab, "通道状态")
        
        # 告警日志页
        alarm_tab = self.create_alarm_log_tab()
        self.tab_widget.addTab(alarm_tab, "告警日志")
        
    def create_system_status_tab(self) -> QWidget:
        """创建系统状态标签页"""
        tab = QWidget()
        layout = QVBoxLayout(tab)
        
        # 状态概览
        overview_group = QGroupBox("状态概览")
        overview_layout = QGridLayout()
        
        # 系统状态
        overview_layout.addWidget(QLabel("系统状态:"), 0, 0)
        self.system_state_label = QLabel("未知")
        self.system_state_label.setFont(QFont("Arial", 12, QFont.Bold))
        overview_layout.addWidget(self.system_state_label, 0, 1)
        
        # 运行时间
        overview_layout.addWidget(QLabel("运行时间:"), 1, 0)
        self.uptime_label = QLabel("00:00:00")
        overview_layout.addWidget(self.uptime_label, 1, 1)
        
        # 事件计数
        overview_layout.addWidget(QLabel("事件计数:"), 2, 0)
        self.event_count_label = QLabel("0")
        overview_layout.addWidget(self.event_count_label, 2, 1)
        
        # 数据速率
        overview_layout.addWidget(QLabel("数据速率:"), 3, 0)
        self.data_rate_label = QLabel("0.0 MB/s")
        overview_layout.addWidget(self.data_rate_label, 3, 1)
        
        overview_group.setLayout(overview_layout)
        layout.addWidget(overview_group)
        
        # 资源使用
        resource_group = QGroupBox("资源使用")
        resource_layout = QVBoxLayout()
        
        # CPU使用率
        cpu_layout = QHBoxLayout()
        cpu_layout.addWidget(QLabel("CPU使用率:"))
        self.cpu_progress = QProgressBar()
        self.cpu_progress.setRange(0, 100)
        self.cpu_label = QLabel("0%")
        cpu_layout.addWidget(self.cpu_progress)
        cpu_layout.addWidget(self.cpu_label)
        resource_layout.addLayout(cpu_layout)
        
        # 内存使用率
        memory_layout = QHBoxLayout()
        memory_layout.addWidget(QLabel("内存使用率:"))
        self.memory_progress = QProgressBar()
        self.memory_progress.setRange(0, 100)
        self.memory_label = QLabel("0%")
        memory_layout.addWidget(self.memory_progress)
        memory_layout.addWidget(self.memory_label)
        resource_layout.addLayout(memory_layout)
        
        # 缓冲区使用率
        buffer_layout = QHBoxLayout()
        buffer_layout.addWidget(QLabel("缓冲区使用率:"))
        self.buffer_progress = QProgressBar()
        self.buffer_progress.setRange(0, 100)
        self.buffer_label = QLabel("0%")
        buffer_layout.addWidget(self.buffer_progress)
        buffer_layout.addWidget(self.buffer_label)
        resource_layout.addLayout(buffer_layout)
        
        resource_group.setLayout(resource_layout)
        layout.addWidget(resource_group)
        
        # 错误计数
        error_group = QGroupBox("错误统计")
        error_layout = QHBoxLayout()
        error_layout.addWidget(QLabel("错误计数:"))
        self.error_count_label = QLabel("0")
        error_layout.addWidget(self.error_count_label)
        error_layout.addStretch()
        
        self.reset_errors_btn = QPushButton("重置计数")
        self.reset_errors_btn.clicked.connect(self.reset_error_count)
        error_layout.addWidget(self.reset_errors_btn)
        
        error_group.setLayout(error_layout)
        layout.addWidget(error_group)
        
        return tab
        
    def create_device_status_tab(self) -> QWidget:
        """创建设备状态标签页"""
        tab = QWidget()
        layout = QVBoxLayout(tab)
        
        # 设备状态表格
        self.device_table = QTableWidget()
        self.device_table.setColumnCount(8)
        self.device_table.setHorizontalHeaderLabels([
            "设备ID", "状态", "温度(°C)", "电压(V)", "电流(A)", 
            "FPGA状态", "链路状态", "校准状态"
        ])
        layout.addWidget(self.device_table)
        
        # 控制按钮
        control_layout = QHBoxLayout()
        self.refresh_devices_btn = QPushButton("刷新设备")
        self.refresh_devices_btn.clicked.connect(self.refresh_devices)
        control_layout.addWidget(self.refresh_devices_btn)
        
        self.configure_devices_btn = QPushButton("配置设备")
        self.configure_devices_btn.clicked.connect(self.configure_devices)
        control_layout.addWidget(self.configure_devices_btn)
        
        control_layout.addStretch()
        layout.addLayout(control_layout)
        
        return tab
        
    def create_channel_status_tab(self) -> QWidget:
        """创建通道状态标签页"""
        tab = QWidget()
        layout = QVBoxLayout(tab)
        
        # 通道状态表格
        self.channel_table = QTableWidget()
        self.channel_table.setColumnCount(8)
        self.channel_table.setHorizontalHeaderLabels([
            "通道ID", "启用", "事件率(Hz)", "阈值(V)", "基线(V)", 
            "噪声(mV)", "溢出计数", "下溢计数"
        ])
        layout.addWidget(self.channel_table)
        
        # 控制按钮
        control_layout = QHBoxLayout()
        self.refresh_channels_btn = QPushButton("刷新通道")
        self.refresh_channels_btn.clicked.connect(self.refresh_channels)
        control_layout.addWidget(self.refresh_channels_btn)
        
        self.enable_all_btn = QPushButton("启用全部")
        self.enable_all_btn.clicked.connect(self.enable_all_channels)
        control_layout.addWidget(self.enable_all_btn)
        
        self.disable_all_btn = QPushButton("禁用全部")
        self.disable_all_btn.clicked.connect(self.disable_all_channels)
        control_layout.addWidget(self.disable_all_btn)
        
        control_layout.addStretch()
        layout.addLayout(control_layout)
        
        return tab
        
    def create_alarm_log_tab(self) -> QWidget:
        """创建告警日志标签页"""
        tab = QWidget()
        layout = QVBoxLayout(tab)
        
        # 告警列表
        self.alarm_text = QTextEdit()
        self.alarm_text.setReadOnly(True)
        layout.addWidget(self.alarm_text)
        
        # 控制按钮
        control_layout = QHBoxLayout()
        self.clear_alarms_btn = QPushButton("清除告警")
        self.clear_alarms_btn.clicked.connect(self.clear_alarms)
        control_layout.addWidget(self.clear_alarms_btn)
        
        self.save_alarms_btn = QPushButton("保存日志")
        self.save_alarms_btn.clicked.connect(self.save_alarm_log)
        control_layout.addWidget(self.save_alarms_btn)
        
        control_layout.addStretch()
        layout.addLayout(control_layout)
        
        return tab
        
    def setup_connections(self):
        """设置信号连接"""
        self.status_monitor.system_status_updated.connect(self.update_system_status_display)
        self.status_monitor.device_status_updated.connect(self.update_device_status_display)
        self.status_monitor.channel_status_updated.connect(self.update_channel_status_display)
        self.status_monitor.alarm_triggered.connect(self.add_alarm)
        
    def update_system_status_display(self, status: SystemStatus):
        """更新系统状态显示"""
        # 更新状态标签
        state_text = status.state.value.upper()
        self.system_state_label.setText(state_text)
        
        # 根据状态设置颜色
        if status.state == SystemState.RUNNING:
            self.system_state_label.setStyleSheet("color: green; font-weight: bold;")
        elif status.state == SystemState.ERROR:
            self.system_state_label.setStyleSheet("color: red; font-weight: bold;")
        else:
            self.system_state_label.setStyleSheet("color: orange; font-weight: bold;")
            
        # 更新运行时间
        uptime_str = self.format_time(status.uptime)
        self.uptime_label.setText(uptime_str)
        
        # 更新事件计数
        self.event_count_label.setText(f"{status.event_count:,}")
        
        # 更新数据速率
        self.data_rate_label.setText(f"{status.data_rate:.1f} MB/s")
        
        # 更新进度条
        self.cpu_progress.setValue(int(status.cpu_usage))
        self.cpu_label.setText(f"{status.cpu_usage:.1f}%")
        
        self.memory_progress.setValue(int(status.memory_usage))
        self.memory_label.setText(f"{status.memory_usage:.1f}%")
        
        self.buffer_progress.setValue(int(status.buffer_usage))
        self.buffer_label.setText(f"{status.buffer_usage:.1f}%")
        
        # 更新错误计数
        self.error_count_label.setText(str(status.error_count))
        
    def update_device_status_display(self, device_id: str, status: DeviceStatus):
        """更新设备状态显示"""
        # 查找或创建行
        row = self.find_device_row(device_id)
        if row == -1:
            row = self.device_table.rowCount()
            self.device_table.insertRow(row)
            
        # 更新表格内容
        self.device_table.setItem(row, 0, QTableWidgetItem(device_id))
        
        state_item = QTableWidgetItem(status.state.value.upper())
        if status.state == DeviceState.ACTIVE:
            state_item.setBackground(QColor("lightgreen"))
        elif status.state == DeviceState.ERROR:
            state_item.setBackground(QColor("lightcoral"))
        else:
            state_item.setBackground(QColor("lightyellow"))
        self.device_table.setItem(row, 1, state_item)
        
        self.device_table.setItem(row, 2, QTableWidgetItem(f"{status.temperature:.1f}"))
        self.device_table.setItem(row, 3, QTableWidgetItem(f"{status.voltage:.2f}"))
        self.device_table.setItem(row, 4, QTableWidgetItem(f"{status.current:.2f}"))
        self.device_table.setItem(row, 5, QTableWidgetItem(status.fpga_status.upper()))
        self.device_table.setItem(row, 6, QTableWidgetItem(status.link_status.upper()))
        self.device_table.setItem(row, 7, QTableWidgetItem(status.calibration_status.upper()))
        
    def update_channel_status_display(self, channel_id: str, status: ChannelStatus):
        """更新通道状态显示"""
        # 查找或创建行
        row = self.find_channel_row(channel_id)
        if row == -1:
            row = self.channel_table.rowCount()
            self.channel_table.insertRow(row)
            
        # 更新表格内容
        self.channel_table.setItem(row, 0, QTableWidgetItem(channel_id))
        
        enabled_item = QTableWidgetItem("是" if status.enabled else "否")
        if status.enabled:
            enabled_item.setBackground(QColor("lightgreen"))
        else:
            enabled_item.setBackground(QColor("lightgray"))
        self.channel_table.setItem(row, 1, enabled_item)
        
        self.channel_table.setItem(row, 2, QTableWidgetItem(f"{status.event_rate:.0f}"))
        self.channel_table.setItem(row, 3, QTableWidgetItem(f"{status.threshold_level:.2f}"))
        self.channel_table.setItem(row, 4, QTableWidgetItem(f"{status.baseline:.3f}"))
        self.channel_table.setItem(row, 5, QTableWidgetItem(f"{status.noise_level*1000:.1f}"))
        self.channel_table.setItem(row, 6, QTableWidgetItem(str(status.overflow_count)))
        self.channel_table.setItem(row, 7, QTableWidgetItem(str(status.underflow_count)))
        
    def add_alarm(self, alarm_type: str, message: str):
        """添加告警"""
        timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
        alarm_text = f"[{timestamp}] {alarm_type.upper()}: {message}\n"
        
        self.alarm_text.insertPlainText(alarm_text)
        
        # 滚动到底部
        self.alarm_text.verticalScrollBar().setValue(
            self.alarm_text.verticalScrollBar().maximum())
            
    def find_device_row(self, device_id: str) -> int:
        """查找设备行"""
        for row in range(self.device_table.rowCount()):
            item = self.device_table.item(row, 0)
            if item and item.text() == device_id:
                return row
        return -1
        
    def find_channel_row(self, channel_id: str) -> int:
        """查找通道行"""
        for row in range(self.channel_table.rowCount()):
            item = self.channel_table.item(row, 0)
            if item and item.text() == channel_id:
                return row
        return -1
        
    def format_time(self, seconds: float) -> str:
        """格式化时间"""
        hours = int(seconds // 3600)
        minutes = int((seconds % 3600) // 60)
        secs = int(seconds % 60)
        return f"{hours:02d}:{minutes:02d}:{secs:02d}"
        
    def reset_error_count(self):
        """重置错误计数"""
        # 这里应该调用实际的系统接口
        logger.info("重置错误计数")
        
    def refresh_devices(self):
        """刷新设备"""
        logger.info("刷新设备状态")
        # 这里应该调用实际的设备刷新接口
        
    def configure_devices(self):
        """配置设备"""
        logger.info("配置设备")
        # 这里应该调用实际的设备配置接口
        
    def refresh_channels(self):
        """刷新通道"""
        logger.info("刷新通道状态")
        # 这里应该调用实际的通道刷新接口
        
    def enable_all_channels(self):
        """启用所有通道"""
        logger.info("启用所有通道")
        # 这里应该调用实际的通道启用接口
        
    def disable_all_channels(self):
        """禁用所有通道"""
        logger.info("禁用所有通道")
        # 这里应该调用实际的通道禁用接口
        
    def clear_alarms(self):
        """清除告警"""
        self.alarm_text.clear()
        logger.info("清除告警日志")
        
    def save_alarm_log(self):
        """保存告警日志"""
        from PyQt5.QtWidgets import QFileDialog
        
        filename, _ = QFileDialog.getSaveFileName(
            self, "保存告警日志", "", "Text Files (*.txt)")
            
        if filename:
            try:
                with open(filename, 'w', encoding='utf-8') as f:
                    f.write(self.alarm_text.toPlainText())
                logger.info(f"告警日志已保存: {filename}")
            except Exception as e:
                logger.error(f"保存告警日志失败: {e}")


# 全局状态监控器实例
status_monitor = StatusMonitor()