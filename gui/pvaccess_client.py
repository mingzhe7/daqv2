#!/usr/bin/env python3
"""
pvAccess客户端模块
负责与EPICS4 pvAccess服务器通信，获取NDArray数据和发送控制命令
"""

import sys
import os
import time
import json
import numpy as np
from typing import Dict, Any, List, Optional, Callable
from dataclasses import dataclass
from enum import Enum
import threading
import queue
import logging

# 配置日志
logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

# 尝试导入 pvAccess 实现（优先 pvaPy，其次 p4p）
PVA_AVAILABLE = False
PVA_BACKEND = None
pva = None
P4PContext = None
try:
    import pvaccess as pva  # pvaPy
    if hasattr(pva, "Client"):
        PVA_BACKEND = "pvapy-client"
    elif hasattr(pva, "Context"):
        PVA_BACKEND = "pvapy-context"
    else:
        raise ImportError("pvaccess 模块缺少 Client/Context 接口")
    PVA_AVAILABLE = True
    logger.info(f"pvAccess模块加载成功，检测到 {PVA_BACKEND}")
except Exception:
    try:
        from p4p.client.thread import Context as P4PContext  # p4p
        PVA_BACKEND = "p4p"
        PVA_AVAILABLE = True
        logger.info("pvAccess模块加载成功，检测到 p4p 接口")
    except Exception:
        logger.warning("pvAccess模块不可用，使用模拟模式")
    
from PyQt5.QtCore import QObject, pyqtSignal, QThread, QTimer


@dataclass
class NDArrayData:
    """NDArray数据结构"""
    data: np.ndarray
    dimensions: List[int]
    data_type: str
    timestamp: float
    unique_id: int
    attributes: Dict[str, Any]
    
    
class ConnectionState(Enum):
    """连接状态"""
    DISCONNECTED = "disconnected"
    CONNECTING = "connecting" 
    CONNECTED = "connected"
    ERROR = "error"
    
    
class PvAccessClient(QObject):
    """pvAccess客户端类"""
    
    # 信号定义
    connection_changed = pyqtSignal(bool)  # 连接状态变更
    data_received = pyqtSignal(str, NDArrayData)  # 数据接收
    config_received = pyqtSignal(dict)  # 配置接收
    status_received = pyqtSignal(dict)  # 状态接收
    error_occurred = pyqtSignal(str)  # 错误发生
    control_response_received = pyqtSignal(object)  # 控制响应
    monitor_stream_updated = pyqtSignal(object)  # 监控流更新
    
    def __init__(self, host: str = "localhost", port: int = 8080,
                 pv_prefix: str = "TPX4", control_pv_suffix: str = "Control"):
        """
        初始化pvAccess客户端
        
        Args:
            host: 服务器主机名
            port: 服务器端口
        """
        super().__init__()
        
        self.host = host
        self.port = port
        self.pv_prefix = pv_prefix
        self.control_pv_suffix = control_pv_suffix
        self.control_pv = f"{self.pv_prefix}:{self.control_pv_suffix}"
        self.connected = False
        self.connection_state = ConnectionState.DISCONNECTED
        
        # pvAccess客户端（默认）与上下文池（多端点）
        self.client = None
        self.channel_dict = {}
        self._context_pool = {}  # key: (host, port) -> client/context
        
        # 数据缓存
        self.data_cache = {}
        self.config_cache = {}
        self.status_cache = {}
        
        # 监控线程
        self.monitor_thread = None
        self.monitor_active = False
        self.monitor_queue = queue.Queue()
        
        # 订阅列表
        self.subscriptions = {}
        
        # 回调函数
        self.callbacks = {
            'connection': [],
            'data': [],
            'config': [],
            'status': [],
            'error': []
        }
        
        # 控制通道相关缓存
        self.control_request_field = "Request"
        self.control_response_field = "Response"
        self.control_monitor_field = "MonitorStream"
        self._control_monitor_registered = False
        self._response_queue = queue.Queue()
        self._latest_response = None
        self._latest_monitor_stream = None
        self._control_state_lock = threading.Lock()

        logger.info(f"pvAccess客户端初始化完成: {host}:{port}")
        
    def connect(self, timeout: float = 10.0,
                pv_prefix: Optional[str] = None,
                control_pv: Optional[str] = None) -> bool:
        """
        连接到pvAccess服务器
        
        Args:
            timeout: 连接超时时间
            pv_prefix: 可选的PV前缀（覆盖默认值）
            control_pv: 可选的控制PV全名
            
        Returns:
            是否连接成功
        """
        if pv_prefix:
            self.set_pv_prefix(pv_prefix)
        if control_pv:
            self.control_pv = control_pv
        
        if not PVA_AVAILABLE:
            logger.error("pvAccess模块不可用，无法连接到后端。请安装 pvaccess 或 p4p 模块。")
            self.error_occurred.emit("pvAccess模块不可用")
            return False
            
        try:
            self.connection_state = ConnectionState.CONNECTING
            logger.info(f"正在连接到pvAccess服务器: {self.host}:{self.port}, 控制PV: {self.control_pv}")
            
            # 将 host/port 写入 EPICS 环境变量，便于远程连接（兼容不同实现）
            if self.host and self.host != "localhost":
                # EPICS 原生变量
                os.environ["EPICS_PVA_ADDR_LIST"] = str(self.host)
                os.environ.setdefault("EPICS_PVA_AUTO_ADDR_LIST", "NO")
                if self.port:
                    os.environ["EPICS_PVA_NAME_SERVERS"] = f"{self.host}:{self.port}"
                # PVXS/p4p 变量
                os.environ["PVA_ADDR_LIST"] = str(self.host)
                os.environ.setdefault("PVA_AUTO_ADDR_LIST", "NO")
                if self.port:
                    os.environ["PVA_NAME_SERVERS"] = f"{self.host}:{self.port}"
            if self.port:
                os.environ["EPICS_PVA_SERVER_PORT"] = str(self.port)

            # 创建pvAccess客户端
            if PVA_BACKEND == "pvapy-client":
                self.client = pva.Client()
                self.client.get(self.control_pv, timeout=timeout)
            elif PVA_BACKEND == "pvapy-context":
                self.client = pva.Context('pva')
                self.client.get(self.control_pv, timeout=timeout)
            elif PVA_BACKEND == "p4p":
                # p4p 需要在 Context 配置中指定服务器地址列表
                # nt=False 禁用 NT 自动解包，以兼容非标准 NT 结构（如无 value 字段的控制PV）
                conf = {'EPICS_PVA_ADDR_LIST': str(self.host)}
                if self.host and self.host != "localhost":
                    # 远程连接时，禁用自动地址列表
                    conf['EPICS_PVA_AUTO_ADDR_LIST'] = 'NO'
                if self.port:
                    conf['EPICS_PVA_SERVER_PORT'] = str(self.port)
                    conf['EPICS_PVA_NAME_SERVERS'] = f"{self.host}:{self.port}"

                logger.info(f"p4p 配置: {conf}")
                self.client = P4PContext('pva', conf=conf, nt=False)

                # 测试连接：获取控制 PV
                test_pv = self.client.get(self.control_pv, timeout=timeout)
                logger.info(f"成功连接到 {self.control_pv}，PV 结构: {test_pv.keys() if hasattr(test_pv, 'keys') else type(test_pv)}")
            else:
                raise RuntimeError("未知的pvAccess后端接口")
            self._initialize_control_channel(timeout=timeout)
            
            self.connected = True
            self.connection_state = ConnectionState.CONNECTED
            
            # 启动监控线程
            self.start_monitoring()
            
            logger.info("pvAccess连接成功")
            print("DEBUG: pvaccess_client 正在发出 connection_changed(True) 信号...")
            self.connection_changed.emit(True)
            print("DEBUG: connection_changed 信号已发出")
            
            return True
            
        except Exception as e:
            self.connection_state = ConnectionState.ERROR
            error_msg = f"pvAccess连接失败: {repr(e)}"
            logger.exception(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def disconnect(self) -> None:
        """断开连接"""
        self.connected = False
        self.connection_state = ConnectionState.DISCONNECTED
        self._control_monitor_registered = False
        self._latest_response = None
        self._latest_monitor_stream = None
        
        # 停止监控
        self.stop_monitoring()
        
        # 清理订阅
        self._cleanup_subscriptions()
        self._drain_queue(self._response_queue)
        
        # 清理客户端
        if self.client:
            try:
                # pvaPy 和 p4p 都支持 close()
                self.client.close()
            except:
                pass
            self.client = None
            
        logger.info("pvAccess连接已断开")
        self.connection_changed.emit(False)

    def set_pv_prefix(self, pv_prefix: str, control_pv_suffix: Optional[str] = None) -> None:
        """
        更新PV前缀或控制PV后缀
        
        Args:
            pv_prefix: 新的PV前缀
            control_pv_suffix: 可选的新控制PV后缀
        """
        if not pv_prefix:
            return
        updated = False
        if pv_prefix != self.pv_prefix:
            self.pv_prefix = pv_prefix
            updated = True
        if control_pv_suffix and control_pv_suffix != self.control_pv_suffix:
            self.control_pv_suffix = control_pv_suffix
            updated = True
        if updated:
            self.control_pv = f"{self.pv_prefix}:{self.control_pv_suffix}"
            logger.info(f"控制PV更新为: {self.control_pv}")

    def _initialize_control_channel(self, timeout: float = 5.0) -> None:
        """初始化控制通道并注册监控"""
        if not PVA_AVAILABLE or not self.client:
            return
        try:
            control_obj = self.client.get(self.control_pv, timeout=timeout)
        except Exception as e:
            logger.error(f"获取控制PV失败: {self.control_pv}, 错误: {e}")
            raise

        self._determine_control_fields(control_obj)
        with self._control_state_lock:
            self._latest_response = self._extract_control_field(control_obj, self.control_response_field)
            self._latest_monitor_stream = self._extract_control_field(control_obj, self.control_monitor_field)

        if not self._control_monitor_registered:
            def control_callback(pv_object):
                self._handle_control_update(pv_object)
            try:
                # p4p 与 pvaPy 接口兼容：都支持 monitor(name, callback)
                self.client.monitor(self.control_pv, control_callback)
                self._control_monitor_registered = True
                logger.info(f"已订阅控制PV监控: {self.control_pv}")
            except Exception as e:
                logger.warning(f"订阅控制PV监控失败: {e}")

    def _determine_control_fields(self, pv_object) -> None:
        """根据控制PV结构自动探测字段名称"""
        candidate_map = {
            'control_request_field': ["Request", "request", "argument"],
            'control_response_field': ["Response", "response", "result"],
            'control_monitor_field': ["MonitorStream", "monitorStream", "monitor"]
        }
        for attr, candidates in candidate_map.items():
            current = getattr(self, attr)
            for name in candidates:
                try:
                    pv_object[name]
                    if current != name:
                        setattr(self, attr, name)
                    break
                except Exception:
                    continue

    def _extract_control_field(self, pv_object, field_name: Optional[str]):
        """提取控制PV字段的字符串值"""
        if not field_name:
            return None
        # 容错读取不同后端的结构字段
        try:
            # 直接索引（pvaPy 的 PvObject / p4p 的 Value 都支持）
            value = pv_object[field_name]
        except Exception:
            try:
                # 尝试 dict 接口
                return pv_object.get(field_name) if hasattr(pv_object, 'get') else None
            except Exception:
                return None

        # pvaPy: 进一步展开 PvObject
        try:
            if PVA_BACKEND and PVA_BACKEND.startswith('pvapy') and hasattr(pva, 'PvObject') and isinstance(value, pva.PvObject):
                try:
                    return value['value']
                except Exception:
                    try:
                        return value.toDict()
                    except Exception:
                        return None
        except Exception:
            pass
        return value

    def _handle_control_update(self, pv_object) -> None:
        """处理控制PV的监控更新"""
        response_payload = self._extract_control_field(pv_object, self.control_response_field)
        if response_payload is not None:
            self._process_control_response(response_payload)

        monitor_payload = self._extract_control_field(pv_object, self.control_monitor_field)
        if monitor_payload:
            self._process_monitor_stream(monitor_payload)

    def _process_control_response(self, payload) -> None:
        """缓存并分发控制响应"""
        with self._control_state_lock:
            self._latest_response = payload

        parsed = self._parse_json(payload)
        emit_payload = parsed if parsed is not None else payload

        self.control_response_received.emit(emit_payload)
        self._queue_control_response(emit_payload)
        self.monitor_queue.put({
            'type': 'control_response',
            'data': emit_payload
        })

    def _process_monitor_stream(self, payload) -> None:
        """缓存并分发监控流数据"""
        with self._control_state_lock:
            self._latest_monitor_stream = payload

        parsed = self._parse_json(payload)
        emit_payload = parsed if parsed is not None else payload

        self.monitor_stream_updated.emit(emit_payload)
        self.monitor_queue.put({
            'type': 'monitor_stream',
            'data': emit_payload
        })

    def _queue_control_response(self, payload) -> None:
        """将控制响应添加到队列"""
        self._response_queue.put(payload)

    def _parse_json(self, text: Any) -> Optional[Any]:
        """安全解析JSON字符串"""
        if not isinstance(text, str):
            return text if text is not None else None
        try:
            return json.loads(text)
        except (ValueError, TypeError):
            return None

    def _drain_queue(self, q: queue.Queue) -> None:
        """清空队列"""
        try:
            while True:
                q.get_nowait()
        except queue.Empty:
            pass

    def _simulate_control_request(self, request: str) -> Dict[str, Any]:
        """模拟模式下生成控制响应"""
        response: Dict[str, Any] = {"status": "success", "echo": request}
        if request.startswith("runctrl="):
            action = request.split("=", 1)[1]
            response.update({"message": f"FSM command '{action}' executed."})
        elif request.startswith("w_param="):
            response.update({"message": "Write command accepted."})
        elif request.startswith("r_param="):
            response.update({"message": "Read command dispatched.", "value": "0xABCD"})
        return response

    def send_control_request(self, request: str, wait_response: bool = True,
                             timeout: float = 5.0, parse_json: bool = True,
                             await_complete: bool = False) -> Optional[Any]:
        """
        发送控制命令到统一的ConfigParser PV
        
        Args:
            request: 要发送的命令字符串或JSON字符串
            wait_response: 是否等待响应
            timeout: 等待超时时间（秒）
            parse_json: 是否尝试解析响应为JSON
            await_complete: 是否等待异步命令的最终结果（用于读取操作）
        
        Returns:
            解析后的响应对象或原始字符串；若等待超时返回None
        """
        if not self.is_connected():
            raise RuntimeError("pvAccess未连接，无法发送控制命令")

        logger.info(f"发送控制命令: {request}")
        self._drain_queue(self._response_queue)

        if PVA_AVAILABLE:
            payload = {self.control_request_field: request}
            try:
                # pvaPy/p4p 均支持 put(name, dict)
                self.client.put(self.control_pv, payload)
            except Exception as primary_error:
                if PVA_BACKEND and PVA_BACKEND.startswith('pvapy') and hasattr(pva, 'PvObject'):
                    try:
                        pv_object = pva.PvObject({self.control_request_field: pva.STRING})
                        pv_object[self.control_request_field] = request
                        self.client.put(self.control_pv, pv_object)
                    except Exception as secondary_error:
                        logger.error(f"控制命令发送失败: {secondary_error}")
                        raise primary_error
                else:
                    logger.error(f"控制命令发送失败: {primary_error}")
                    raise
        else:
            simulated = self._simulate_control_request(request)
            self.control_response_received.emit(simulated)
            self._queue_control_response(simulated)
            return simulated if wait_response else None

        if not wait_response:
            return None

        try:
            response = self._response_queue.get(timeout=timeout)
        except queue.Empty:
            logger.warning("等待控制响应超时")
            return None
        
        def _maybe_parse(payload):
            if parse_json and isinstance(payload, str):
                parsed_payload = self._parse_json(payload)
                return parsed_payload if parsed_payload is not None else payload
            return payload

        response_obj = _maybe_parse(response)

        if await_complete:
            deadline = time.monotonic() + timeout
            current = response_obj
            while isinstance(current, dict) and current.get("status") == "pending":
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    logger.warning("等待控制命令最终响应超时 (pending)")
                    return current
                try:
                    next_payload = self._response_queue.get(timeout=remaining)
                except queue.Empty:
                    logger.warning("等待控制命令最终响应超时 (队列空)")
                    return current
                current = _maybe_parse(next_payload)
            return current

        return response_obj

    def get_last_response(self, parse_json: bool = True) -> Optional[Any]:
        """获取最近一次控制响应"""
        with self._control_state_lock:
            payload = self._latest_response
        if payload is None:
            return None
        if parse_json:
            parsed = self._parse_json(payload)
            return parsed if parsed is not None else payload
        return payload

    def get_monitor_stream(self, parse_json: bool = True) -> Optional[Any]:
        """获取最近一次监控流数据"""
        with self._control_state_lock:
            payload = self._latest_monitor_stream
        if payload is None:
            return None
        if parse_json:
            parsed = self._parse_json(payload)
            return parsed if parsed is not None else payload
        return payload
        
    def is_connected(self) -> bool:
        """
        检查是否已连接
        
        Returns:
            连接状态
        """
        return self.connected and self.connection_state == ConnectionState.CONNECTED

    # ---------- Generic helpers for scalar/array PVs (multi-endpoint aware) ----------
    def get_string_array(self, pv_name: str, host: Optional[str] = None, port: Optional[int] = None, timeout: float = 2.0) -> List[str]:
        """Read a string array PV (eg. <prefix>:AvailableFields)."""
        try:
            if PVA_BACKEND == 'p4p' and P4PContext is not None:
                ctx = self._get_context_for(host, port)
                val = ctx.get(pv_name, timeout=timeout)
                # p4p typically returns list for NTScalarArray value or dict
                if isinstance(val, dict):
                    arr = val.get('value')
                    return list(arr) if isinstance(arr, list) else []
                if isinstance(val, list):
                    return list(val)
                return []
            elif PVA_AVAILABLE and pva is not None:
                ch = pva.Channel(pv_name)
                obj = ch.get(timeout=timeout)
                try:
                    return list(obj['value'])
                except Exception:
                    return []
        except Exception as e:
            logger.error(f"读取字符串数组PV失败 {pv_name}: {e}")
        return []

    def put_heatmap_config(self, pv_prefix: str, payload: Dict[str, Any], host: Optional[str] = None, port: Optional[int] = None, timeout: float = 2.0) -> bool:
        """Write JSON payload to <prefix>:Heatmap:Config (string PV)."""
        import json as _json
        pv_name = f"{pv_prefix}:Heatmap:Config"
        try:
            data = _json.dumps(payload)
            if PVA_BACKEND == 'p4p' and P4PContext is not None:
                ctx = self._get_context_for(host, port)
                ctx.put(pv_name, {'value': data})
                return True
            elif PVA_AVAILABLE and pva is not None:
                ch = pva.Channel(pv_name)
                ch.put({'value': data})
                return True
        except Exception as e:
            logger.error(f"写入 Heatmap 配置失败 {pv_name}: {e}")
        return False

    # ========= 多端点支持（p4p优先，pvapy回退到默认客户端） =========
    def _get_context_for(self, host: Optional[str], port: Optional[int]):
        """获取或创建指定端点的客户端/上下文"""
        if not host or not port:
            return self.client
        key = (str(host), int(port))
        if key in self._context_pool:
            return self._context_pool[key]
        if PVA_BACKEND == 'p4p' and P4PContext is not None:
            # 为多端点上下文同样禁用 NT 自动解包
            ctx = P4PContext('pva', nt=False)
            self._context_pool[key] = ctx
            return ctx
        # 其它后端回退到默认客户端
        return self.client

    def subscribe_data_endpoint(self, channel_name: str, host: Optional[str], port: Optional[int], callback: Optional[Callable] = None) -> bool:
        """在指定端点订阅数据通道（p4p使用独立上下文，其他回退默认客户端）"""
        if not self.is_connected():
            return False
        try:
            if PVA_AVAILABLE:
                def data_callback(pv_object):
                    self._handle_data_update(channel_name, pv_object)
                ctx = self._get_context_for(host, port)
                if hasattr(ctx, 'monitor'):
                    ctx.monitor(channel_name, data_callback)
                else:
                    # 回退到默认客户端
                    self.client.monitor(channel_name, data_callback)
            self.subscriptions[channel_name] = {'type': 'data', 'callback': callback, 'active': True}
            logger.info(f"订阅数据通道: {channel_name} @ {host}:{port}")
            return True
        except Exception as e:
            error_msg = f"订阅数据通道失败 {channel_name}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False

    def subscribe_status_endpoint(self, status_channel: str, host: Optional[str], port: Optional[int], callback: Optional[Callable] = None) -> bool:
        """在指定端点订阅状态通道"""
        if not self.is_connected():
            return False
        try:
            if PVA_AVAILABLE:
                def status_callback(pv_object):
                    self._handle_status_update(status_channel, pv_object)
                ctx = self._get_context_for(host, port)
                if hasattr(ctx, 'monitor'):
                    ctx.monitor(status_channel, status_callback)
                else:
                    self.client.monitor(status_channel, status_callback)
            self.subscriptions[status_channel] = {'type': 'status', 'callback': callback, 'active': True}
            logger.info(f"订阅状态通道: {status_channel} @ {host}:{port}")
            return True
        except Exception as e:
            error_msg = f"订阅状态通道失败 {status_channel}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False

    def send_control_request_routed(self, request: str, host: Optional[str], port: Optional[int], pv_prefix: Optional[str], control_suffix: str = "Control",
                                    timeout: float = 5.0, parse_json: bool = True) -> Optional[Any]:
        """向指定端点的控制PV发送请求（p4p使用独立上下文直接 get/put）"""
        if not self.is_connected():
            raise RuntimeError("pvAccess未连接，无法发送控制命令")
        control_pv = f"{pv_prefix}:{control_suffix}" if pv_prefix else self.control_pv
        try:
            if PVA_BACKEND == 'p4p' and P4PContext is not None:
                ctx = self._get_context_for(host, port)
                payload = {self.control_request_field: request}
                ctx.put(control_pv, payload)
                value = ctx.get(control_pv, timeout=timeout)
                # p4p 返回的是 dict-like
                resp = value.get(self.control_response_field) if isinstance(value, dict) else value
                if parse_json and isinstance(resp, str):
                    parsed = self._parse_json(resp)
                    return parsed if parsed is not None else resp
                return resp
            else:
                # 其它后端回退到默认路径（使用内部队列/监控）
                return self.send_control_request(request, timeout=timeout, parse_json=parse_json)
        except Exception as e:
            logger.error(f"路由控制请求失败: {e}")
            return None
        
    def create_channel(self, channel_name: str, channel_type: str = "pvaccess") -> bool:
        """
        创建通道
        
        Args:
            channel_name: 通道名称
            channel_type: 通道类型
            
        Returns:
            是否创建成功
        """
        if not self.is_connected():
            logger.warning("未连接，无法创建通道")
            return False
            
        try:
            if PVA_AVAILABLE:
                # 创建pvAccess通道
                channel = pva.Channel(channel_name)
                self.channel_dict[channel_name] = channel
                logger.info(f"创建通道成功: {channel_name}")
            else:
                # 模拟模式
                self.channel_dict[channel_name] = f"sim_{channel_name}"
                logger.info(f"创建模拟通道: {channel_name}")
                
            return True
            
        except Exception as e:
            error_msg = f"创建通道失败 {channel_name}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def subscribe_data(self, channel_name: str, callback: Optional[Callable] = None) -> bool:
        """
        订阅数据通道
        
        Args:
            channel_name: 通道名称
            callback: 数据回调函数
            
        Returns:
            是否订阅成功
        """
        if not self.is_connected():
            return False
            
        try:
            if PVA_AVAILABLE:
                # 创建数据订阅
                def data_callback(pv_object):
                    self._handle_data_update(channel_name, pv_object)
                    
                self.client.monitor(channel_name, data_callback)
                
            # 保存订阅信息
            self.subscriptions[channel_name] = {
                'type': 'data',
                'callback': callback,
                'active': True
            }
            
            logger.info(f"订阅数据通道: {channel_name}")
            return True
            
        except Exception as e:
            error_msg = f"订阅数据通道失败 {channel_name}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def subscribe_status(self, status_channel: str, callback: Optional[Callable] = None) -> bool:
        """
        订阅状态通道
        
        Args:
            status_channel: 状态通道名称
            callback: 状态回调函数
            
        Returns:
            是否订阅成功
        """
        if not self.is_connected():
            return False
            
        try:
            if PVA_AVAILABLE:
                # 创建状态订阅
                def status_callback(pv_object):
                    self._handle_status_update(status_channel, pv_object)
                    
                self.client.monitor(status_channel, status_callback)
                
            # 保存订阅信息
            self.subscriptions[status_channel] = {
                'type': 'status',
                'callback': callback,
                'active': True
            }
            
            logger.info(f"订阅状态通道: {status_channel}")
            return True
            
        except Exception as e:
            error_msg = f"订阅状态通道失败 {status_channel}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def get_data(self, channel_name: str, timeout: float = 5.0) -> Optional[NDArrayData]:
        """
        获取数据
        
        Args:
            channel_name: 通道名称
            timeout: 超时时间
            
        Returns:
            NDArrayData对象或None
        """
        if not self.is_connected():
            return None
            
        try:
            # 从pvAccess获取数据
            pv_object = self.client.get(channel_name, timeout=timeout)
            return self._convert_pv_to_ndarray(pv_object)

        except Exception as e:
            error_msg = f"获取数据失败 {channel_name}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return None
            
    def put_data(self, channel_name: str, data: Any) -> bool:
        """
        发送数据
        
        Args:
            channel_name: 通道名称
            data: 要发送的数据
            
        Returns:
            是否发送成功
        """
        if not self.is_connected():
            return False
            
        try:
            if PVA_AVAILABLE:
                # 转换为pvAccess格式
                pv_object = self._convert_to_pv_object(data)
                self.client.put(channel_name, pv_object)
            
            logger.info(f"发送数据到通道: {channel_name}")
            return True
            
        except Exception as e:
            error_msg = f"发送数据失败 {channel_name}: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def send_configuration(self, config: Dict[str, Any]) -> bool:
        """
        发送配置到DAQ系统
        
        Args:
            config: 配置字典
            
        Returns:
            是否发送成功
        """
        if not self.is_connected():
            logger.warning("pvAccess未连接，配置发送失败")
            return False
        
        try:
            config_json = json.dumps(config)
        except (TypeError, ValueError) as e:
            error_msg = f"配置序列化失败: {e}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False

        try:
            # 确保动态PV存在
            create_payload = {
                "command": "create_pvs",
                "params": [
                    {"name": "GUI:Config", "type": "string"}
                ]
            }
            try:
                self.send_control_request(json.dumps(create_payload), wait_response=False, parse_json=True)
            except Exception:
                # 如果创建失败（例如已存在），忽略错误继续执行
                pass

            write_payload = {
                "command": "write_pv",
                "params": {
                    "name": "GUI:Config",
                    "value": config_json
                }
            }
            response = self.send_control_request(json.dumps(write_payload), parse_json=True)

            success = isinstance(response, dict) and response.get("status") == "success"
            if success:
                logger.info("配置发送成功 (GUI:Config)")
                self.config_received.emit(config)
            else:
                logger.error(f"配置发送失败: {response}")
            return success

        except Exception as e:
            error_msg = f"配置发送失败: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return False
            
    def get_status(self, timeout: float = 5.0) -> Optional[Dict[str, Any]]:
        """
        获取系统状态
        
        Args:
            timeout: 超时时间
            
        Returns:
            状态字典或None
        """
        if not self.is_connected():
            return None
        
        # 优先使用统一控制PV的监控数据
        monitor_data = self.get_monitor_stream(parse_json=True)
        if isinstance(monitor_data, dict) and monitor_data:
            self.status_received.emit(monitor_data)
            return monitor_data
            
        try:
            pv_object = self.client.get(self.control_pv, timeout=timeout)
            status_data = self._extract_control_field(pv_object, self.control_monitor_field)
            parsed = self._parse_json(status_data)
            status_payload = parsed if isinstance(parsed, dict) else {}

            if status_payload:
                self.status_received.emit(status_payload)
            return status_payload

        except Exception as e:
            error_msg = f"获取状态失败: {str(e)}"
            logger.error(error_msg)
            self.error_occurred.emit(error_msg)
            return None
            
    def start_monitoring(self) -> None:
        """开始监控"""
        if self.monitor_active:
            return
            
        self.monitor_active = True
        self.monitor_thread = threading.Thread(target=self._monitor_loop)
        self.monitor_thread.daemon = True
        self.monitor_thread.start()
        
        logger.info("监控线程已启动")
        
    def stop_monitoring(self) -> None:
        """停止监控"""
        self.monitor_active = False
        
        if self.monitor_thread:
            self.monitor_thread.join(timeout=5.0)
            self.monitor_thread = None
            
        logger.info("监控线程已停止")
        
    def add_callback(self, event_type: str, callback: Callable) -> None:
        """
        添加回调函数
        
        Args:
            event_type: 事件类型 (connection, data, config, status, error)
            callback: 回调函数
        """
        if event_type in self.callbacks:
            self.callbacks[event_type].append(callback)
            
    def remove_callback(self, event_type: str, callback: Callable) -> None:
        """
        移除回调函数
        
        Args:
            event_type: 事件类型
            callback: 回调函数
        """
        if event_type in self.callbacks and callback in self.callbacks[event_type]:
            self.callbacks[event_type].remove(callback)
            
    def _monitor_loop(self) -> None:
        """监控循环"""
        while self.monitor_active:
            try:
                # 处理监控队列
                try:
                    item = self.monitor_queue.get(timeout=1.0)
                    self._process_monitor_item(item)
                except queue.Empty:
                    continue
                    
            except Exception as e:
                logger.error(f"监控循环错误: {e}")
                
    def _process_monitor_item(self, item: Dict[str, Any]) -> None:
        """处理监控项"""
        event_type = item.get('type')
        data = item.get('data')
        
        # 调用注册的回调函数
        for callback in self.callbacks.get(event_type, []):
            try:
                callback(data)
            except Exception as e:
                logger.error(f"回调函数执行错误: {e}")
                
    def _handle_data_update(self, channel_name: str, pv_object) -> None:
        """处理数据更新"""
        try:
            # 转换为NDArray
            ndarray_data = self._convert_pv_to_ndarray(pv_object)
            
            # 缓存数据
            self.data_cache[channel_name] = ndarray_data
            
            # 发送信号
            self.data_received.emit(channel_name, ndarray_data)
            
            # 添加到监控队列
            self.monitor_queue.put({
                'type': 'data',
                'data': {'channel': channel_name, 'data': ndarray_data}
            })
            
        except Exception as e:
            logger.error(f"处理数据更新错误: {e}")
            
    def _handle_status_update(self, status_channel: str, pv_object) -> None:
        """处理状态更新"""
        try:
            # 转换为字典
            status_data = self._pv_object_to_dict(pv_object)
            
            # 缓存状态
            self.status_cache[status_channel] = status_data
            
            # 发送信号
            self.status_received.emit(status_data)
            
            # 添加到监控队列
            self.monitor_queue.put({
                'type': 'status',
                'data': status_data
            })
            
        except Exception as e:
            logger.error(f"处理状态更新错误: {e}")
            
    def _convert_pv_to_ndarray(self, pv_object) -> NDArrayData:
        """将pvAccess对象转换为NDArrayData"""
        try:
            # 提取数据
            data = pv_object['value']

            # 转换为numpy数组
            if isinstance(data, (list, tuple)):
                np_data = np.array(data)
            else:
                np_data = np.array([data])

            # 从NTNDArray的dimension字段提取真实维度信息
            # IOC发布的dimension是结构体数组，每个元素包含size/offset/fullSize/binning/reverse
            dimensions = None
            try:
                if 'dimension' in pv_object:
                    dim_array = pv_object['dimension']
                    if dim_array is not None and len(dim_array) > 0:
                        dims = []
                        for dim_struct in dim_array:
                            if isinstance(dim_struct, dict):
                                dims.append(int(dim_struct['size']))
                            elif hasattr(dim_struct, '__getitem__'):
                                dims.append(int(dim_struct['size']))
                            else:
                                dims.append(int(dim_struct))
                        if dims:
                            dimensions = dims
                            logger.debug(f"从NTNDArray dimension字段提取维度: {dimensions}")
            except Exception as e:
                logger.debug(f"提取NTNDArray dimension字段失败，回退到数据shape: {e}")

            # 回退：使用numpy数组自身的shape
            if dimensions is None:
                dimensions = list(np_data.shape) if np_data.ndim > 0 else [1]

            # 提取属性
            attributes = {}
            if 'attributes' in pv_object:
                attrs = pv_object['attributes']
                for attr in attrs:
                    attributes[attr['name']] = attr['value']

            # 提取uniqueId和timeStamp
            unique_id = int(time.time() * 1000)
            try:
                if 'uniqueId' in pv_object:
                    unique_id = int(pv_object['uniqueId'])
            except Exception:
                pass

            timestamp = time.time()
            try:
                if 'timeStamp' in pv_object:
                    ts = pv_object['timeStamp']
                    if isinstance(ts, dict) and 'secondsPastEpoch' in ts:
                        timestamp = float(ts['secondsPastEpoch']) + float(ts.get('nanoseconds', 0)) / 1e9
            except Exception:
                pass

            # 创建NDArrayData
            return NDArrayData(
                data=np_data,
                dimensions=dimensions,
                data_type=str(np_data.dtype),
                timestamp=timestamp,
                unique_id=unique_id,
                attributes=attributes
            )
            
        except Exception as e:
            logger.error(f"转换pvAccess对象失败: {e}")
            raise
            
    def _convert_to_pv_object(self, data: Any) -> Any:
        """将数据转换为pvAccess对象"""
        if not PVA_AVAILABLE:
            return data
            
        try:
            if isinstance(data, dict):
                # 创建pvAccess结构体
                struct_def = {}
                for key, value in data.items():
                    if isinstance(value, str):
                        struct_def[key] = pva.STRING
                    elif isinstance(value, (int, np.integer)):
                        struct_def[key] = pva.INT
                    elif isinstance(value, (float, np.floating)):
                        struct_def[key] = pva.DOUBLE
                    elif isinstance(value, list):
                        struct_def[key] = pva.DOUBLE_VECTOR
                    else:
                        struct_def[key] = pva.STRING
                        
                pv_object = pva.PvObject(struct_def)
                
                # 设置值
                for key, value in data.items():
                    if isinstance(value, str):
                        pv_object[key] = value
                    elif isinstance(value, (int, np.integer)):
                        pv_object[key] = int(value)
                    elif isinstance(value, (float, np.floating)):
                        pv_object[key] = float(value)
                    elif isinstance(value, list):
                        pv_object[key] = [float(v) for v in value]
                        
                return pv_object
                
            elif isinstance(data, str):
                pv_object = pva.PvObject({'value': pva.STRING})
                pv_object['value'] = data
                return pv_object
                
            elif isinstance(data, (int, np.integer)):
                pv_object = pva.PvObject({'value': pva.INT})
                pv_object['value'] = int(data)
                return pv_object
                
            elif isinstance(data, (float, np.floating)):
                pv_object = pva.PvObject({'value': pva.DOUBLE})
                pv_object['value'] = float(data)
                return pv_object
                
            else:
                # 默认转换为字符串
                pv_object = pva.PvObject({'value': pva.STRING})
                pv_object['value'] = str(data)
                return pv_object
                
        except Exception as e:
            logger.error(f"转换数据到pvAccess对象失败: {e}")
            raise
            
    def _pv_object_to_dict(self, pv_object) -> Dict[str, Any]:
        """将pvAccess对象转换为字典"""
        if not PVA_AVAILABLE:
            return {}
            
        try:
            result = {}
            
            # 获取所有字段
            for field_name in pv_object.getStructureDict().keys():
                try:
                    result[field_name] = pv_object[field_name]
                except:
                    result[field_name] = None
                    
            return result
            
        except Exception as e:
            logger.error(f"转换pvAccess对象到字典失败: {e}")
            return {}
            
    def _cleanup_subscriptions(self) -> None:
        """清理订阅"""
        for channel_name, sub_info in self.subscriptions.items():
            sub_info['active'] = False
            
        self.subscriptions.clear()
        logger.info("订阅已清理")


# 注意：不要在模块级创建全局客户端实例，避免在导入时用默认 localhost:8080 初始化。
