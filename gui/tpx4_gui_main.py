#!/usr/bin/env python3
"""
TPX4 DAQ GUI Main Application
基于PyDM的TPX4数据获取图形界面主程序
"""

import sys
import os
import json
import logging
from pathlib import Path
from PyQt5.QtWidgets import (QApplication, QMainWindow, QWidget, QVBoxLayout, 
                             QHBoxLayout, QTabWidget, QSplitter, QGroupBox,
                             QPushButton, QLabel, QLineEdit, QComboBox,
                             QCheckBox, QSpinBox, QDoubleSpinBox, QTextEdit,
                             QTreeWidget, QTreeWidgetItem, QMessageBox,
                             QFileDialog, QProgressBar, QGridLayout, QTreeWidgetItemIterator,
                             QScrollArea, QInputDialog)
from PyQt5.QtCore import Qt, QTimer, pyqtSignal, QObject
from PyQt5.QtGui import QFont, QPalette, QColor

# PyDM imports
from pydm import Display
from pydm.widgets import PyDMLineEdit, PyDMLabel, PyDMEnumComboBox
from pydm.PyQt.QtCore import QThread

# Import custom modules
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient
from plot_widget import HistPlotWidget
from status_monitor import StatusMonitor
from control_communicator import ControlCommunicator

# 配置日志
logger = logging.getLogger(__name__)

class TPX4MainWindow(QMainWindow):
    """主窗口类"""
    
    def __init__(self, host: str = None, port: int = None):
        super().__init__()
        self.setWindowTitle("TPX4 DAQ Control System")
        self.setGeometry(100, 100, 1400, 900)
        
        # 初始化核心组件
        config_path = Path(__file__).with_name("tpx4gui.json")
        self.config_manager = ConfigManager()
        self.default_config_path = config_path
        self.current_config = {}
        self.selected_channels = []
        self.active_plots = {}

        # 预加载配置
        self._load_default_config()

        # 根据配置确定 host/port
        config_network = self.current_config.get("network", {}) if isinstance(self.current_config, dict) else {}
        cfg_host = config_network.get("daq_host")
        cfg_port = config_network.get("daq_port")

        # 使用传入的 host/port 覆盖默认值
        if host is None or host == "":
            host = cfg_host or "localhost"
        if port is None:
            port = cfg_port or 8080
        self.pv_client = PvAccessClient(host=host, port=port)
        self.control_comm = ControlCommunicator(self.config_manager, self.pv_client)
        
        self.init_ui()
        self.setup_connections()

        # 根据配置刷新界面
        self._refresh_ui_from_config()
        
        # 默认不自动连接，保留手动“连接DAQ”按钮

    def auto_connect(self):
        """自动连接到DAQ系统"""
        try:
            self.pv_client.connect()
            self.connect_btn.setChecked(True)
            self.connect_btn.setText("断开连接")
            self.start_btn.setEnabled(True)
            self.stop_btn.setEnabled(True)

            # 初始化通道列表
            self.initialize_channels()

            # 订阅数据通道
            self.subscribe_data_channels()

            self.statusBar().showMessage("已连接", 3000)
        except Exception as e:
            self.statusBar().showMessage(f"自动连接失败: {str(e)}", 5000)
    
    def create_default_plot(self):
        """创建默认图床用于显示数据"""
        try:
            # 创建新的绘图窗口
            plot_widget = HistPlotWidget(parent=None, plot_id="default_plot")
            plot_widget.setWindowTitle("TPX4 数据显示")
            plot_widget.resize(1000, 700)
            plot_widget.show()

            # 保存引用
            self.active_plots["default_plot"] = plot_widget

            # 将已缓存的最新数据立即推送给新图床
            try:
                cache = self.pv_client.data_cache
                if cache:
                    for ch, cached_data in cache.items():
                        if hasattr(plot_widget, 'update_data'):
                            plot_widget.update_data(cached_data, ch)
                            break
            except Exception:
                pass

            self.statusBar().showMessage("已创建默认图床", 2000)
        except Exception as e:
            import logging
            logging.error(f"创建默认图床失败: {e}")

    def _load_default_config(self):
        """加载默认配置文件"""
        self.default_config_path = Path(__file__).with_name("tpx4gui.json")
        config = None
        if self.default_config_path.exists():
            try:
                config = self.config_manager.load_config(str(self.default_config_path))
            except Exception as e:
                logging.warning(f"加载默认配置失败，使用内置配置: {e}")
        if config is None:
            config = self.config_manager.create_default_config()
        self.current_config = config
        self._sync_selected_channels()

    def init_ui(self):
        """初始化用户界面"""
        # 创建中心部件
        central_widget = QWidget()
        self.setCentralWidget(central_widget)

        # 主布局
        main_layout = QVBoxLayout(central_widget)

        # 创建菜单栏
        self.create_menu_bar()

        # 创建工具栏
        self.create_tool_bar()

        # 创建主工作区
        self.create_main_workspace(main_layout)

        # 创建状态栏
        self.create_status_bar()

    def create_menu_bar(self):
        menubar = self.menuBar()
        file_menu = menubar.addMenu('文件')
        file_menu.addAction('加载配置', getattr(self, 'load_config', lambda: None))
        file_menu.addAction('保存配置', getattr(self, 'save_config', lambda: None))
        file_menu.addSeparator()
        file_menu.addAction('退出', self.close)
        view_menu = menubar.addMenu('视图')
        view_menu.addAction('专家模式', lambda: getattr(self, 'switch_mode', lambda *_: None)('expert'))
        view_menu.addAction('设备模式', lambda: getattr(self, 'switch_mode', lambda *_: None)('device'))
        view_menu.addAction('用户模式', lambda: getattr(self, 'switch_mode', lambda *_: None)('user'))
        tools_menu = menubar.addMenu('工具')
        tools_menu.addAction('连接设置', getattr(self, 'show_connection_settings', lambda: None))
        tools_menu.addAction('系统状态', getattr(self, 'show_system_status', lambda: None))
        tools_menu.addAction('执行序列…', getattr(self, 'exec_sequence_dialog', lambda: None))

    # 注意：create_tool_bar() 方法已移到后面（第733行左右），包含完整的工具栏定义和模拟模式复选框

    def create_main_workspace(self, main_layout):
        self.tab_widget = QTabWidget()
        main_layout.addWidget(self.tab_widget)
        self.expert_tab = ExpertModeWidget(self)
        self.tab_widget.addTab(self.expert_tab, '专家模式')
        self.device_tab = DeviceModeWidget(self)
        self.tab_widget.addTab(self.device_tab, '设备模式')
        self.user_tab = UserModeWidget(self)
        self.tab_widget.addTab(self.user_tab, '用户模式')

    def create_status_bar(self):
        self.status_bar = self.statusBar()
        self.connection_status = QLabel('未连接')
        self.status_bar.addPermanentWidget(self.connection_status)
        self.acquisition_status = QLabel('就绪')
        self.status_bar.addPermanentWidget(self.acquisition_status)

    # ===== 基本动作（确保主窗口始终可用） =====
    def load_config(self):
        filename, _ = QFileDialog.getOpenFileName(self, '加载配置', '', 'JSON Files (*.json)')
        if filename:
            try:
                self.config_manager.load_config(filename)
                self.current_config = self.config_manager.get_config()
                self._sync_selected_channels()
                self._refresh_ui_from_config()
                QMessageBox.information(self, '成功', '配置加载成功')
            except Exception as e:
                QMessageBox.critical(self, '错误', f'配置加载失败: {e}')

    def save_config(self):
        filename, _ = QFileDialog.getSaveFileName(self, '保存配置', '', 'JSON Files (*.json)')
        if filename:
            try:
                self.update_config_from_ui()
                self.config_manager.save_config(filename, self.current_config)
                QMessageBox.information(self, '成功', '配置保存成功')
            except Exception as e:
                QMessageBox.critical(self, '错误', f'配置保存失败: {e}')

    def toggle_connection(self):
        if self.connect_btn.isChecked():
            try:
                self.pv_client.connect()
                self.connect_btn.setText('断开连接')
                self.start_btn.setEnabled(True)
                self.stop_btn.setEnabled(True)

                # 初始化通道列表
                self.initialize_channels()

                # 订阅数据通道
                self.subscribe_data_channels()

                self.statusBar().showMessage('已连接并订阅数据通道', 3000)
            except Exception as e:
                QMessageBox.critical(self, '错误', f'连接失败: {e}')
                self.connect_btn.setChecked(False)
        else:
            self.pv_client.disconnect()
            self.connect_btn.setText('连接DAQ')
            self.start_btn.setEnabled(False)
            self.stop_btn.setEnabled(False)

    def start_acquisition(self):
        try:
            self.control_comm.start_acquisition()
            self.acquisition_status.setText('采集中')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'启动采集失败: {e}')

    def stop_acquisition(self):
        try:
            self.control_comm.stop_acquisition()
            self.acquisition_status.setText('已停止')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'停止采集失败: {e}')

    def setup_connections(self):
        """设置信号连接（兜底版本，避免启动期缺失）"""
        try:
            if hasattr(self.pv_client, 'connection_changed'):
                self.pv_client.connection_changed.connect(self.update_connection_status)
        except Exception:
            pass
        try:
            if hasattr(self.control_comm, 'config_sent'):
                self.control_comm.config_sent.connect(self.on_config_sent)
        except Exception:
            pass

    # ===== 配置同步（兜底版本） =====
    def update_ui_from_config(self):
        """根据当前配置刷新各页UI（兜底）"""
        try:
            if hasattr(self, 'expert_tab') and hasattr(self.expert_tab, 'set_configuration'):
                self.expert_tab.set_configuration(self.current_config)
        except Exception:
            pass
        try:
            if hasattr(self, 'device_tab') and hasattr(self.device_tab, 'set_configuration'):
                self.device_tab.set_configuration(self.current_config)
        except Exception:
            pass

    def update_config_from_ui(self):
        """从各页收集配置（兜底）"""
        try:
            if hasattr(self, 'expert_tab') and hasattr(self.expert_tab, 'get_configuration'):
                expert_config = self.expert_tab.get_configuration()
                if isinstance(expert_config, dict):
                    self.current_config.update(expert_config)
        except Exception:
            pass
        try:
            if hasattr(self, 'device_tab') and hasattr(self.device_tab, 'get_configuration'):
                device_config = self.device_tab.get_configuration()
                if isinstance(device_config, dict):
                    self.current_config.update(device_config)
        except Exception:
            pass

    def send_config(self):
        """下发配置（兜底）"""
        try:
            self.update_config_from_ui()
            self.control_comm.send_configuration(self.current_config)
            QMessageBox.information(self, '成功', '配置下发成功')
        except Exception as e:
            QMessageBox.critical(self, '错误', f'配置下发失败: {e}')

    def update_connection_status(self, connected):
        try:
            if connected:
                self.connection_status.setText('已连接')
                self.connection_status.setStyleSheet('color: green')
            else:
                self.connection_status.setText('未连接')
                self.connection_status.setStyleSheet('color: red')
        except Exception:
            pass

    def on_config_sent(self, success):
        try:
            if success:
                self.status_bar.showMessage('配置已成功发送到DAQ系统', 3000)
            else:
                self.status_bar.showMessage('配置发送失败', 3000)
        except Exception:
            pass

    def exec_sequence_dialog(self):
        """弹窗输入序列名/路径并发送 seq_command"""
        try:
            # 准备候选列表：优先从配置读取 sequences 数组，其次按设备生成 <device>.TPX.Init
            candidates = self._get_sequence_candidates()
            if not candidates:
                candidates = ['Device0.TPX.Init']
            seq, ok = QInputDialog.getItem(
                self,
                '执行序列',
                '选择或输入序列名:',
                candidates,
                0,
                True  # 可编辑，既能下拉也能手输
            )
            if not ok or not str(seq).strip():
                return
            seq = str(seq).strip()
            # 可选：按设备模式当前选择设置路由上下文
            try:
                if hasattr(self, 'device_tab') and hasattr(self.device_tab, 'device_combo'):
                    current_dev = self.device_tab.device_combo.currentText()
                    if current_dev:
                        setattr(self.control_comm, 'current_device_context', current_dev)
            except Exception:
                pass
            resp = self.control_comm._send_control_string(f'seq_command={seq}')
            msg = str(resp)
            if isinstance(resp, dict):
                status = resp.get('status', 'unknown')
                message = resp.get('message', '')
                msg = f"status={status}, message={message}"
            QMessageBox.information(self, '执行序列', f'已发送: seq_command={seq}\n响应: {msg}')
        except Exception as e:
            QMessageBox.critical(self, '执行序列', f'发送失败: {e}')

    def _get_sequence_candidates(self):
        """从配置构建序列候选列表：优先使用 config['sequences'] 列表，回退按设备生成 <device>.TPX.Init"""
        seqs = []
        cfg = self.current_config if isinstance(self.current_config, dict) else {}
        try:
            if isinstance(cfg.get('sequences'), list):
                seqs = [str(x) for x in cfg['sequences'] if isinstance(x, (str,)) and x]
            if not seqs:
                devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
                for dev in devices.keys():
                    seqs.append(f"{dev}.TPX.Init")
        except Exception:
            pass
        # 去重保持顺序
        seen = set()
        uniq = []
        for s in seqs:
            if s not in seen:
                seen.add(s)
                uniq.append(s)
        return uniq

    def show_connection_settings(self):
        """连接设置占位实现"""
        try:
            cfg = self.current_config.get('network', {}) if isinstance(self.current_config, dict) else {}
            host = cfg.get('daq_host', 'localhost')
            port = cfg.get('daq_port', 0)
            prefix = cfg.get('pv_prefix', 'TPX4')
            QMessageBox.information(self, '连接设置', f'当前全局网络:\n主机: {host}\n端口: {port}\n前缀: {prefix}')
        except Exception:
            QMessageBox.information(self, '连接设置', '暂无可用的连接信息。')

    def show_system_status(self):
        """系统状态占位实现"""
        try:
            msg = '系统状态: 运行中' if getattr(self.pv_client, 'connected', False) else '系统状态: 未连接'
            QMessageBox.information(self, '系统状态', msg)
        except Exception:
            QMessageBox.information(self, '系统状态', '无法获取系统状态。')

    def _sync_selected_channels(self):
        """根据配置同步已选通道"""
        channels_cfg = self.current_config.get('channels')
        selected = []
        if isinstance(channels_cfg, dict):
            defaults = channels_cfg.get('default_selected')
            if isinstance(defaults, list) and defaults:
                selected = defaults.copy()
            else:
                available = channels_cfg.get('available')
                if isinstance(available, list):
                    selected = available.copy()
        elif isinstance(channels_cfg, list):
            selected = channels_cfg.copy()
        self.selected_channels = selected

    def _refresh_ui_from_config(self):
        """将当前配置应用到界面"""
        self.update_ui_from_config()
        if hasattr(self, 'expert_tab'):
            self.expert_tab.populate_channels()
            if hasattr(self.expert_tab, 'populate_expert_devices'):
                self.expert_tab.populate_expert_devices()
            # 加载配置后自动填充热力图字段下拉
            if hasattr(self.expert_tab, 'refresh_available_fields'):
                try:
                    self.expert_tab.refresh_available_fields()
                except Exception:
                    pass
        if hasattr(self, 'device_tab'):
            self.device_tab.populate_devices()
            # 自动填充设备模式下的热力图字段下拉
            if hasattr(self.device_tab, 'refresh_fields_dev'):
                try:
                    self.device_tab.refresh_fields_dev()
                except Exception:
                    pass
        if hasattr(self, 'user_tab') and hasattr(self.user_tab, 'refresh_fields_user'):
            # 自动填充用户模式下的热力图字段下拉
            try:
                self.user_tab.refresh_fields_user()
            except Exception:
                pass
    def _get_visualization_prefs(self, device: str = None) -> dict:
        """读取可视化偏好（包含 available_fields/mode/fields/source）
        优先 devices.<dev>.visualization，其次全局 visualization
        """
        cfg = self.current_config if isinstance(self.current_config, dict) else {}
        vis = {}
        try:
            if device and isinstance(cfg.get('devices', {}), dict):
                dv = cfg['devices'].get(device, {})
                if isinstance(dv.get('visualization', {}), dict):
                    vis = dv['visualization']
            if (not vis) and isinstance(cfg.get('visualization', {}), dict):
                vis = cfg['visualization']
        except Exception:
            pass
        return vis or {}

    def initialize_channels(self):
        """初始化通道列表"""
        # 为专家模式添加模拟通道
        if hasattr(self, 'expert_tab'):
            self.expert_tab.populate_channels()

        # 为设备模式添加设备
        if hasattr(self, 'device_tab'):
            self.device_tab.populate_devices()

    def subscribe_data_channels(self):
        """订阅数据通道并连接到图表（按设备网络与前缀动态订阅）"""
        cfg = self.current_config if isinstance(self.current_config, dict) else {}
        devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}

        # 若未定义设备，则回退使用全局前缀
        if not devices:
            net = cfg.get('network', {}) if isinstance(cfg.get('network', {}), dict) else {}
            pv_prefix = net.get('pv_prefix', 'TPX4')
            host = net.get('daq_host')
            port = net.get('daq_port')
            # 订阅图像数据（使用后端实际发布的PV名称）
            ch = f"{pv_prefix}:Image"
            self.pv_client.subscribe_data_endpoint(ch, host, port)
            logger.info(f"订阅图像数据通道: {ch}")
        else:
            for dev_name, dev_cfg in devices.items():
                net = dev_cfg.get('network', {}) if isinstance(dev_cfg, dict) else {}
                pv_prefix = None
                host = None
                port = None
                if isinstance(net, dict):
                    pv_prefix = net.get('pv_prefix')
                    host = net.get('daq_host')
                    port = net.get('daq_port')
                # 回退到全局
                if not pv_prefix:
                    gnet = cfg.get('network', {}) if isinstance(cfg.get('network', {}), dict) else {}
                    pv_prefix = gnet.get('pv_prefix', 'TPX4')
                    host = host or gnet.get('daq_host')
                    port = port or gnet.get('daq_port')
                # 订阅图像数据（使用后端实际发布的PV名称）
                ch = f"{pv_prefix}:Image"
                self.pv_client.subscribe_data_endpoint(ch, host, port)
                logger.info(f"订阅设备 {dev_name} 的图像数据通道: {ch}")

        # 连接数据信号到处理函数（防止重复连接）
        try:
            self.pv_client.data_received.disconnect(self.on_data_received)
        except:
            pass
        self.pv_client.data_received.connect(self.on_data_received)

        # 连接状态数据
        if hasattr(self.pv_client, 'status_received'):
            try:
                self.pv_client.status_received.disconnect(self.on_status_received)
            except:
                pass
            self.pv_client.status_received.connect(self.on_status_received)

    def on_data_received(self, channel_name: str, data):
        """处理接收到的数据"""
        try:
            # 更新图表
            if hasattr(self, 'expert_tab') and hasattr(self.expert_tab, 'update_plot'):
                self.expert_tab.update_plot(channel_name, data)

            # 更新状态
            if 'STATUS' in channel_name:
                self.statusBar().showMessage(
                    f"数据更新: {channel_name} | 数据点数: {len(data.data)}", 2000
                )
        except Exception as e:
            import logging
            logging.error(f"处理数据失败: {e}")

    def on_status_received(self, status: dict):
        """接收状态字典，更新用户模式的事件数与速率"""
        try:
            if hasattr(self, 'user_tab'):
                # 尝试不同键名
                event_count = None
                data_rate = None
                for k in ('event_count', 'events', 'count', 'EventCount'):
                    if isinstance(status, dict) and k in status:
                        event_count = status.get(k)
                        break
                for k in ('data_rate', 'rate', 'MBps', 'MB/s'):
                    if isinstance(status, dict) and k in status:
                        data_rate = status.get(k)
                        break
                if event_count is not None:
                    self.user_tab.event_count_label.setText(str(event_count))
                if data_rate is not None:
                    try:
                        self.user_tab.data_rate_label.setText(f"{float(data_rate):.1f} MB/s")
                    except Exception:
                        self.user_tab.data_rate_label.setText(str(data_rate))
        except Exception:
            pass

    def create_tool_bar(self):
        """创建工具栏"""
        print("=" * 60)
        print("DEBUG: create_tool_bar() 方法开始执行")
        print("=" * 60)

        toolbar = self.addToolBar('主要工具')
        print(f"DEBUG: 工具栏对象已创建: {toolbar}")

        # 连接按钮
        self.connect_btn = QPushButton('连接DAQ')
        self.connect_btn.setCheckable(True)
        self.connect_btn.clicked.connect(self.toggle_connection)
        toolbar.addWidget(self.connect_btn)
        print(f"DEBUG: 连接按钮已添加")

        toolbar.addSeparator()

        # 模拟模式按钮
        self.enable_sim_btn = QPushButton('启用模拟')
        self.enable_sim_btn.clicked.connect(self.enable_simulation)
        self.enable_sim_btn.setToolTip('启用后端模拟数据生成模式')
        toolbar.addWidget(self.enable_sim_btn)

        self.disable_sim_btn = QPushButton('禁用模拟')
        self.disable_sim_btn.clicked.connect(self.disable_simulation)
        self.disable_sim_btn.setToolTip('禁用后端模拟数据生成模式')
        toolbar.addWidget(self.disable_sim_btn)

        # 模拟包大小设置
        toolbar.addWidget(QLabel('  包大小(KB):'))
        self.sim_packet_size_spinbox = QSpinBox()
        self.sim_packet_size_spinbox.setRange(1, 256)  # 1KB - 256KB
        self.sim_packet_size_spinbox.setValue(32)  # 默认32KB
        self.sim_packet_size_spinbox.setSuffix(' KB')
        self.sim_packet_size_spinbox.setToolTip('设置模拟数据包大小（KB）\n范围: 1-256 KB\n后端默认：32 KB\n包越大，数据速率越高')
        self.sim_packet_size_spinbox.setMaximumWidth(100)
        toolbar.addWidget(self.sim_packet_size_spinbox)

        self.set_packet_size_btn = QPushButton('设置包大小')
        self.set_packet_size_btn.clicked.connect(self.set_simulation_packet_size)
        self.set_packet_size_btn.setToolTip('应用模拟数据包大小设置')
        toolbar.addWidget(self.set_packet_size_btn)

        # 模拟包间隔设置（us）
        toolbar.addWidget(QLabel('  间隔(us):'))
        self.sim_interval_spinbox = QSpinBox()
        self.sim_interval_spinbox.setRange(0, 10_000_000)  # 0us - 10s
        self.sim_interval_spinbox.setSingleStep(1000)
        self.sim_interval_spinbox.setValue(0)  # 默认无延迟（最快）
        self.sim_interval_spinbox.setSuffix(' us')
        self.sim_interval_spinbox.setToolTip(
            '设置模拟数据包生成间隔（微秒）\n'
            '范围: 0-10000000 us\n'
            '0 表示无延迟（最快）\n'
            '注意：后端以“每个包 sleep”方式限速'
        )
        self.sim_interval_spinbox.setMaximumWidth(140)
        toolbar.addWidget(self.sim_interval_spinbox)

        self.set_interval_btn = QPushButton('设置间隔')
        self.set_interval_btn.clicked.connect(self.set_simulation_interval)
        self.set_interval_btn.setToolTip('应用模拟数据包生成间隔设置')
        toolbar.addWidget(self.set_interval_btn)

        logger.info("✅ 模拟模式按钮已创建并添加到工具栏")

        toolbar.addSeparator()

        # 配置按钮
        toolbar.addAction('加载配置', self.load_config)
        toolbar.addAction('保存配置', self.save_config)
        toolbar.addAction('下发配置', self.send_config)

        toolbar.addSeparator()

        # 控制按钮
        self.start_btn = QPushButton('开始采集')
        self.start_btn.setEnabled(False)
        self.start_btn.clicked.connect(self.start_acquisition)
        toolbar.addWidget(self.start_btn)

        self.stop_btn = QPushButton('停止采集')
        self.stop_btn.setEnabled(False)
        self.stop_btn.clicked.connect(self.stop_acquisition)
        toolbar.addWidget(self.stop_btn)

    def enable_simulation(self):
        """启用模拟模式按钮点击处理"""
        if not self.pv_client.is_connected():
            QMessageBox.warning(self, "警告", "请先连接DAQ系统")
            return

        try:
            success = self.control_comm.enable_simulation()
            if success:
                QMessageBox.information(self, "成功", "模拟模式已启用")
                logger.info("模拟模式已启用")
            else:
                QMessageBox.critical(self, "错误", "启用模拟模式失败")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"启用模拟模式失败: {str(e)}")
            logger.error(f"启用模拟模式异常: {e}")

    def disable_simulation(self):
        """禁用模拟模式按钮点击处理"""
        if not self.pv_client.is_connected():
            QMessageBox.warning(self, "警告", "请先连接DAQ系统")
            return

        try:
            success = self.control_comm.disable_simulation()
            if success:
                QMessageBox.information(self, "成功", "模拟模式已禁用")
                logger.info("模拟模式已禁用")
            else:
                QMessageBox.critical(self, "错误", "禁用模拟模式失败")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"禁用模拟模式失败: {str(e)}")
            logger.error(f"禁用模拟模式异常: {e}")

    def set_simulation_packet_size(self):
        """设置模拟数据包大小"""
        if not self.pv_client.is_connected():
            QMessageBox.warning(self, "警告", "请先连接DAQ系统")
            return

        try:
            # 获取用户设置的包大小值（KB）
            size_kb = self.sim_packet_size_spinbox.value()

            success = self.control_comm.set_simulation_packet_size(size_kb)
            if success:
                QMessageBox.information(
                    self,
                    "成功",
                    f"模拟数据包大小已设置为 {size_kb} KB\n"
                    f"包越大，数据速率越高"
                )
                logger.info(f"模拟数据包大小已设置为 {size_kb} KB")
            else:
                QMessageBox.critical(self, "错误", "设置模拟包大小失败")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"设置模拟包大小失败: {str(e)}")
            logger.error(f"设置模拟包大小异常: {e}")

    def set_simulation_interval(self):
        """设置模拟数据包生成间隔（us）"""
        if not self.pv_client.is_connected():
            QMessageBox.warning(self, "警告", "请先连接DAQ系统")
            return

        try:
            interval_us = int(self.sim_interval_spinbox.value())

            success = self.control_comm.set_simulation_interval(interval_us)
            if success:
                if interval_us == 0:
                    QMessageBox.information(self, "成功", "模拟数据包间隔已设置为 0（无延迟/最快）")
                else:
                    QMessageBox.information(
                        self,
                        "成功",
                        f"模拟数据包间隔已设置为 {interval_us} us"
                    )
                logger.info(f"模拟数据包间隔已设置为 {interval_us} us")
            else:
                QMessageBox.critical(self, "错误", "设置模拟间隔失败")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"设置模拟间隔失败: {str(e)}")
            logger.error(f"设置模拟间隔异常: {e}")


    # 注意：init_ui() 方法在第128行定义

    def create_menu_bar(self):
        """创建菜单栏"""
        menubar = self.menuBar()
        
        # 文件菜单
        file_menu = menubar.addMenu('文件')
        file_menu.addAction('加载配置', self.load_config)
        file_menu.addAction('保存配置', self.save_config)
        file_menu.addSeparator()
        file_menu.addAction('退出', self.close)
        
        # 视图菜单
        view_menu = menubar.addMenu('视图')
        view_menu.addAction('专家模式', lambda: self.switch_mode('expert'))
        view_menu.addAction('设备模式', lambda: self.switch_mode('device'))
        view_menu.addAction('用户模式', lambda: self.switch_mode('user'))
        
        # 工具菜单
        tools_menu = menubar.addMenu('工具')
        tools_menu.addAction('连接设置', self.show_connection_settings)
        tools_menu.addAction('系统状态', self.show_system_status)

    def create_main_workspace(self, main_layout):
        """创建主工作区"""
        # 创建标签页
        self.tab_widget = QTabWidget()
        main_layout.addWidget(self.tab_widget)
        
        # 专家模式界面
        self.expert_tab = ExpertModeWidget(self)
        self.tab_widget.addTab(self.expert_tab, "专家模式")
        
        # 设备模式界面
        self.device_tab = DeviceModeWidget(self)
        self.tab_widget.addTab(self.device_tab, "设备模式")
        
        # 用户模式界面
        self.user_tab = UserModeWidget(self)
        self.tab_widget.addTab(self.user_tab, "用户模式")
        
    def create_status_bar(self):
        """创建状态栏"""
        self.status_bar = self.statusBar()
        
        # 连接状态
        self.connection_status = QLabel("未连接")
        self.status_bar.addPermanentWidget(self.connection_status)
        
        # 数据采集状态
        self.acquisition_status = QLabel("就绪")
        self.status_bar.addPermanentWidget(self.acquisition_status)
        
        # 进度条
        self.progress_bar = QProgressBar()
        self.progress_bar.setVisible(False)
        self.status_bar.addPermanentWidget(self.progress_bar)
        
    def setup_connections(self):
        """设置信号连接"""
        print("DEBUG: setup_connections() 正在执行...")
        # 连接状态更新
        self.pv_client.connection_changed.connect(self.update_connection_status)
        print("DEBUG: connection_changed 信号已连接到 update_connection_status 槽")
        self.control_comm.config_sent.connect(self.on_config_sent)
        print("DEBUG: setup_connections() 完成")
        
    def switch_mode(self, mode):
        """切换工作模式"""
        if mode == 'expert':
            self.tab_widget.setCurrentWidget(self.expert_tab)
        elif mode == 'device':
            self.tab_widget.setCurrentWidget(self.device_tab)
        elif mode == 'user':
            self.tab_widget.setCurrentWidget(self.user_tab)
            
    def load_config(self):
        """加载配置文件"""
        filename, _ = QFileDialog.getOpenFileName(
            self, "加载配置", "", "JSON Files (*.json)")
        if filename:
            try:
                self.config_manager.load_config(filename)
                self.current_config = self.config_manager.get_config()
                self._sync_selected_channels()
                self._refresh_ui_from_config()
                QMessageBox.information(self, "成功", "配置加载成功")
            except Exception as e:
                QMessageBox.critical(self, "错误", f"配置加载失败: {str(e)}")
                
    def save_config(self):
        """保存配置文件"""
        filename, _ = QFileDialog.getSaveFileName(
            self, "保存配置", "", "JSON Files (*.json)")
        if filename:
            try:
                self.update_config_from_ui()
                self.config_manager.save_config(filename, self.current_config)
                QMessageBox.information(self, "成功", "配置保存成功")
            except Exception as e:
                QMessageBox.critical(self, "错误", f"配置保存失败: {str(e)}")
                
    def toggle_connection(self):
        """切换连接状态"""
        if self.connect_btn.isChecked():
            try:
                self.pv_client.connect()
                self.connect_btn.setText("断开连接")
                self.start_btn.setEnabled(True)
                self.stop_btn.setEnabled(True)

            except Exception as e:
                QMessageBox.critical(self, "错误", f"连接失败: {str(e)}")
                self.connect_btn.setChecked(False)
        else:
            self.pv_client.disconnect()
            self.connect_btn.setText("连接DAQ")
            self.start_btn.setEnabled(False)
            self.stop_btn.setEnabled(False)
            
    def start_acquisition(self):
        """开始数据采集"""
        try:
            self.control_comm.start_acquisition()
            self.acquisition_status.setText("采集中")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"启动采集失败: {str(e)}")
            
    def stop_acquisition(self):
        """停止数据采集"""
        try:
            self.control_comm.stop_acquisition()
            self.acquisition_status.setText("已停止")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"停止采集失败: {str(e)}")

    def send_config(self):
        """下发配置到DAQ系统"""
        try:
            self.update_config_from_ui()
            self.control_comm.send_configuration(self.current_config)
            QMessageBox.information(self, "成功", "配置下发成功")
        except Exception as e:
            QMessageBox.critical(self, "错误", f"配置下发失败: {str(e)}")
            
    def update_connection_status(self, connected):
        """更新连接状态"""
        print(f"DEBUG: update_connection_status() 被调用，connected={connected}")
        if connected:
            self.connection_status.setText("已连接")
            self.connection_status.setStyleSheet("color: green")
        else:
            self.connection_status.setText("未连接")
            self.connection_status.setStyleSheet("color: red")
            
    def on_config_sent(self, success):
        """配置发送完成的回调"""
        if success:
            self.status_bar.showMessage("配置已成功发送到DAQ系统", 3000)
        else:
            self.status_bar.showMessage("配置发送失败", 3000)
            
    def update_config_from_ui(self):
        """从UI更新配置"""
        # 从各个标签页收集配置信息
        expert_config = self.expert_tab.get_configuration()
        device_config = self.device_tab.get_configuration()
        
        self.current_config.update(expert_config)
        self.current_config.update(device_config)
        
    def update_ui_from_config(self):
        """根据配置更新UI"""
        # 将配置信息更新到各个标签页
        self.expert_tab.set_configuration(self.current_config)
        self.device_tab.set_configuration(self.current_config)

    def show_connection_settings(self):
        """显示连接设置对话框"""
        QMessageBox.information(self, "连接设置", "这里将显示连接设置。")

    def show_system_status(self):
        """显示系统状态对话框"""
        QMessageBox.information(self, "系统状态", "这里将显示系统状态。")


class ExpertModeWidget(QWidget):
    """专家模式界面"""
    
    def __init__(self, parent):
        super().__init__(parent)
        self.parent = parent
        self.init_ui()
        
    def init_ui(self):
        """初始化专家模式界面"""
        layout = QHBoxLayout(self)
        
        # 左侧控制面板
        left_panel = self.create_left_panel()
        layout.addWidget(left_panel, 1)
        
        # 中间配置区
        center_panel = self.create_center_panel()
        layout.addWidget(center_panel, 2)
        
        # 右侧参数显示区
        right_panel = self.create_right_panel()
        layout.addWidget(right_panel, 1)
        
    def create_left_panel(self):
        """创建左侧控制面板"""
        group = QGroupBox("通道选择")
        layout = QVBoxLayout()
        
        # 通道选择树
        self.channel_tree = QTreeWidget()
        self.channel_tree.setHeaderLabel("可用通道")
        self.channel_tree.itemChanged.connect(self.on_channel_selection_changed)
        layout.addWidget(self.channel_tree)
        
        # 全选/取消按钮
        btn_layout = QHBoxLayout()
        select_all_btn = QPushButton("全选")
        select_all_btn.clicked.connect(self.select_all_channels)
        deselect_all_btn = QPushButton("取消")
        deselect_all_btn.clicked.connect(self.deselect_all_channels)
        btn_layout.addWidget(select_all_btn)
        btn_layout.addWidget(deselect_all_btn)
        layout.addLayout(btn_layout)
        
        group.setLayout(layout)
        return group
        
    def create_center_panel(self):
        """创建中间配置区"""
        group = QGroupBox("参数配置")
        layout = QVBoxLayout()
        
        # 标签页
        config_tabs = QTabWidget()
        
        # ADC设置
        adc_tab = QWidget()
        adc_layout = QVBoxLayout()
        
        adc_layout.addWidget(QLabel("ADC范围:"))
        self.adc_range_combo = QComboBox()
        self.adc_range_combo.addItems(["±1V", "±2V", "±5V", "±10V"])
        adc_layout.addWidget(self.adc_range_combo)
        
        adc_layout.addWidget(QLabel("采样率:"))
        self.sample_rate_spin = QSpinBox()
        self.sample_rate_spin.setRange(1000, 1000000)
        self.sample_rate_spin.setSingleStep(1000)
        self.sample_rate_spin.setValue(100000)
        adc_layout.addWidget(self.sample_rate_spin)
        
        adc_tab.setLayout(adc_layout)
        config_tabs.addTab(adc_tab, "ADC设置")
        
        # 阈值设置
        threshold_tab = QWidget()
        threshold_layout = QVBoxLayout()
        
        threshold_layout.addWidget(QLabel("触发阈值:"))
        self.trigger_threshold_spin = QDoubleSpinBox()
        self.trigger_threshold_spin.setRange(0.0, 5.0)
        self.trigger_threshold_spin.setSingleStep(0.1)
        self.trigger_threshold_spin.setValue(1.0)
        threshold_layout.addWidget(self.trigger_threshold_spin)
        
        threshold_layout.addWidget(QLabel("噪声阈值:"))
        self.noise_threshold_spin = QDoubleSpinBox()
        self.noise_threshold_spin.setRange(0.0, 1.0)
        self.noise_threshold_spin.setSingleStep(0.01)
        self.noise_threshold_spin.setValue(0.1)
        threshold_layout.addWidget(self.noise_threshold_spin)
        
        threshold_tab.setLayout(threshold_layout)
        config_tabs.addTab(threshold_tab, "阈值设置")
        
        # 增益设置
        gain_tab = QWidget()
        gain_layout = QVBoxLayout()
        
        gain_layout.addWidget(QLabel("增益设置:"))
        self.gain_combo = QComboBox()
        self.gain_combo.addItems(["1x", "2x", "4x", "8x", "16x"])
        self.gain_combo.setCurrentText("1x")
        gain_layout.addWidget(self.gain_combo)
        
        gain_tab.setLayout(gain_layout)
        config_tabs.addTab(gain_tab, "增益设置")
        
        # 寄存器操作标签页
        register_tab = QWidget()
        register_layout = QVBoxLayout()
        
        # 设备选择
        device_select_layout = QHBoxLayout()
        device_select_layout.addWidget(QLabel("设备:"))
        self.expert_device_combo = QComboBox()
        # 从配置填充设备列表
        self.populate_expert_devices()
        device_select_layout.addWidget(self.expert_device_combo)
        register_layout.addLayout(device_select_layout)
        
        # 寄存器地址
        addr_layout = QHBoxLayout()
        addr_layout.addWidget(QLabel("寄存器地址:"))
        self.expert_register_addr = QLineEdit()
        self.expert_register_addr.setPlaceholderText("如: 0x1000 或 fpga0.reg.ctrl")
        addr_layout.addWidget(self.expert_register_addr)
        register_layout.addLayout(addr_layout)
        
        # 寄存器值
        value_layout = QHBoxLayout()
        value_layout.addWidget(QLabel("写入值:"))
        self.expert_register_value = QLineEdit()
        self.expert_register_value.setPlaceholderText("十进制或0x十六进制")
        value_layout.addWidget(self.expert_register_value)
        register_layout.addLayout(value_layout)
        
        # 读写按钮
        btn_layout = QHBoxLayout()
        read_btn = QPushButton("读取")
        read_btn.clicked.connect(self.expert_read_register)
        write_btn = QPushButton("写入")
        write_btn.clicked.connect(self.expert_write_register)
        btn_layout.addWidget(read_btn)
        btn_layout.addWidget(write_btn)
        register_layout.addLayout(btn_layout)
        
        # 结果显示
        self.expert_register_result = QTextEdit()
        self.expert_register_result.setReadOnly(True)
        self.expert_register_result.setPlaceholderText("寄存器操作结果...")
        self.expert_register_result.setMaximumHeight(150)
        register_layout.addWidget(self.expert_register_result)
        
        register_layout.addStretch()
        register_tab.setLayout(register_layout)
        config_tabs.addTab(register_tab, "寄存器操作")
        
        layout.addWidget(config_tabs)
        
        # 测试脉冲设置（按通道/全局）
        test_pulse_group = QGroupBox("测试脉冲")
        test_pulse_layout = QGridLayout()
        row = 0
        self.test_pulse_enable = QCheckBox("启用测试脉冲")
        test_pulse_layout.addWidget(self.test_pulse_enable, row, 0, 1, 2)
        row += 1
        test_pulse_layout.addWidget(QLabel("TP_number"), row, 0)
        self.tp_number_spin = QSpinBox()
        self.tp_number_spin.setRange(0, 100000000)
        self.tp_number_spin.setValue(10000)
        test_pulse_layout.addWidget(self.tp_number_spin, row, 1)
        row += 1
        test_pulse_layout.addWidget(QLabel("TP_period_on"), row, 0)
        self.tp_on_spin = QSpinBox()
        self.tp_on_spin.setRange(0, 100000000)
        self.tp_on_spin.setValue(1600)
        test_pulse_layout.addWidget(self.tp_on_spin, row, 1)
        row += 1
        test_pulse_layout.addWidget(QLabel("TP_period_off"), row, 0)
        self.tp_off_spin = QSpinBox()
        self.tp_off_spin.setRange(0, 100000000)
        self.tp_off_spin.setValue(18000)
        test_pulse_layout.addWidget(self.tp_off_spin, row, 1)
        
        test_pulse_group.setLayout(test_pulse_layout)
        layout.addWidget(test_pulse_group)
        
        group.setLayout(layout)
        return group
        
    def create_right_panel(self):
        """创建右侧参数显示区"""
        group = QGroupBox("配置信息")
        layout = QVBoxLayout()

        # 配置显示
        self.config_display = QTextEdit()
        self.config_display.setReadOnly(True)
        self.config_display.setMaximumHeight(200)
        layout.addWidget(QLabel("当前配置:"))
        layout.addWidget(self.config_display)

        # 通道覆盖
        overrides_group = QGroupBox("通道覆盖（为特定通道设置不同参数）")
        overrides_layout = QVBoxLayout()

        self.overrides_table = QTreeWidget()
        self.overrides_table.setHeaderLabels(["通道", "触发阈值", "增益", "TP_number", "TP_on", "TP_off"])
        overrides_layout.addWidget(self.overrides_table)

        ov_btn_layout = QHBoxLayout()
        add_ov_btn = QPushButton("添加选中通道为覆盖")
        add_ov_btn.clicked.connect(self.add_selected_overrides)
        rm_ov_btn = QPushButton("移除选中覆盖")
        rm_ov_btn.clicked.connect(self.remove_selected_overrides)
        clear_ov_btn = QPushButton("清空覆盖")
        clear_ov_btn.clicked.connect(self.clear_overrides)
        ov_btn_layout.addWidget(add_ov_btn)
        ov_btn_layout.addWidget(rm_ov_btn)
        ov_btn_layout.addWidget(clear_ov_btn)
        overrides_layout.addLayout(ov_btn_layout)

        overrides_group.setLayout(overrides_layout)
        layout.addWidget(overrides_group)

        # 图床控制
        plot_control_group = QGroupBox("图床控制")
        plot_control_layout = QVBoxLayout()
        
        self.create_plot_btn = QPushButton("创建图床")
        self.create_plot_btn.clicked.connect(self.create_plot)
        plot_control_layout.addWidget(self.create_plot_btn)
        
        self.clear_plot_btn = QPushButton("清除图床")
        self.clear_plot_btn.clicked.connect(self.clear_plots)
        plot_control_layout.addWidget(self.clear_plot_btn)

        plot_control_group.setLayout(plot_control_layout)
        layout.addWidget(plot_control_group)

        # 热力图字段选择
        heatmap_group = QGroupBox("热力图字段")
        heatmap_layout = QGridLayout()
        r = 0
        heatmap_layout.addWidget(QLabel("模式"), r, 0)
        self.hm_mode_combo = QComboBox()
        self.hm_mode_combo.addItems(["D1", "D2", "D3"])  # 0/1/2
        heatmap_layout.addWidget(self.hm_mode_combo, r, 1)
        r += 1
        heatmap_layout.addWidget(QLabel("X"), r, 0)
        self.hm_x_combo = QComboBox(); heatmap_layout.addWidget(self.hm_x_combo, r, 1); r += 1
        heatmap_layout.addWidget(QLabel("Y"), r, 0)
        self.hm_y_combo = QComboBox(); heatmap_layout.addWidget(self.hm_y_combo, r, 1); r += 1
        heatmap_layout.addWidget(QLabel("Z"), r, 0)
        self.hm_z_combo = QComboBox(); heatmap_layout.addWidget(self.hm_z_combo, r, 1); r += 1
        btn_row = QHBoxLayout()
        btn_refresh = QPushButton("刷新字段")
        btn_refresh.clicked.connect(self.refresh_available_fields)
        btn_apply = QPushButton("应用")
        btn_apply.clicked.connect(self.apply_heatmap_fields)
        btn_row.addWidget(btn_refresh); btn_row.addWidget(btn_apply); btn_row.addStretch()
        heatmap_layout.addLayout(btn_row, r, 0, 1, 2)
        heatmap_group.setLayout(heatmap_layout)
        layout.addWidget(heatmap_group)
        
        group.setLayout(layout)
        return group

    # 模拟图像功能已移除

    def refresh_available_fields(self):
        """从 <prefix>:AvailableFields 加载候选并填充下拉"""
        try:
            # 选择设备
            dev = None
            if hasattr(self, 'parent') and hasattr(self.parent, 'current_config'):
                # 设备选择来自本页的 expert_device_combo
                dev = self.expert_device_combo.currentText() if hasattr(self, 'expert_device_combo') else None
            host = port = prefix = None
            # 解析端点
            cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
            if dev and dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net = devices[dev]['network']
                host = net.get('daq_host'); port = net.get('daq_port'); prefix = net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet = cfg['network']; prefix = gnet.get('pv_prefix')
                host = host or gnet.get('daq_host'); port = port or gnet.get('daq_port')
            # 首先尝试 JSON 配置的 available_fields
            prefs = self.parent._get_visualization_prefs(dev)
            fields = []
            if isinstance(prefs.get('available_fields'), list) and prefs.get('available_fields'):
                fields = [str(x) for x in prefs['available_fields']]
            # 如需从后端拉取，或 JSON 没写，则读 PV
            if not fields or str(prefs.get('source','')).lower() != 'json':
                pv_fields = self.parent.pv_client.get_string_array(f"{prefix}:AvailableFields", host, port)
                if pv_fields:
                    fields = pv_fields
            if not fields:
                fields = ["Col", "Row", "ToT"]
            for combo in (self.hm_x_combo, self.hm_y_combo, self.hm_z_combo):
                combo.clear(); combo.addItems(fields)
            # 应用默认选中
            def_sel = prefs.get('fields', {}) if isinstance(prefs.get('fields', {}), dict) else {}
            mode = str(prefs.get('mode','D2')).upper()
            if def_sel.get('x'):
                idx = self.hm_x_combo.findText(def_sel['x']);  self.hm_x_combo.setCurrentIndex(idx if idx>=0 else 0)
            if def_sel.get('y'):
                idx = self.hm_y_combo.findText(def_sel['y']);  self.hm_y_combo.setCurrentIndex(idx if idx>=0 else 0)
            if def_sel.get('z'):
                idx = self.hm_z_combo.findText(def_sel['z']);  self.hm_z_combo.setCurrentIndex(idx if idx>=0 else 0)
            mindex = {"D1":0,"D2":1,"D3":2}.get(mode,1)
            self.hm_mode_combo.setCurrentIndex(mindex)
        except Exception:
            pass

    def apply_heatmap_fields(self):
        try:
            mode_str = self.hm_mode_combo.currentText()
            mode_map = {"D1": 0, "D2": 1, "D3": 2}
            payload = {
                "mode": mode_map.get(mode_str, 1),
                "fields": {
                    "x": self.hm_x_combo.currentText(),
                    "y": self.hm_y_combo.currentText(),
                    "z": self.hm_z_combo.currentText(),
                }
            }
            # 路由端点
            dev = self.parent.expert_device_combo.currentText() if hasattr(self, 'expert_device_combo') else None
            host = port = prefix = None
            cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
            if dev and dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net = devices[dev]['network']
                host = net.get('daq_host'); port = net.get('daq_port'); prefix = net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet = cfg['network']; prefix = gnet.get('pv_prefix')
                host = host or gnet.get('daq_host'); port = port or gnet.get('daq_port')
            ok = self.parent.pv_client.put_heatmap_config(prefix, payload, host, port)
            if ok:
                QMessageBox.information(self, "热力图字段", "已应用到后端")
            else:
                QMessageBox.critical(self, "热力图字段", "写入失败")
        except Exception as e:
            QMessageBox.critical(self, "热力图字段", f"写入异常: {e}")

    def add_selected_overrides(self):
        """将当前选中的通道添加为覆盖项"""
        existing = set()
        for i in range(self.overrides_table.topLevelItemCount()):
            existing.add(self.overrides_table.topLevelItem(i).text(0))

        for ch in self.parent.selected_channels:
            if ch in existing:
                continue
            item = QTreeWidgetItem([
                ch,
                str(self.trigger_threshold_spin.value()),
                self.gain_combo.currentText(),
                str(self.tp_number_spin.value()),
                str(self.tp_on_spin.value()),
                str(self.tp_off_spin.value())
            ])
            self.overrides_table.addTopLevelItem(item)

        self.update_config_display()

    def remove_selected_overrides(self):
        """移除表格中选中的覆盖项"""
        selected_items = self.overrides_table.selectedItems()
        for it in selected_items:
            idx = self.overrides_table.indexOfTopLevelItem(it)
            if idx >= 0:
                self.overrides_table.takeTopLevelItem(idx)
        self.update_config_display()

    def clear_overrides(self):
        """清空覆盖表"""
        self.overrides_table.clear()
        self.update_config_display()

    def populate_expert_devices(self):
        """根据配置填充专家模式设备下拉"""
        try:
            cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
            names = list(devices.keys())
            self.expert_device_combo.blockSignals(True)
            self.expert_device_combo.clear()
            if names:
                self.expert_device_combo.addItems(names)
            else:
                self.expert_device_combo.addItems(["TPX4"])  # 兜底
            self.expert_device_combo.blockSignals(False)
        except Exception:
            # 安全兜底，避免启动失败
            self.expert_device_combo.blockSignals(True)
            self.expert_device_combo.clear()
            self.expert_device_combo.addItems(["TPX4"]) 
            self.expert_device_combo.blockSignals(False)
        
    def on_channel_selection_changed(self, item, column):
        """通道选择变更处理"""
        channel_id = item.data(0, Qt.UserRole)
        if channel_id is None:
            return
        if item.checkState(0) == Qt.Checked:
            if channel_id not in self.parent.selected_channels:
                self.parent.selected_channels.append(channel_id)
        else:
            if channel_id in self.parent.selected_channels:
                self.parent.selected_channels.remove(channel_id)
                
        self.update_config_display()
        
    def select_all_channels(self):
        """选择所有通道"""
        iterator = QTreeWidgetItemIterator(self.channel_tree)
        selected = set(self.parent.selected_channels)
        while iterator.value():
            item = iterator.value()
            channel_id = item.data(0, Qt.UserRole)
            if channel_id:
                item.setCheckState(0, Qt.Checked)
                selected.add(channel_id)
            iterator += 1
        self.parent.selected_channels = list(selected)
        self.update_config_display()
        
    def deselect_all_channels(self):
        """取消所有通道选择"""
        iterator = QTreeWidgetItemIterator(self.channel_tree)
        while iterator.value():
            item = iterator.value()
            channel_id = item.data(0, Qt.UserRole)
            if channel_id:
                item.setCheckState(0, Qt.Unchecked)
            iterator += 1
        self.parent.selected_channels.clear()
        self.update_config_display()    
    def populate_channels(self):
        """填充通道列表"""
        self.channel_tree.clear()
        
        channels = self._get_channel_structure()
        channel_mapping = self._get_channel_mapping()
        selected = set(self.parent.selected_channels)
        
        for group, ch_list in channels.items():
            group_item = QTreeWidgetItem([group])
            group_item.setFlags(group_item.flags() & ~Qt.ItemIsUserCheckable)
            
            for channel_id in ch_list:
                channel_str = str(channel_id)
                display = channel_str
                if channel_str in channel_mapping:
                    display = f"{channel_str} ({channel_mapping[channel_str]})"
                channel_item = QTreeWidgetItem([display])
                channel_item.setData(0, Qt.UserRole, channel_str)
                channel_item.setFlags(channel_item.flags() | Qt.ItemIsUserCheckable)
                channel_item.setCheckState(
                    0, Qt.Checked if channel_str in selected else Qt.Unchecked
                )
                group_item.addChild(channel_item)
            
            self.channel_tree.addTopLevelItem(group_item)
        
        self.channel_tree.expandAll()

    def _get_channel_mapping(self):
        """获取通道映射信息"""
        config = self.parent.current_config or {}
        channels_cfg = config.get('channels')
        if isinstance(channels_cfg, dict):
            mapping = channels_cfg.get('mapping')
            if isinstance(mapping, dict):
                return mapping
        return {}

    def _get_channel_structure(self):
        """根据配置获取通道结构"""
        config = self.parent.current_config or {}
        structure = {}
        devices = config.get('devices')
        if isinstance(devices, dict):
            for device_name, device_cfg in devices.items():
                ch_list = device_cfg.get('channels', [])
                if isinstance(ch_list, list) and ch_list:
                    structure[device_name] = ch_list
        if not structure:
            channels_cfg = config.get('channels')
            if isinstance(channels_cfg, dict):
                available = channels_cfg.get('available', [])
                if isinstance(available, list) and available:
                    structure["Channels"] = available
            elif isinstance(channels_cfg, list) and channels_cfg:
                structure["Channels"] = channels_cfg
        if not structure:
            structure = {
                'TPX4': ['DATA', 'HIST', 'STATUS'],
                'ADC': ['CH0', 'CH1', 'CH2', 'CH3'],
                'TDC': ['T0', 'T1', 'T2', 'T3']
            }
        return structure
    def update_plot(self, channel_name: str, data):
        """更新图表显示"""
        try:
            import logging
            logger = logging.getLogger(__name__)
            logger.info(f"更新图表: channel={channel_name}, active_plots={len(self.parent.active_plots)}")
            
            # 更新活动图表
            for plot_id, plot_widget in self.parent.active_plots.items():
                logger.debug(f"更新图床 {plot_id}")
                if hasattr(plot_widget, 'update_data'):
                    plot_widget.update_data(data, channel_name)
                else:
                    logger.warning(f"图床 {plot_id} 没有 update_data 方法")
            
            # 更新配置显示，包含数据统计信息
            stats_info = f"\n\n数据统计 ({channel_name}):\n"
            stats_info += f"  数据点数: {len(data.data)}\n"
            stats_info += f"  均值: {data.attributes.get('mean', 0):.2f}\n"
            stats_info += f"  标准差: {data.attributes.get('std', 0):.2f}\n"
            stats_info += f"  时间戳: {data.timestamp:.2f}\n"
            
            current_text = self.config_display.toPlainText()
            if "数据统计" in current_text:
                parts = current_text.split("\n\n数据统计")
                self.config_display.setText(parts[0] + stats_info)
            else:
                self.config_display.append(stats_info)
                
        except Exception as e:
            import logging
            logging.error(f"更新图表失败: {e}")


        
    def update_config_display(self):
        """更新配置显示"""
        config = self.get_configuration()
        self.config_display.setText(json.dumps(config, indent=2))
        
    def create_plot(self):
        """创建图床"""
        if not self.parent.selected_channels:
            QMessageBox.warning(self, "警告", "请先选择通道")
            return

        # 创建新的绘图窗口
        plot_widget = HistPlotWidget()
        plot_widget.setWindowTitle(f"图床 - 通道 {', '.join(self.parent.selected_channels)}")
        plot_widget.show()

        # 保存引用
        plot_id = len(self.parent.active_plots)
        self.parent.active_plots[f"plot_{plot_id}"] = plot_widget

        # 将已缓存的最新数据立即推送给新图床
        self._feed_cached_data(plot_widget)

    def _feed_cached_data(self, plot_widget):
        """将 pv_client 缓存的最新数据推送给图床"""
        try:
            cache = self.parent.pv_client.data_cache
            if cache:
                for channel_name, cached_data in cache.items():
                    if hasattr(plot_widget, 'update_data'):
                        plot_widget.update_data(cached_data, channel_name)
                        import logging
                        logging.getLogger(__name__).info(
                            f"向新图床推送缓存数据: {channel_name}, {len(cached_data.data)} 个数据点")
                        break  # 推送第一个匹配的缓存帧即可
        except Exception as e:
            import logging
            logging.getLogger(__name__).debug(f"推送缓存数据失败（可忽略）: {e}")

    def clear_plots(self):
        """清除所有图床"""
        for plot in self.parent.active_plots.values():
            plot.close()
        self.parent.active_plots.clear()
        
    def expert_read_register(self):
        """专家模式-读取寄存器"""
        device = self.expert_device_combo.currentText()
        register_addr = self.expert_register_addr.text().strip()
        
        if not register_addr:
            self.expert_register_result.setText("❌ 错误: 请输入寄存器地址")
            return
        
        def on_read_complete(success, value):
            from PyQt5.QtCore import QMetaObject, Qt
            if success:
                if isinstance(value, (int, float)):
                    result_text = f"✅ 读取成功\n"
                    result_text += f"设备: {device}\n"
                    result_text += f"寄存器: {register_addr}\n"
                    result_text += f"十进制: {value}\n"
                    if isinstance(value, int):
                        result_text += f"十六进制: 0x{value:X}\n"
                        result_text += f"二进制: 0b{bin(value)[2:]:0>32s}"
                else:
                    result_text = f"✅ 读取成功\n设备: {device}\n寄存器: {register_addr}\n值: {value}"
                
                QMetaObject.invokeMethod(
                    self.expert_register_result, "setText",
                    Qt.QueuedConnection,
                    result_text
                )
            else:
                error_text = f"❌ 读取失败\n设备: {device}\n寄存器: {register_addr}\n原因: 无法获取数据"
                QMetaObject.invokeMethod(
                    self.expert_register_result, "setText",
                    Qt.QueuedConnection,
                    error_text
                )
        
        try:
            self.expert_register_result.setText(f"⏳ 正在读取寄存器 {register_addr}...")
            self.parent.control_comm.read_register(device, register_addr, on_read_complete)
        except Exception as e:
            self.expert_register_result.setText(f"❌ 读取异常: {str(e)}")
    
    def expert_write_register(self):
        """专家模式-写入寄存器"""
        device = self.expert_device_combo.currentText()
        register_addr = self.expert_register_addr.text().strip()
        value_str = self.expert_register_value.text().strip()
        
        if not register_addr:
            self.expert_register_result.setText("❌ 错误: 请输入寄存器地址")
            return
        
        if not value_str:
            self.expert_register_result.setText("❌ 错误: 请输入写入值")
            return
        
        # 解析值
        try:
            if value_str.startswith('0x') or value_str.startswith('0X'):
                value = int(value_str, 16)
            elif value_str.startswith('0b') or value_str.startswith('0B'):
                value = int(value_str, 2)
            else:
                if '.' in value_str:
                    value = float(value_str)
                else:
                    value = int(value_str)
        except ValueError as e:
            self.expert_register_result.setText(f"❌ 错误: 无法解析值 '{value_str}'\n{str(e)}")
            return
        
        def on_write_complete(success, message):
            from PyQt5.QtCore import QMetaObject, Qt
            if success:
                result_text = f"✅ 写入成功\n"
                result_text += f"设备: {device}\n"
                result_text += f"寄存器: {register_addr}\n"
                result_text += f"值: {value}"
                if isinstance(value, int):
                    result_text += f" (0x{value:X})"
                
                QMetaObject.invokeMethod(
                    self.expert_register_result, "setText",
                    Qt.QueuedConnection,
                    result_text
                )
            else:
                error_text = f"❌ 写入失败\n设备: {device}\n寄存器: {register_addr}\n原因: {message}"
                QMetaObject.invokeMethod(
                    self.expert_register_result, "setText",
                    Qt.QueuedConnection,
                    error_text
                )
        
        try:
            self.expert_register_result.setText(f"⏳ 正在写入寄存器 {register_addr} = {value}...")
            self.parent.control_comm.write_register(device, register_addr, value, on_write_complete)
        except Exception as e:
            self.expert_register_result.setText(f"❌ 写入异常: {str(e)}")
    
    def get_configuration(self):
        """获取当前配置"""
        config = {
            "mode": "expert",
            "channels": self.parent.selected_channels.copy(),
            "adc": {
                "range": self.adc_range_combo.currentText(),
                "sample_rate": self.sample_rate_spin.value()
            },
            "threshold": {
                "trigger": self.trigger_threshold_spin.value(),
                "noise": self.noise_threshold_spin.value()
            },
            "gain": self.gain_combo.currentText(),
            "test_pulse": {
                "enabled": self.test_pulse_enable.isChecked(),
                "tp_number": self.tp_number_spin.value(),
                "tp_period_on": self.tp_on_spin.value(),
                "tp_period_off": self.tp_off_spin.value()
            }
        }

        # 提取覆盖表
        overrides = {}
        for i in range(self.overrides_table.topLevelItemCount()):
            it = self.overrides_table.topLevelItem(i)
            ch = it.text(0)
            try:
                trig = float(it.text(1)) if it.text(1) else None
            except ValueError:
                trig = None
            gain = it.text(2) if it.text(2) else None
            ov = {}
            if trig is not None:
                ov['threshold'] = {'trigger': trig}
            if gain:
                ov['gain'] = gain
            # 测试脉冲三项
            def _to_int(v):
                try:
                    return int(v)
                except Exception:
                    return None
            tp_number = _to_int(it.text(3)) if it.columnCount() > 3 else None
            tp_on = _to_int(it.text(4)) if it.columnCount() > 4 else None
            tp_off = _to_int(it.text(5)) if it.columnCount() > 5 else None
            tp_block = {}
            if tp_number is not None:
                tp_block['tp_number'] = tp_number
            if tp_on is not None:
                tp_block['tp_period_on'] = tp_on
            if tp_off is not None:
                tp_block['tp_period_off'] = tp_off
            if tp_block:
                ov['test_pulse'] = tp_block
            if ov:
                overrides[ch] = ov
        
        if overrides:
            config['channel_overrides'] = overrides
        return config
        
    def set_configuration(self, config):
        """设置配置"""
        if "adc" in config:
            adc_config = config["adc"]
            if "range" in adc_config:
                self.adc_range_combo.setCurrentText(adc_config["range"])
            if "sample_rate" in adc_config:
                self.sample_rate_spin.setValue(adc_config["sample_rate"])
                
        if "threshold" in config:
            threshold_config = config["threshold"]
            if "trigger" in threshold_config:
                self.trigger_threshold_spin.setValue(threshold_config["trigger"])
            if "noise" in threshold_config:
                self.noise_threshold_spin.setValue(threshold_config["noise"])
                
        if "gain" in config:
            self.gain_combo.setCurrentText(config["gain"])
            
        if "test_pulse" in config:
            test_pulse_config = config["test_pulse"]
            if "enabled" in test_pulse_config:
                self.test_pulse_enable.setChecked(test_pulse_config["enabled"])
            if "tp_number" in test_pulse_config:
                self.tp_number_spin.setValue(int(test_pulse_config["tp_number"]))
            if "tp_period_on" in test_pulse_config:
                self.tp_on_spin.setValue(int(test_pulse_config["tp_period_on"]))
            if "tp_period_off" in test_pulse_config:
                self.tp_off_spin.setValue(int(test_pulse_config["tp_period_off"]))

        # 恢复覆盖表
        self.overrides_table.clear()
        overrides = config.get('channel_overrides', {})
        if isinstance(overrides, dict):
            for ch, ov in overrides.items():
                trig = None
                gain = None
                if isinstance(ov, dict):
                    if isinstance(ov.get('threshold'), dict):
                        trig = ov['threshold'].get('trigger')
                    gain = ov.get('gain')
                row = [str(ch), "" if trig is None else str(trig), "" if gain is None else str(gain)]
                self.overrides_table.addTopLevelItem(QTreeWidgetItem(row))


class DeviceModeWidget(QWidget):
    """设备模式界面"""
    
    def __init__(self, parent):
        super().__init__(parent)
        self.parent = parent
        self.init_ui()    
    def populate_devices(self):
        """根据当前配置填充设备/FPGA/功能下拉框"""
        cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
        devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
        functions = cfg.get('functions', {}) if isinstance(cfg.get('functions', {}), dict) else {}

        # 设备列表
        self.device_combo.blockSignals(True)
        self.device_combo.clear()
        device_names = list(devices.keys())
        if device_names:
            self.device_combo.addItems(device_names)
        self.device_combo.blockSignals(False)

        # 选择第一个设备
        current_device = self.device_combo.currentText() if self.device_combo.count() > 0 else None
        if not current_device and device_names:
            current_device = device_names[0]
            self.device_combo.setCurrentText(current_device)

        # FPGA 列表
        self._populate_fpgas_for_device(current_device, devices)

        # 功能列表
        self.function_combo.blockSignals(True)
        self.function_combo.clear()
        func_names = list(functions.keys())
        if func_names:
            self.function_combo.addItems(func_names)
        # 设备默认功能优先
        default_func = None
        if current_device and current_device in devices:
            default_func = devices[current_device].get('default_function')
        if default_func and default_func in func_names:
            self.function_combo.setCurrentText(default_func)
        elif func_names:
            self.function_combo.setCurrentText(func_names[0])
        self.function_combo.blockSignals(False)

        # 刷新参数表
        self.update_parameter_table()

    def _populate_fpgas_for_device(self, device_name, devices_cfg):
        """根据设备填充 FPGA 下拉框"""
        self.fpga_combo.blockSignals(True)
        self.fpga_combo.clear()
        if device_name and device_name in devices_cfg:
            fpga_list = devices_cfg[device_name].get('fpgas', [])
            if isinstance(fpga_list, list) and fpga_list:
                self.fpga_combo.addItems([fpga.upper() for fpga in fpga_list])
        if self.fpga_combo.count() == 0:
            self.fpga_combo.addItems(["FPGA0"])  # 兜底
        self.fpga_combo.blockSignals(False)

        
    def init_ui(self):
        """初始化设备模式界面"""
        layout = QVBoxLayout(self)
        
        # 设备选择区
        device_group = QGroupBox("设备选择")
        device_layout = QHBoxLayout()
        
        self.device_combo = QComboBox()
        self.device_combo.currentTextChanged.connect(self.on_device_changed)
        device_layout.addWidget(QLabel("选择设备:"))
        device_layout.addWidget(self.device_combo)
        
        device_group.setLayout(device_layout)
        layout.addWidget(device_group)
        
        # 功能配置区
        config_group = QGroupBox("功能配置")
        config_layout = QVBoxLayout()
        
        # FPGA选择
        fpga_layout = QHBoxLayout()
        fpga_layout.addWidget(QLabel("FPGA:"))
        self.fpga_combo = QComboBox()
        fpga_layout.addWidget(self.fpga_combo)
        config_layout.addLayout(fpga_layout)
        
        # 功能模块选择
        func_layout = QHBoxLayout()
        func_layout.addWidget(QLabel("功能模块:"))
        self.function_combo = QComboBox()
        self.function_combo.currentTextChanged.connect(self.on_function_changed)
        func_layout.addWidget(self.function_combo)
        config_layout.addLayout(func_layout)
        
        config_group.setLayout(config_layout)
        layout.addWidget(config_group)
        
        # 参数配置表格
        self.param_table = QTreeWidget()
        self.param_table.setHeaderLabels(["参数", "值", "类型", "描述"])
        self.param_table.itemChanged.connect(self.on_param_changed)
        layout.addWidget(self.param_table)
        
        # 控制按钮
        btn_layout = QHBoxLayout()
        self.init_btn = QPushButton("初始化")
        self.init_btn.clicked.connect(self.initialize_device)
        self.config_btn = QPushButton("配置")
        self.config_btn.clicked.connect(self.configure_device)
        self.start_btn = QPushButton("启动")
        self.start_btn.clicked.connect(self.start_device)
        self.stop_btn = QPushButton("停止")
        self.stop_btn.clicked.connect(self.stop_device)
        
        btn_layout.addWidget(self.init_btn)
        btn_layout.addWidget(self.config_btn)
        btn_layout.addWidget(self.start_btn)
        btn_layout.addWidget(self.stop_btn)
        
        layout.addLayout(btn_layout)
        
        # 寄存器读写区
        register_group = QGroupBox("寄存器读写")
        register_layout = QVBoxLayout()
        
        # 寄存器地址输入
        addr_layout = QHBoxLayout()
        addr_layout.addWidget(QLabel("寄存器地址:"))
        self.register_addr_input = QLineEdit()
        self.register_addr_input.setPlaceholderText("如: 0x1000 或 fpga0.reg.ctrl")
        addr_layout.addWidget(self.register_addr_input)
        register_layout.addLayout(addr_layout)
        
        # 寄存器值输入
        value_layout = QHBoxLayout()
        value_layout.addWidget(QLabel("寄存器值:"))
        self.register_value_input = QLineEdit()
        self.register_value_input.setPlaceholderText("写入的值 (十进制或0x十六进制)")
        value_layout.addWidget(self.register_value_input)
        register_layout.addLayout(value_layout)
        
        # 读写按钮
        reg_btn_layout = QHBoxLayout()
        self.read_reg_btn = QPushButton("读取寄存器")
        self.read_reg_btn.clicked.connect(self.read_register)
        self.write_reg_btn = QPushButton("写入寄存器")
        self.write_reg_btn.clicked.connect(self.write_register)
        reg_btn_layout.addWidget(self.read_reg_btn)
        reg_btn_layout.addWidget(self.write_reg_btn)
        register_layout.addLayout(reg_btn_layout)
        
        # 寄存器操作结果显示
        self.register_result = QTextEdit()
        self.register_result.setReadOnly(True)
        self.register_result.setMaximumHeight(60)
        self.register_result.setPlaceholderText("寄存器读写结果显示...")
        register_layout.addWidget(self.register_result)
        
        register_group.setLayout(register_layout)
        layout.addWidget(register_group)
        
        # 状态显示
        self.status_display = QTextEdit()
        self.status_display.setReadOnly(True)
        self.status_display.setMaximumHeight(100)
        layout.addWidget(QLabel("设备状态:"))
        layout.addWidget(self.status_display)

        # 图床控制
        plot_group = QGroupBox("图床控制")
        plot_layout = QVBoxLayout()

        plot_type_layout = QHBoxLayout()
        plot_type_layout.addWidget(QLabel("图表类型:"))
        self.plot_type_combo = QComboBox()
        self.plot_type_combo.addItems(["2D热力图", "1D能量谱", "3D体数据"])
        plot_type_layout.addWidget(self.plot_type_combo)
        plot_type_layout.addStretch()
        plot_layout.addLayout(plot_type_layout)

        plot_btn_layout = QHBoxLayout()
        self.create_plot_btn = QPushButton("创建图床")
        self.create_plot_btn.clicked.connect(self.create_plot)
        plot_btn_layout.addWidget(self.create_plot_btn)

        self.clear_plot_btn = QPushButton("关闭图床")
        self.clear_plot_btn.clicked.connect(self.clear_plots)
        plot_btn_layout.addWidget(self.clear_plot_btn)
        plot_layout.addLayout(plot_btn_layout)

        self.plot_status_label = QLabel("当前图床: 0个")
        plot_layout.addWidget(self.plot_status_label)

        plot_group.setLayout(plot_layout)
        layout.addWidget(plot_group)

        # 热力图字段（设备模式）
        hm_group = QGroupBox("热力图字段")
        hm_layout = QGridLayout()
        r = 0
        hm_layout.addWidget(QLabel("模式"), r, 0)
        self.hm_mode_dev = QComboBox(); self.hm_mode_dev.addItems(["D1","D2","D3"]) ; hm_layout.addWidget(self.hm_mode_dev, r, 1); r+=1
        hm_layout.addWidget(QLabel("X"), r, 0); self.hm_x_dev = QComboBox(); hm_layout.addWidget(self.hm_x_dev, r, 1); r+=1
        hm_layout.addWidget(QLabel("Y"), r, 0); self.hm_y_dev = QComboBox(); hm_layout.addWidget(self.hm_y_dev, r, 1); r+=1
        hm_layout.addWidget(QLabel("Z"), r, 0); self.hm_z_dev = QComboBox(); hm_layout.addWidget(self.hm_z_dev, r, 1); r+=1
        btn_row = QHBoxLayout();
        btn_ref = QPushButton("刷新字段"); btn_ref.clicked.connect(self.refresh_fields_dev); btn_row.addWidget(btn_ref)
        btn_ap = QPushButton("应用"); btn_ap.clicked.connect(self.apply_fields_dev); btn_row.addWidget(btn_ap); btn_row.addStretch();
        hm_layout.addLayout(btn_row, r, 0, 1, 2)
        hm_group.setLayout(hm_layout)
        layout.addWidget(hm_group)

        # 根据配置填充下拉框
        self.populate_devices()

    def refresh_fields_dev(self):
        try:
            dev = self.device_combo.currentText()
            cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
            host=port=prefix=None
            if dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net = devices[dev]['network']; host=net.get('daq_host'); port=net.get('daq_port'); prefix=net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet=cfg['network']; prefix=gnet.get('pv_prefix'); host=host or gnet.get('daq_host'); port=port or gnet.get('daq_port')
            prefs = self.parent._get_visualization_prefs(dev)
            fields = []
            if isinstance(prefs.get('available_fields'), list) and prefs['available_fields']:
                fields = [str(x) for x in prefs['available_fields']]
            if not fields or str(prefs.get('source','')).lower() != 'json':
                fields = self.parent.pv_client.get_string_array(f"{prefix}:AvailableFields", host, port) or fields
            if not fields:
                fields = ["Col","Row","ToT"]
            for c in (self.hm_x_dev, self.hm_y_dev, self.hm_z_dev): c.clear(); c.addItems(fields)
            # 默认选择
            defs = prefs.get('fields', {}) if isinstance(prefs.get('fields', {}), dict) else {}
            if defs.get('x'):
                i=self.hm_x_dev.findText(defs['x']); self.hm_x_dev.setCurrentIndex(i if i>=0 else 0)
            if defs.get('y'):
                i=self.hm_y_dev.findText(defs['y']); self.hm_y_dev.setCurrentIndex(i if i>=0 else 0)
            if defs.get('z'):
                i=self.hm_z_dev.findText(defs['z']); self.hm_z_dev.setCurrentIndex(i if i>=0 else 0)
            mindex={"D1":0,"D2":1,"D3":2}.get(str(prefs.get('mode','D2')).upper(),1)
            self.hm_mode_dev.setCurrentIndex(mindex)
        except Exception: pass

    def apply_fields_dev(self):
        try:
            mode_map={"D1":0,"D2":1,"D3":2}
            payload={"mode":mode_map.get(self.hm_mode_dev.currentText(),1),"fields":{"x":self.hm_x_dev.currentText(),"y":self.hm_y_dev.currentText(),"z":self.hm_z_dev.currentText()}}
            dev=self.device_combo.currentText(); cfg=self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices=cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {} ; host=port=prefix=None
            if dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net=devices[dev]['network']; host=net.get('daq_host'); port=net.get('daq_port'); prefix=net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet=cfg['network']; prefix=gnet.get('pv_prefix'); host=host or gnet.get('daq_host'); port=port or gnet.get('daq_port')
            ok=self.parent.pv_client.put_heatmap_config(prefix,payload,host,port)
            QMessageBox.information(self,"热力图字段","已应用到后端" if ok else "写入失败")
        except Exception as e:
            QMessageBox.critical(self,"热力图字段",str(e))

    def on_device_changed(self, device):
        """设备选择变更"""
        cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
        devices = cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
        self._populate_fpgas_for_device(device, devices)
        self.update_parameter_table()
        
    def on_function_changed(self, function):
        """功能模块选择变更"""
        self.update_parameter_table()
        
    def on_param_changed(self, item, column):
        """参数变更处理"""
        if column == 1:  # 值列
            param_name = item.text(0)
            param_value = item.text(1)
            self.update_device_config(param_name, param_value)
            
    def update_parameter_table(self):
        """更新参数表格"""
        self.param_table.clear()
        
        device = self.device_combo.currentText()
        function = self.function_combo.currentText()
        
        # 根据设备和功能获取参数列表
        params = self.get_device_parameters(device, function)
        
        for param in params:
            item = QTreeWidgetItem([
                param['name'],
                str(param['value']),
                param['type'],
                param['description']
            ])
            item.setFlags(item.flags() | Qt.ItemIsEditable)
            self.param_table.addTopLevelItem(item)
            
    def get_device_parameters(self, device, function):
        """从配置中获取设备参数列表（按 functions 定义）"""
        cfg = self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
        functions = cfg.get('functions', {}) if isinstance(cfg.get('functions', {}), dict) else {}

        params = []
        func_cfg = functions.get(function)
        if isinstance(func_cfg, dict):
            param_groups = func_cfg.get('parameters', {})
            if isinstance(param_groups, dict):
                for group_name, group_params in param_groups.items():
                    if isinstance(group_params, dict):
                        for pname, pdef in group_params.items():
                            ptype = pdef.get('type', 'string') if isinstance(pdef, dict) else 'string'
                            pdesc = pdef.get('description', '') if isinstance(pdef, dict) else ''
                            pval = pdef.get('default', '') if isinstance(pdef, dict) else ''
                            params.append({
                                'name': f"{group_name}.{pname}",
                                'value': pval,
                                'type': ptype,
                                'description': pdesc
                            })
        # 兜底
        if not params:
            params = [
                {'name': 'param1', 'value': 0, 'type': 'int', 'description': '参数1'},
                {'name': 'param2', 'value': 1.0, 'type': 'float', 'description': '参数2'},
                {'name': 'param3', 'value': 'default', 'type': 'string', 'description': '参数3'},
            ]
        return params
        
    def update_device_config(self, param_name, param_value):
        """更新设备配置"""
        device = self.device_combo.currentText()
        function = self.function_combo.currentText()
        
        # 构建配置路径
        config_path = f"{device.lower()}.fpga{self.fpga_combo.currentText()[-1]}.{function}"
        
        # 更新配置
        if config_path not in self.parent.current_config:
            self.parent.current_config[config_path] = {}
            
        self.parent.current_config[config_path][param_name] = param_value
        
        # 更新状态显示
        self.status_display.append(f"更新配置: {config_path}.{param_name} = {param_value}")
        
    def initialize_device(self):
        """初始化设备"""
        device = self.device_combo.currentText()
        function = self.function_combo.currentText()
        
        try:
            self.parent.control_comm.initialize_device(device, function)
            self.status_display.append(f"设备 {device} 初始化成功")
        except Exception as e:
            self.status_display.append(f"设备初始化失败: {str(e)}")
            
    def configure_device(self):
        """配置设备"""
        device = self.device_combo.currentText()
        function = self.function_combo.currentText()
        
        try:
            config_path = f"{device.lower()}.fpga{self.fpga_combo.currentText()[-1]}.{function}"
            config = self.parent.current_config.get(config_path, {})
            
            self.parent.control_comm.configure_device(device, function, config)
            self.status_display.append(f"设备 {device} 配置成功")
        except Exception as e:
            self.status_display.append(f"设备配置失败: {str(e)}")
            
    def start_device(self):
        """启动设备"""
        device = self.device_combo.currentText()
        
        try:
            self.parent.control_comm.start_device(device)
            self.status_display.append(f"设备 {device} 启动成功")
        except Exception as e:
            self.status_display.append(f"设备启动失败: {str(e)}")
            
    def stop_device(self):
        """停止设备"""
        device = self.device_combo.currentText()
        
        try:
            self.parent.control_comm.stop_device(device)
            self.status_display.append(f"设备 {device} 停止成功")
        except Exception as e:
            self.status_display.append(f"设备停止失败: {str(e)}")
    
    def read_register(self):
        """读取寄存器值"""
        device = self.device_combo.currentText()
        register_addr = self.register_addr_input.text().strip()
        
        if not register_addr:
            self.register_result.setText("❌ 错误: 请输入寄存器地址")
            return
        
        # 定义回调函数处理读取结果
        def on_read_complete(success, value):
            from PyQt5.QtCore import QMetaObject, Qt
            if success:
                # 格式化显示寄存器值
                if isinstance(value, (int, float)):
                    result_text = f"✅ 读取成功\n"
                    result_text += f"寄存器: {register_addr}\n"
                    result_text += f"十进制: {value}\n"
                    if isinstance(value, int):
                        result_text += f"十六进制: 0x{value:X}\n"
                        result_text += f"二进制: 0b{bin(value)[2:]:0>32s}"
                else:
                    result_text = f"✅ 读取成功\n寄存器: {register_addr}\n值: {value}"
                
                # 使用invokeMethod确保在主线程更新UI
                QMetaObject.invokeMethod(
                    self.register_result, "setText",
                    Qt.QueuedConnection,
                    result_text
                )
            else:
                error_text = f"❌ 读取失败\n寄存器: {register_addr}\n原因: 无法获取数据"
                QMetaObject.invokeMethod(
                    self.register_result, "setText",
                    Qt.QueuedConnection,
                    error_text
                )
        
        try:
            self.register_result.setText(f"⏳ 正在读取寄存器 {register_addr}...")
            self.parent.control_comm.read_register(device, register_addr, on_read_complete)
        except Exception as e:
            self.register_result.setText(f"❌ 读取异常: {str(e)}")
    
    def write_register(self):
        """写入寄存器值"""
        device = self.device_combo.currentText()
        register_addr = self.register_addr_input.text().strip()
        value_str = self.register_value_input.text().strip()
        
        if not register_addr:
            self.register_result.setText("❌ 错误: 请输入寄存器地址")
            return
        
        if not value_str:
            self.register_result.setText("❌ 错误: 请输入寄存器值")
            return
        
        # 解析值（支持十进制和十六进制）
        try:
            if value_str.startswith('0x') or value_str.startswith('0X'):
                value = int(value_str, 16)
            elif value_str.startswith('0b') or value_str.startswith('0B'):
                value = int(value_str, 2)
            else:
                # 尝试解析为整数或浮点数
                if '.' in value_str:
                    value = float(value_str)
                else:
                    value = int(value_str)
        except ValueError as e:
            self.register_result.setText(f"❌ 错误: 无法解析值 '{value_str}'\n{str(e)}")
            return
        
        # 定义回调函数处理写入结果
        def on_write_complete(success, message):
            from PyQt5.QtCore import QMetaObject, Qt
            if success:
                result_text = f"✅ 写入成功\n"
                result_text += f"寄存器: {register_addr}\n"
                result_text += f"值: {value}"
                if isinstance(value, int):
                    result_text += f" (0x{value:X})"
                
                QMetaObject.invokeMethod(
                    self.register_result, "setText",
                    Qt.QueuedConnection,
                    result_text
                )
            else:
                error_text = f"❌ 写入失败\n寄存器: {register_addr}\n原因: {message}"
                QMetaObject.invokeMethod(
                    self.register_result, "setText",
                    Qt.QueuedConnection,
                    error_text
                )
        
        try:
            self.register_result.setText(f"⏳ 正在写入寄存器 {register_addr} = {value}...")
            self.parent.control_comm.write_register(device, register_addr, value, on_write_complete)
        except Exception as e:
            self.register_result.setText(f"❌ 写入异常: {str(e)}")

    def create_plot(self):
        """创建图床"""
        try:
            from plot_widget import HistPlotWidget, PlotType, PlotConfig

            plot_type_text = self.plot_type_combo.currentText()
            if plot_type_text == "2D热力图":
                plot_type = PlotType.HISTOGRAM_2D
                plot_title = f"{self.device_combo.currentText()} - 2D能量分布"
            elif plot_type_text == "3D体数据":
                plot_type = PlotType.VOLUME_3D
                plot_title = f"{self.device_combo.currentText()} - 3D体数据"
            else:
                plot_type = PlotType.HISTOGRAM_1D
                plot_title = f"{self.device_combo.currentText()} - 能量谱"

            # 根据类型设置轴标签
            if plot_type == PlotType.HISTOGRAM_1D:
                x_label, y_label = "能量 (ADC)", "计数"
            elif plot_type == PlotType.VOLUME_3D:
                x_label, y_label = "X (Col)", "Y (Row)"
            else:
                x_label, y_label = "col", "row"

            plot_config = PlotConfig(
                plot_type=plot_type,
                title=plot_title,
                x_label=x_label,
                y_label=y_label,
                bins=100,
                range_min=0.0,
                range_max=4096.0,
                auto_range=False,
                log_scale=False,
                update_rate=1
            )

            plot_id = f"device_plot_{len(self.parent.active_plots)}"
            plot_widget = HistPlotWidget(parent=None, plot_id=plot_id)
            plot_widget.plot_config = plot_config
            plot_widget.setup_plot()
            plot_widget.setWindowTitle(plot_title)
            plot_widget.resize(1000, 700)
            plot_widget.show()

            self.parent.active_plots[plot_id] = plot_widget
            if "TPX4:Image" not in self.parent.selected_channels:
                self.parent.selected_channels.append("TPX4:Image")

            # 将已缓存的最新数据立即推送给新图床
            self._feed_cached_data(plot_widget)

            self.update_plot_status()
            self.status_display.append(f"已创建图床: {plot_title}")
        except Exception as e:
            import logging
            logging.error(f"设备模式创建图床失败: {e}")
            self.status_display.append(f"创建图床失败: {str(e)}")

    def _feed_cached_data(self, plot_widget):
        """将 pv_client 缓存的最新数据推送给图床"""
        try:
            cache = self.parent.pv_client.data_cache
            if cache:
                for channel_name, cached_data in cache.items():
                    if hasattr(plot_widget, 'update_data'):
                        plot_widget.update_data(cached_data, channel_name)
                        import logging
                        logging.getLogger(__name__).info(
                            f"向新图床推送缓存数据: {channel_name}, {len(cached_data.data)} 个数据点")
                        break
        except Exception as e:
            import logging
            logging.getLogger(__name__).debug(f"推送缓存数据失败（可忽略）: {e}")

    def clear_plots(self):
        """关闭所有图床"""
        try:
            for plot_id, plot_widget in list(self.parent.active_plots.items()):
                plot_widget.close()
            self.parent.active_plots.clear()
            self.update_plot_status()
            self.status_display.append("已关闭所有图床")
        except Exception as e:
            self.status_display.append(f"关闭图床失败: {str(e)}")

    def update_plot_status(self):
        """更新图床状态显示"""
        plot_count = len(self.parent.active_plots)
        self.plot_status_label.setText(f"当前图床: {plot_count}个")
            
    def get_configuration(self):
        """获取当前配置"""
        device = self.device_combo.currentText()
        function = self.function_combo.currentText()
        
        config = {
            "mode": "device",
            "device": device,
            "fpga": self.fpga_combo.currentText(),
            "function": function
        }
        
        # 添加参数配置
        config_path = f"{device.lower()}.fpga{self.fpga_combo.currentText()[-1]}.{function}"
        if config_path in self.parent.current_config:
            config[config_path] = self.parent.current_config[config_path]
            
        return config
        
    def set_configuration(self, config):
        """设置配置"""
        if "device" in config:
            self.device_combo.setCurrentText(config["device"])
        if "fpga" in config:
            self.fpga_combo.setCurrentText(config["fpga"])
        if "function" in config:
            self.function_combo.setCurrentText(config["function"])


class UserModeWidget(QWidget):
    """用户模式界面"""
    
    def __init__(self, parent):
        super().__init__(parent)
        self.parent = parent
        self.init_ui()
        
    def init_ui(self):
        """初始化用户模式界面"""
        layout = QVBoxLayout(self)
        
        # 实验信息
        exp_group = QGroupBox("实验信息")
        exp_layout = QGridLayout()
        
        exp_layout.addWidget(QLabel("实验名称:"), 0, 0)
        self.exp_name_edit = QLineEdit()
        exp_layout.addWidget(self.exp_name_edit, 0, 1)
        
        exp_layout.addWidget(QLabel("运行编号:"), 1, 0)
        self.run_id_edit = QLineEdit()
        exp_layout.addWidget(self.run_id_edit, 1, 1)
        
        exp_layout.addWidget(QLabel("操作员:"), 2, 0)
        self.operator_edit = QLineEdit()
        exp_layout.addWidget(self.operator_edit, 2, 1)
        
        exp_group.setLayout(exp_layout)
        layout.addWidget(exp_group)
        
        # 数据监测区
        monitor_group = QGroupBox("数据监测")
        monitor_layout = QVBoxLayout()
        
        # 实时数据显示
        self.data_display = QTextEdit()
        self.data_display.setReadOnly(True)
        monitor_layout.addWidget(self.data_display)
        
        # 统计信息
        stats_layout = QHBoxLayout()
        
        stats_layout.addWidget(QLabel("事件计数:"))
        self.event_count_label = QLabel("0")
        stats_layout.addWidget(self.event_count_label)
        
        stats_layout.addWidget(QLabel("数据速率:"))
        self.data_rate_label = QLabel("0 MB/s")
        stats_layout.addWidget(self.data_rate_label)
        
        stats_layout.addStretch()
        monitor_layout.addLayout(stats_layout)
        
        monitor_group.setLayout(monitor_layout)
        layout.addWidget(monitor_group)
        
        # 快速控制
        control_group = QGroupBox("快速控制")
        control_layout = QHBoxLayout()
        
        self.quick_start_btn = QPushButton("快速开始")
        self.quick_start_btn.clicked.connect(self.quick_start)
        control_layout.addWidget(self.quick_start_btn)
        
        self.quick_stop_btn = QPushButton("快速停止")
        self.quick_stop_btn.clicked.connect(self.quick_stop)
        control_layout.addWidget(self.quick_stop_btn)
        
        self.save_data_btn = QPushButton("保存数据")
        self.save_data_btn.clicked.connect(self.save_data)
        control_layout.addWidget(self.save_data_btn)
        
        control_group.setLayout(control_layout)
        layout.addWidget(control_group)
        
        # 图床控制
        plot_group = QGroupBox("图床控制")
        plot_layout = QVBoxLayout()

        # 图表类型选择
        type_layout = QHBoxLayout()
        type_layout.addWidget(QLabel("图表类型:"))
        self.plot_type_combo = QComboBox()
        self.plot_type_combo.addItems(["2D热力图", "1D能量谱", "3D体数据"])
        type_layout.addWidget(self.plot_type_combo)
        type_layout.addStretch()
        plot_layout.addLayout(type_layout)

        # 图床操作按钮
        plot_btn_layout = QHBoxLayout()

        self.create_plot_btn = QPushButton("显示图床")
        self.create_plot_btn.clicked.connect(self.create_plot)
        plot_btn_layout.addWidget(self.create_plot_btn)

        self.clear_plots_btn = QPushButton("关闭图床")
        self.clear_plots_btn.clicked.connect(self.clear_plots)
        plot_btn_layout.addWidget(self.clear_plots_btn)

        plot_layout.addLayout(plot_btn_layout)
        
        # 图床状态显示
        self.plot_status_label = QLabel("当前图床: 0个")
        plot_layout.addWidget(self.plot_status_label)
        
        plot_group.setLayout(plot_layout)
        layout.addWidget(plot_group)
        
        # 定时器更新数据显示
        self.update_timer = QTimer()
        self.update_timer.timeout.connect(self.update_data_display)
        self.update_timer.start(1000)  # 每秒更新一次
        
    def quick_start(self):
        """快速开始"""
        # 使用默认配置快速开始
        try:
            self.parent.expert_tab.select_all_channels()
            self.parent.send_config()
            self.parent.start_acquisition()
            self.data_display.append("快速开始执行成功")
        except Exception as e:
            self.data_display.append(f"快速开始失败: {str(e)}")
            
    def quick_stop(self):
        """快速停止"""
        try:
            self.parent.stop_acquisition()
            self.data_display.append("快速停止执行成功")
        except Exception as e:
            self.data_display.append(f"快速停止失败: {str(e)}")
            
    def save_data(self):
        """保存数据"""
        filename, _ = QFileDialog.getSaveFileName(
            self, "保存数据", "", "Text Files (*.txt)")
        if filename:
            try:
                # 这里应该调用数据保存接口
                self.data_display.append(f"数据保存到: {filename}")
            except Exception as e:
                self.data_display.append(f"数据保存失败: {str(e)}")
    
    def create_plot(self):
        """创建图床"""
        try:
            from plot_widget import HistPlotWidget, PlotType, PlotConfig
            
            # 根据选择的类型创建图床
            plot_type_text = self.plot_type_combo.currentText()

            if plot_type_text == "2D热力图":
                plot_type = PlotType.HISTOGRAM_2D
                plot_title = "TPX4 探测器 - 2D能量分布"
            elif plot_type_text == "3D体数据":
                plot_type = PlotType.VOLUME_3D
                plot_title = "TPX4 探测器 - 3D体数据"
            else:  # 1D能量谱
                plot_type = PlotType.HISTOGRAM_1D
                plot_title = "TPX4 探测器 - 能量谱"

            # 根据类型设置轴标签
            if plot_type == PlotType.HISTOGRAM_1D:
                x_label, y_label = "能量 (ADC)", "计数"
            elif plot_type == PlotType.VOLUME_3D:
                x_label, y_label = "X (Col)", "Y (Row)"
            else:
                x_label, y_label = "col", "row"

            # 创建图床配置
            plot_config = PlotConfig(
                plot_type=plot_type,
                title=plot_title,
                x_label=x_label,
                y_label=y_label,
                bins=100,
                range_min=0.0,
                range_max=4096.0,
                auto_range=False,
                log_scale=False,
                update_rate=1
            )
            
            # 生成唯一的图床ID
            plot_id = f"user_plot_{len(self.parent.active_plots)}"
            
            # 创建图床
            plot_widget = HistPlotWidget(parent=None, plot_id=plot_id)
            plot_widget.plot_config = plot_config
            plot_widget.setup_plot()
            plot_widget.setWindowTitle(plot_title)
            plot_widget.resize(1000, 700)
            plot_widget.show()
            
            # 添加到活动图床列表
            self.parent.active_plots[plot_id] = plot_widget

            # 自动选择TPX4:Image通道
            if "TPX4:Image" not in self.parent.selected_channels:
                self.parent.selected_channels.append("TPX4:Image")

            # 将已缓存的最新数据立即推送给新图床
            self._feed_cached_data(plot_widget)

            # 更新状态
            self.update_plot_status()
            self.data_display.append(f"已创建图床: {plot_title}")

        except Exception as e:
            import logging
            logging.error(f"创建图床失败: {e}")
            self.data_display.append(f"创建图床失败: {str(e)}")

    def _feed_cached_data(self, plot_widget):
        """将 pv_client 缓存的最新数据推送给图床"""
        try:
            cache = self.parent.pv_client.data_cache
            if cache:
                for channel_name, cached_data in cache.items():
                    if hasattr(plot_widget, 'update_data'):
                        plot_widget.update_data(cached_data, channel_name)
                        import logging
                        logging.getLogger(__name__).info(
                            f"向新图床推送缓存数据: {channel_name}, {len(cached_data.data)} 个数据点")
                        break
        except Exception as e:
            import logging
            logging.getLogger(__name__).debug(f"推送缓存数据失败（可忽略）: {e}")

    def clear_plots(self):
        """清除所有图床"""
        try:
            for plot_id, plot_widget in list(self.parent.active_plots.items()):
                plot_widget.close()

            self.parent.active_plots.clear()
            self.update_plot_status()
            self.data_display.append("已关闭所有图床")

        except Exception as e:
            self.data_display.append(f"关闭图床失败: {str(e)}")
    
    def update_plot_status(self):
        """更新图床状态显示"""
        plot_count = len(self.parent.active_plots)
        self.plot_status_label.setText(f"当前图床: {plot_count}个")
                
    def update_data_display(self):
        """更新数据显示（去除随机值；仅刷新图床状态）"""
        # 用户模式的事件数/速率改由 on_status_received(status) 驱动更新
        self.update_plot_status()

    def get_configuration(self):
        """获取当前配置"""
        return {
            "mode": "user",
            "experiment": {
                "name": self.exp_name_edit.text(),
                "run_id": self.run_id_edit.text(),
                "operator": self.operator_edit.text()
            }
        }

    def set_configuration(self, config):
        """设置配置"""
        if "experiment" in config:
            exp_config = config["experiment"]
            if "name" in exp_config:
                self.exp_name_edit.setText(exp_config["name"])
            if "run_id" in exp_config:
                self.run_id_edit.setText(exp_config["run_id"])
            if "operator" in exp_config:
                self.operator_edit.setText(exp_config["operator"])
        
        # 热力图字段（用户模式）
        hm_group = QGroupBox("热力图字段")
        hm_layout = QGridLayout()
        rr=0
        hm_layout.addWidget(QLabel("设备"), rr, 0)
        self.hm_device_user = QComboBox(); hm_layout.addWidget(self.hm_device_user, rr, 1); rr+=1
        hm_layout.addWidget(QLabel("模式"), rr, 0); self.hm_mode_user=QComboBox(); self.hm_mode_user.addItems(["D1","D2","D3"]); hm_layout.addWidget(self.hm_mode_user, rr,1); rr+=1
        hm_layout.addWidget(QLabel("X"), rr, 0); self.hm_x_user=QComboBox(); hm_layout.addWidget(self.hm_x_user, rr, 1); rr+=1
        hm_layout.addWidget(QLabel("Y"), rr, 0); self.hm_y_user=QComboBox(); hm_layout.addWidget(self.hm_y_user, rr, 1); rr+=1
        hm_layout.addWidget(QLabel("Z"), rr, 0); self.hm_z_user=QComboBox(); hm_layout.addWidget(self.hm_z_user, rr, 1); rr+=1
        rowbtn=QHBoxLayout(); btn_ref=QPushButton("刷新字段"); btn_ref.clicked.connect(self.refresh_fields_user); rowbtn.addWidget(btn_ref); btn_ap=QPushButton("应用"); btn_ap.clicked.connect(self.apply_fields_user); rowbtn.addWidget(btn_ap); rowbtn.addStretch(); hm_layout.addLayout(rowbtn, rr,0,1,2)
        hm_group.setLayout(hm_layout)
        layout.addWidget(hm_group)

        # 填充设备列表
        try:
            cfg=self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devs=list((cfg.get('devices') or {}).keys())
            self.hm_device_user.clear(); self.hm_device_user.addItems(devs if devs else ['device0'])
        except Exception:
            pass

    def refresh_fields_user(self):
        try:
            dev=self.hm_device_user.currentText()
            cfg=self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices=cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {}
            host=port=prefix=None
            if dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net=devices[dev]['network']; host=net.get('daq_host'); port=net.get('daq_port'); prefix=net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet=cfg['network']; prefix=gnet.get('pv_prefix'); host=host or gnet.get('daq_host'); port=port or gnet.get('daq_port')
            prefs=self.parent._get_visualization_prefs(dev)
            fields=[]
            if isinstance(prefs.get('available_fields'), list) and prefs['available_fields']:
                fields=[str(x) for x in prefs['available_fields']]
            if not fields or str(prefs.get('source','')).lower() != 'json':
                pvf=self.parent.pv_client.get_string_array(f"{prefix}:AvailableFields",host,port)
                if pvf: fields=pvf
            if not fields: fields=["Col","Row","ToT"]
            for c in (self.hm_x_user,self.hm_y_user,self.hm_z_user): c.clear(); c.addItems(fields)
            defs=prefs.get('fields',{}) if isinstance(prefs.get('fields',{}),dict) else {}
            if defs.get('x'):
                i=self.hm_x_user.findText(defs['x']); self.hm_x_user.setCurrentIndex(i if i>=0 else 0)
            if defs.get('y'):
                i=self.hm_y_user.findText(defs['y']); self.hm_y_user.setCurrentIndex(i if i>=0 else 0)
            if defs.get('z'):
                i=self.hm_z_user.findText(defs['z']); self.hm_z_user.setCurrentIndex(i if i>=0 else 0)
            mindex={"D1":0,"D2":1,"D3":2}.get(str(prefs.get('mode','D2')).upper(),1)
            self.hm_mode_user.setCurrentIndex(mindex)
        except Exception: pass

    def apply_fields_user(self):
        try:
            mode_map={"D1":0,"D2":1,"D3":2}
            payload={"mode":mode_map.get(self.hm_mode_user.currentText(),1),"fields":{"x":self.hm_x_user.currentText(),"y":self.hm_y_user.currentText(),"z":self.hm_z_user.currentText()}}
            dev=self.hm_device_user.currentText(); cfg=self.parent.current_config if isinstance(self.parent.current_config, dict) else {}
            devices=cfg.get('devices', {}) if isinstance(cfg.get('devices', {}), dict) else {} ; host=port=prefix=None
            if dev in devices and isinstance(devices[dev].get('network', {}), dict):
                net=devices[dev]['network']; host=net.get('daq_host'); port=net.get('daq_port'); prefix=net.get('pv_prefix')
            if not prefix and isinstance(cfg.get('network', {}), dict):
                gnet=cfg['network']; prefix=gnet.get('pv_prefix'); host=host or gnet.get('daq_host'); port=port or gnet.get('daq_port')
            ok=self.parent.pv_client.put_heatmap_config(prefix,payload,host,port)
            QMessageBox.information(self,"热力图字段","已应用到后端" if ok else "写入失败")
        except Exception as e:
            QMessageBox.critical(self,"热力图字段",str(e))

def main(host: str = None, port: int = None):
    """主函数"""
    app = QApplication(sys.argv)
    
    # 设置应用程序样式
    app.setStyle('Fusion')
    
    # 创建主窗口（带 host/port）
    window = TPX4MainWindow(host=host, port=port)
    window.show()
    
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()
