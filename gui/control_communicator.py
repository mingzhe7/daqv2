#!/usr/bin/env python3
"""
控制通讯模块
负责配置生成、下发和DAQ系统控制
"""

import sys
import json
import time
import threading
import queue
from typing import Dict, List, Any, Optional, Callable
from enum import Enum
from dataclasses import dataclass, field
import logging

from PyQt5.QtCore import QObject, pyqtSignal, QTimer, QThread, QMutex, QWaitCondition

# 导入其他模块
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient

logger = logging.getLogger(__name__)


class CommandType(Enum):
    """命令类型"""
    INITIALIZE = "initialize"
    CONFIGURE = "configure"
    START = "start"
    STOP = "stop"
    PAUSE = "pause"
    RESET = "reset"
    STATUS = "status"
    CALIBRATE = "calibrate"
    TEST = "test"
    
    
class CommandStatus(Enum):
    """命令状态"""
    PENDING = "pending"
    EXECUTING = "executing"
    COMPLETED = "completed"
    FAILED = "failed"
    TIMEOUT = "timeout"
    
    
@dataclass
class Command:
    """命令对象"""
    command_type: CommandType
    parameters: Dict[str, Any]
    timestamp: float
    command_id: str
    status: CommandStatus = CommandStatus.PENDING
    response: Any = None
    error_message: str = ""
    
    
class CommandProcessingThread(QThread):
    """命令处理线程"""
    def __init__(self, communicator):
        super().__init__()
        self.communicator = communicator
        self.running = False

    def run(self):
        self.running = True
        while self.running:
            try:
                # 从队列中获取命令，阻塞直到有命令可用
                command = self.communicator.command_queue.get(timeout=1)
                self.communicator._execute_command(command)
            except queue.Empty:
                continue
            except Exception as e:
                # 在线程中记录错误
                logger.error(f"命令处理线程错误: {e}")

    def stop(self):
        self.running = False
        self.communicator.command_condition.wakeAll()
        self.wait()


class ControlCommunicator(QObject):
    """控制通讯器"""
    
    # 信号定义
    config_sent = pyqtSignal(bool)  # 配置发送状态
    command_completed = pyqtSignal(str, bool, object)  # 命令ID, 成功状态, 响应
    status_received = pyqtSignal(dict)  # 状态数据
    error_occurred = pyqtSignal(str)  # 错误消息
    
    def __init__(self, config_manager: ConfigManager, pv_client: PvAccessClient):
        """
        初始化控制通讯器
        
        Args:
            config_manager: 配置管理器
            pv_client: pvAccess客户端
        """
        super().__init__()
        
        self.config_manager = config_manager
        self.pv_client = pv_client
        
        # 命令队列
        self.command_queue = queue.Queue()
        self.command_mutex = QMutex()
        self.command_condition = QWaitCondition()

        # 活动命令字典
        self.active_commands = {}

        # 回调函数字典
        self.callbacks = {
            'command_completed': [],
            'config_sent': [],
            'status_received': [],
            'error': []
        }

        # 命令超时设置
        self.command_timeout = 30.0

        # 运行状态
        self.running = False

        # 启动命令处理线程
        self.processing_thread = CommandProcessingThread(self)
        self.processing_thread.start()

        logger.info("控制通讯器初始化完成")
        
    def start(self):
        """启动控制通讯器"""
        if self.running:
            return
            
        self.running = True
        self.command_thread = threading.Thread(target=self._command_loop)
        self.command_thread.daemon = True
        self.command_thread.start()
        
        logger.info("控制通讯器已启动")
        
    def stop(self):
        """停止控制通讯器"""
        self.running = False
        
        if self.command_thread:
            self.command_thread.join(timeout=5.0)
            self.command_thread = None
            
        logger.info("控制通讯器已停止")
        
    def send_configuration(self, config: Dict[str, Any]) -> str:
        """
        发送配置到DAQ系统
        
        Args:
            config: 配置字典
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        # 生成树状配置
        tree_config = self._generate_tree_config(config)
        
        # 创建命令
        command = Command(
            command_type=CommandType.CONFIGURE,
            parameters={
                'config': config,
                'tree_config': tree_config
            },
            timestamp=time.time(),
            command_id=command_id
        )
        
        # 添加到队列
        self.command_queue.put(command)

        logger.info(f"发送配置命令: {command_id}")
        return command_id
    
    def _send_control_string(self, command_str: str, await_complete: bool = False) -> Optional[Any]:
        """
        通过统一控制PV发送字符串命令
        
        Args:
            command_str: 要发送的命令字符串
            await_complete: 是否等待异步命令的最终响应
        
        Returns:
            控制响应对象或None
        """
        if not self.pv_client.is_connected():
            logger.warning("pvAccess未连接，无法发送控制命令")
            return None
        try:
            # 解析设备端点（如果本次命令带 device）
            device_id = None
            if hasattr(self, 'current_device_context'):
                device_id = getattr(self, 'current_device_context')
            # 路由: 若设置了当前设备上下文则按设备路由，否则默认
            if device_id:
                host, port, pv_prefix = self._resolve_endpoint_and_prefix(device_id)
                response = self.pv_client.send_control_request_routed(
                    command_str, host, port, pv_prefix, timeout=self.command_timeout
                )
            else:
                response = self.pv_client.send_control_request(
                    command_str,
                    wait_response=True,
                    await_complete=await_complete
                )
            logger.debug(f"控制命令响应: {response}")
            return response
        except Exception as e:
            logger.error(f"发送控制命令失败 ({command_str}): {e}")
            return None

    def _send_control_json(self, payload: Dict[str, Any], await_complete: bool = False) -> Optional[Any]:
        """
        通过统一控制PV发送JSON命令
        
        Args:
            payload: JSON命令对象
            await_complete: 是否等待异步命令的最终响应
        
        Returns:
            控制响应对象或None
        """
        try:
            command_str = json.dumps(payload)
        except (TypeError, ValueError) as e:
            logger.error(f"JSON命令序列化失败: {e}")
            return None
        return self._send_control_string(command_str, await_complete=await_complete)

    def _resolve_endpoint_and_prefix(self, device_id: Optional[str]):
        """根据设备ID解析终端 host/port 与 pv_prefix，若缺省则回退到全局network"""
        cfg = self.config_manager.get_config() if hasattr(self.config_manager, 'get_config') else {}
        host = None
        port = None
        pv_prefix = None
        try:
            if isinstance(cfg, dict):
                devices = cfg.get('devices', {})
                if isinstance(devices, dict) and device_id in devices:
                    net = devices[device_id].get('network', {})
                    if isinstance(net, dict):
                        host = net.get('daq_host') or host
                        port = net.get('daq_port') or port
                        pv_prefix = net.get('pv_prefix') or pv_prefix
                # 全局回退
                netg = cfg.get('network', {})
                if isinstance(netg, dict):
                    host = host or netg.get('daq_host')
                    port = port or netg.get('daq_port')
                    pv_prefix = pv_prefix or netg.get('pv_prefix')
        except Exception:
            pass
        return host, port, pv_prefix

    @staticmethod
    def _is_success_response(response: Any) -> bool:
        """判断响应是否表示成功"""
        if response is None:
            return False
        if isinstance(response, dict):
            status = response.get('status') or response.get('result')
            if isinstance(status, str):
                return status.lower() == 'success'
        if isinstance(response, str):
            return "success" in response.lower()
        return False
        
    def initialize_device(self, device_id: str, function: str = "DCS") -> str:
        """
        初始化设备
        
        Args:
            device_id: 设备ID
            function: 功能类型
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.INITIALIZE,
            parameters={
                'device_id': device_id,
                'function': function
            },
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"初始化设备命令: {device_id}, 命令ID: {command_id}")
        return command_id
        
    def configure_device(self, device_id: str, function: str, config: Dict[str, Any]) -> str:
        """
        配置设备
        
        Args:
            device_id: 设备ID
            function: 功能类型
            config: 配置参数
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        # 生成配置路径
        config_path = f"{device_id.lower()}.fpga{self._extract_fpga_id(device_id)}.{function}"
        
        command = Command(
            command_type=CommandType.CONFIGURE,
            parameters={
                'device_id': device_id,
                'function': function,
                'config_path': config_path,
                'config': config
            },
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"配置设备命令: {device_id}, 命令ID: {command_id}")
        return command_id
        
    def start_acquisition(self) -> str:
        """
        开始数据采集
        
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.START,
            parameters={},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"开始采集命令: {command_id}")
        return command_id
        
    def stop_acquisition(self) -> str:
        """
        停止数据采集
        
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.STOP,
            parameters={},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"停止采集命令: {command_id}")
        return command_id
        
    def start_device(self, device_id: str) -> str:
        """
        启动设备
        
        Args:
            device_id: 设备ID
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.START,
            parameters={'device_id': device_id},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"启动设备命令: {device_id}, 命令ID: {command_id}")
        return command_id
        
    def stop_device(self, device_id: str) -> str:
        """
        停止设备
        
        Args:
            device_id: 设备ID
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.STOP,
            parameters={'device_id': device_id},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"停止设备命令: {device_id}, 命令ID: {command_id}")
        return command_id
        
    def reset_device(self, device_id: str) -> str:
        """
        重置设备
        
        Args:
            device_id: 设备ID
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.RESET,
            parameters={'device_id': device_id},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"重置设备命令: {device_id}, 命令ID: {command_id}")
        return command_id
        
    def get_system_status(self) -> str:
        """
        获取系统状态
        
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        
        command = Command(
            command_type=CommandType.STATUS,
            parameters={},
            timestamp=time.time(),
            command_id=command_id
        )
        
        self.command_queue.put(command)

        logger.info(f"获取系统状态命令: {command_id}")
        return command_id
    
    def read_register(self, device_id: str, register_address: str, 
                      callback: Optional[Callable] = None) -> str:
        """
        读取寄存器值
        
        Args:
            device_id: 设备ID (如 "TPX4")
            register_address: 寄存器地址 (如 "0x1000" 或 "fpga0.reg.ctrl")
            callback: 回调函数，接收(成功状态, 寄存器值)
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        command_str = f"r_param=readReg {register_address}"
        if device_id:
            command_str += f" {device_id}"
        
        response = self._send_control_string(command_str, await_complete=True)
        success = self._is_success_response(response)

        if callback:
            if success and isinstance(response, dict):
                callback(True, response.get('value'))
            elif success:
                callback(True, response)
            else:
                callback(False, None)

        if success:
            logger.info(f"寄存器读取成功: {register_address} -> {response}")
        else:
            logger.error(f"寄存器读取失败: {register_address}, 响应: {response}")
        
        return command_id
    
    def write_register(self, device_id: str, register_address: str, value: Any,
                       callback: Optional[Callable] = None) -> str:
        """
        写入寄存器值
        
        Args:
            device_id: 设备ID (如 "TPX4")
            register_address: 寄存器地址 (如 "0x1000" 或 "fpga0.reg.ctrl")
            value: 要写入的值
            callback: 回调函数，接收(成功状态, 响应消息)
            
        Returns:
            命令ID
        """
        command_id = self._generate_command_id()
        value_str = str(value)
        command_str = f"w_param=writeReg {register_address} {value_str}"
        if device_id:
            command_str += f" {device_id}"

        response = self._send_control_string(command_str)
        success = self._is_success_response(response)

        if success:
            logger.info(f"寄存器写入成功: {register_address} = {value_str}")
            if callback:
                callback(True, f"写入成功: {register_address} = {value_str}")
        else:
            logger.error(f"寄存器写入失败: {register_address}, 响应: {response}")
            if callback:
                callback(False, f"写入失败: {register_address}")
        
        return command_id
        
    def add_callback(self, event_type: str, callback: Callable):
        """
        添加回调函数
        
        Args:
            event_type: 事件类型
            callback: 回调函数
        """
        if event_type in self.callbacks:
            self.callbacks[event_type].append(callback)
            
    def remove_callback(self, event_type: str, callback: Callable):
        """
        移除回调函数
        
        Args:
            event_type: 事件类型
            callback: 回调函数
        """
        if event_type in self.callbacks and callback in self.callbacks[event_type]:
            self.callbacks[event_type].remove(callback)
            
    def _command_loop(self):
        """命令执行循环"""
        # 这个方法现在由CommandProcessingThread替代，可以考虑移除
        pass

    def _execute_command(self, command: Command):
        """执行命令"""
        try:
            command.status = CommandStatus.EXECUTING
            
            if command.command_type == CommandType.CONFIGURE:
                success = self._execute_configure(command)
            elif command.command_type == CommandType.INITIALIZE:
                success = self._execute_initialize(command)
            elif command.command_type == CommandType.START:
                success = self._execute_start(command)
            elif command.command_type == CommandType.STOP:
                success = self._execute_stop(command)
            elif command.command_type == CommandType.RESET:
                success = self._execute_reset(command)
            elif command.command_type == CommandType.STATUS:
                success = self._execute_status(command)
            else:
                logger.warning(f"未知命令类型: {command.command_type}")
                success = False
                
            # 更新命令状态
            if success:
                command.status = CommandStatus.COMPLETED
                logger.info(f"命令执行成功: {command.command_id}")
            else:
                command.status = CommandStatus.FAILED
                logger.error(f"命令执行失败: {command.command_id}")
                
            # 发送完成信号
            self.command_completed.emit(command.command_id, success, command.response)
            
            # 调用回调函数
            for callback in self.callbacks['command_completed']:
                try:
                    callback(command.command_id, success, command.response)
                except Exception as e:
                    logger.error(f"回调函数执行错误: {e}")
                    
        except Exception as e:
            command.status = CommandStatus.FAILED
            command.error_message = str(e)
            logger.error(f"命令执行异常: {command.command_id}, 错误: {e}")
            self.command_completed.emit(command.command_id, False, None)
            self.error_occurred.emit(str(e))
            
        finally:
            # 标记任务完成
            self.command_queue.task_done()

    def _execute_configure(self, command: Command) -> bool:
        """执行配置命令"""
        try:
            config = command.parameters['config']
            config_json = json.dumps(config)

            if not self.pv_client.is_connected():
                logger.warning("pvAccess未连接，配置发送失败")
                return False

            # 确保存在一个用于存储GUI配置的动态PV
            create_payload = {
                "command": "create_pvs",
                "params": [
                    {"name": "GUI:Config", "type": "string"}
                ]
            }
            self._send_control_json(create_payload, await_complete=False)

            write_payload = {
                "command": "write_pv",
                "params": {
                    "name": "GUI:Config",
                    "value": config_json
                }
            }
            response = self._send_control_json(write_payload)
            success = self._is_success_response(response)

            if success:
                command.response = response
                self.config_sent.emit(True)
                logger.info("配置上传成功 (GUI:Config)")

                # 可选：将配置加入监控流，便于客户端观测
                monitor_payload = {
                    "command": "start_monitoring",
                    "params": {
                        "pvs": ["GUI:Config"]
                    }
                }
                self._send_control_json(monitor_payload, await_complete=False)
            else:
                self.config_sent.emit(False)
                logger.error(f"配置上传失败: {response}")

            return success
        except Exception as e:
            logger.error(f"执行配置命令失败: {e}")
            self.config_sent.emit(False)
            return False
            
    def _execute_initialize(self, command: Command) -> bool:
        """执行初始化命令"""
        try:
            # 为该命令设置设备上下文
            self.current_device_context = command.parameters.get('device_id')
            response = self._send_control_string("runctrl=init")
            success = self._is_success_response(response)
            if success:
                command.response = response
            else:
                logger.error(f"初始化命令失败: {response}")
            return success
        except Exception as e:
            logger.error(f"执行初始化命令失败: {e}")
            return False
        
    def _execute_start(self, command: Command) -> bool:
        """执行开始命令"""
        try:
            self.current_device_context = command.parameters.get('device_id')
            response = self._send_control_string("runctrl=start")
            success = self._is_success_response(response)
            if success:
                command.response = response
            else:
                logger.error(f"开始命令失败: {response}")
            return success
        except Exception as e:
            logger.error(f"执行开始命令失败: {e}")
            return False
        
    def _execute_stop(self, command: Command) -> bool:
        """执行停止命令"""
        try:
            self.current_device_context = command.parameters.get('device_id')
            response = self._send_control_string("runctrl=stop")
            success = self._is_success_response(response)
            if success:
                command.response = response
            else:
                logger.error(f"停止命令失败: {response}")
            return success
        except Exception as e:
            logger.error(f"执行停止命令失败: {e}")
            return False
            
    def _execute_reset(self, command: Command) -> bool:
        """执行重置命令"""
        try:
            stop_response = self._send_control_string("runctrl=stop")
            stop_success = self._is_success_response(stop_response)

            init_response = None
            init_success = False
            if stop_success:
                init_response = self._send_control_string("runctrl=init")
                init_success = self._is_success_response(init_response)

            success = stop_success and init_success
            if success:
                command.response = init_response or stop_response
            else:
                logger.error(f"重置命令失败: stop={stop_response}, init={init_response}")
            return success
        except Exception as e:
            logger.error(f"执行重置命令失败: {e}")
            return False
            
    def _execute_status(self, command: Command) -> bool:
        """执行状态命令"""
        try:
            # 获取系统状态
            status = self.pv_client.get_status()
            if status:
                command.response = status
                self.status_received.emit(status)
                return True
            else:
                logger.warning("获取系统状态失败")
                return False
                
        except Exception as e:
            logger.error(f"执行状态命令失败: {e}")
            return False
            
    def _generate_command_id(self) -> str:
        """生成命令ID"""
        import uuid
        return f"cmd_{uuid.uuid4().hex[:8]}"
        
    def _generate_tree_config(self, config: Dict[str, Any]) -> Dict[str, Any]:
        """生成树状配置，支持按通道覆盖"""
        tree_config = {}

        # 全局参数
        global_threshold = config.get('threshold', {}) if isinstance(config.get('threshold', {}), dict) else {}
        global_gain = config.get('gain')
        global_tp = config.get('test_pulse', {}) if isinstance(config.get('test_pulse', {}), dict) else {}

        # 覆盖表：{channel_id: { 'threshold': {...}, 'gain': ... }}
        channel_overrides = config.get('channel_overrides', {})
        if not isinstance(channel_overrides, dict):
            channel_overrides = {}

        # 根据配置生成树状结构
        if 'channels' in config and isinstance(config['channels'], list):
            for channel in config['channels']:
                # 生成通道配置路径
                channel_path = self._get_channel_path(channel)

                # 基础项
                node = {'enabled': True}

                # 阈值（触发/噪声等）
                if global_threshold:
                    node['threshold'] = {}
                    for k, v in global_threshold.items():
                        node['threshold'][k] = v
                # 增益
                if global_gain is not None:
                    node['gain'] = global_gain

                # 应用按通道覆盖
                override = channel_overrides.get(channel, {}) if isinstance(channel_overrides.get(channel, {}), dict) else {}
                if 'threshold' in override and isinstance(override['threshold'], dict):
                    node.setdefault('threshold', {})
                    for k, v in override['threshold'].items():
                        node['threshold'][k] = v
                if 'gain' in override:
                    node['gain'] = override['gain']
                if 'test_pulse' in override and isinstance(override['test_pulse'], dict):
                    node.setdefault('test_pulse', {})
                    for k, v in override['test_pulse'].items():
                        node['test_pulse'][k] = v

                tree_config[channel_path] = node
                
        # 设备配置
        if 'device' in config:
            device_config = {
                'device_id': config['device'],
                'fpga': config.get('fpga', 'FPGA0'),
                'function': config.get('function', 'DCS')
            }
            
            # 添加功能特定配置
            function = config.get('function', 'DCS')
            if function == 'DCS':
                device_config.update({
                    'init_params': config.get('test_pulse', {}),
                    'mask_params': config.get('mask', {})
                })
            elif function == 'ADC':
                device_config.update({
                    'adc_range': config.get('adc', {}).get('range', '±5V'),
                    'sample_rate': config.get('adc', {}).get('sample_rate', 100000)
                })
                
            device_path = f"{config['device'].lower()}.fpga{config.get('fpga', 'FPGA0')[-1]}.{function}"
            tree_config[device_path] = device_config
            
        return tree_config
        
    def _get_channel_path(self, channel_id: str) -> str:
        """获取通道路径"""
        # 根据通道ID生成配置路径
        # 例如: ch0 -> device0.fpga0.adc0
        channel_num = int(channel_id[2:])  # 提取数字
        device_num = channel_num // 8  # 每8个通道一个设备
        fpga_num = (channel_num % 8) // 4  # 每4个通道一个FPGA
        adc_num = channel_num % 4  # 每个FPGA 4个ADC
        
        return f"device{device_num}.fpga{fpga_num}.adc{adc_num}"
        
    def _extract_fpga_id(self, device_id: str) -> str:
        """从设备ID提取FPGA ID"""
        # 简化实现，实际应该根据设备配置确定
        return "0"
        
    def get_command_status(self, command_id: str) -> Optional[CommandStatus]:
        """
        获取命令状态
        
        Args:
            command_id: 命令ID
            
        Returns:
            命令状态或None
        """
        if command_id in self.active_commands:
            return self.active_commands[command_id].status
        return None
        
    def get_command_response(self, command_id: str) -> Optional[Any]:
        """
        获取命令响应
        
        Args:
            command_id: 命令ID
            
        Returns:
            响应数据或None
        """
        if command_id in self.active_commands:
            return self.active_commands[command_id].response
        return None
        
    def cancel_command(self, command_id: str) -> bool:
        """
        取消命令
        
        Args:
            command_id: 命令ID
            
        Returns:
            是否成功取消
        """
        if command_id in self.active_commands:
            # 这里可以实现命令取消逻辑
            logger.info(f"取消命令: {command_id}")
            return True
        return False
        
    def get_active_commands(self) -> Dict[str, Command]:
        """
        获取活动命令
        
        Returns:
            活动命令字典
        """
        return self.active_commands.copy()
        
    def wait_for_command(self, command_id: str, timeout: float = None) -> bool:
        """
        等待命令完成

        Args:
            command_id: 命令ID
            timeout: 超时时间

        Returns:
            是否成功完成
        """
        if timeout is None:
            timeout = self.command_timeout

        start_time = time.time()

        while time.time() - start_time < timeout:
            if command_id not in self.active_commands:
                return True

            time.sleep(0.1)

        # 如果命令仍在活动列表中，则表示超时
        if command_id in self.active_commands:
            command = self.active_commands[command_id]
            command.status = CommandStatus.TIMEOUT
            logger.warning(f"等待命令超时: {command_id}")
            del self.active_commands[command_id]
            return False

        return False

    def enable_simulation(self) -> bool:
        """
        启用模拟数据模式

        Returns:
            True: 启用成功
            False: 启用失败
        """
        response = self._send_control_string("simctrl=enable")
        success = self._is_success_response(response)
        if success:
            logger.info("模拟模式已启用")
        else:
            logger.error(f"启用模拟模式失败: {response}")
        return success

    def disable_simulation(self) -> bool:
        """
        禁用模拟数据模式

        Returns:
            True: 禁用成功
            False: 禁用失败
        """
        response = self._send_control_string("simctrl=disable")
        success = self._is_success_response(response)
        if success:
            logger.info("模拟模式已禁用")
        else:
            logger.error(f"禁用模拟模式失败: {response}")
        return success

    def query_simulation_status(self) -> Optional[bool]:
        """
        查询模拟模式状态

        Returns:
            True: 模拟模式已启用
            False: 模拟模式已禁用
            None: 查询失败或响应无效
        """
        response = self._send_control_string("simctrl=status")
        if self._is_success_response(response) and isinstance(response, dict):
            sim_enabled = response.get('simEnabled')
            if sim_enabled is not None:
                logger.info(f"查询模拟状态成功: {'启用' if sim_enabled else '禁用'}")
                return sim_enabled
        logger.warning(f"查询模拟状态失败或响应无效: {response}")
        return None

    def set_simulation_interval(self, interval_us: int) -> bool:
        """
        设置模拟数据包生成间隔

        Args:
            interval_us: 间隔时间（微秒），例如 1000000 表示 1秒；0 表示无延迟（最快）

        Returns:
            True: 设置成功
            False: 设置失败
        """
        if interval_us < 0:
            logger.error(f"无效的间隔值: {interval_us} (必须大于等于0)")
            return False

        interval_us = int(interval_us)
        command = f"simctrl=interval {interval_us}"
        response = self._send_control_string(command)
        success = self._is_success_response(response)

        if success:
            if interval_us == 0:
                logger.info("模拟数据包间隔已设置为 0 微秒（无延迟）")
            else:
                logger.info(f"模拟数据包间隔已设置为 {interval_us} 微秒 ({interval_us/1000000:.3f} 秒)")
        else:
            logger.error(f"设置模拟间隔失败: {response}")

        return success

    def set_simulation_packet_size(self, size_kb: int) -> bool:
        """
        设置模拟数据包大小

        Args:
            size_kb: 包大小（KB），范围 1-256

        Returns:
            True: 设置成功
            False: 设置失败
        """
        if size_kb < 1 or size_kb > 256:
            logger.error(f"无效的包大小: {size_kb} (必须在1-256 KB范围内)")
            return False

        command = f"simctrl=packetsize {size_kb}"
        response = self._send_control_string(command)
        success = self._is_success_response(response)

        if success:
            logger.info(f"模拟数据包大小已设置为 {size_kb} KB")
        else:
            logger.error(f"设置模拟包大小失败: {response}")

        return success


# # 实例化 - 这部分代码会导致NameError，应该在主程序中进行实例化
# config_manager = ConfigManager('tpx4gui.json')
# pv_client = PvAccessClient(config_manager)
# control_comm = ControlCommunicator(config_manager, pv_client)
