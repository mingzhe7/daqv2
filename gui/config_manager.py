#!/usr/bin/env python3
"""
配置文件管理模块
负责JSON配置文件的加载、解析、验证和保存
"""

import json
import os
from pathlib import Path
from typing import Dict, List, Any, Optional
import logging

# 配置日志
logging.basicConfig(level=logging.INFO)
logger = logging.getLogger(__name__)

class ConfigManager:
    """配置文件管理器"""
    
    def __init__(self, config_dir: str = "configs"):
        """
        初始化配置管理器
        
        Args:
            config_dir: 配置文件目录
        """
        self.config_dir = Path(config_dir)
        self.config_dir.mkdir(exist_ok=True)
        
        self.current_config = {}
        self.config_schema = self._get_config_schema()
        
    def _get_config_schema(self) -> Dict[str, Any]:
        """获取配置模式定义"""
        return {
            "type": "object",
            "properties": {
                "mode": {"type": "string", "enum": ["expert", "device", "user"]},
                "version": {"type": "string"},
                "timestamp": {"type": "string"},
                "channels": {
                    "oneOf": [
                        {
                            "type": "array",
                            "items": {"type": "string"}
                        },
                        {
                            "type": "object",
                            "properties": {
                                "available": {
                                    "type": "array",
                                    "items": {"type": "string"}
                                },
                                "default_selected": {
                                    "type": "array",
                                    "items": {"type": "string"}
                                },
                                "mapping": {
                                    "type": "object",
                                    "additionalProperties": {"type": "string"}
                                }
                            }
                        }
                    ]
                },
                "experiment": {
                    "type": "object",
                    "properties": {
                        "name": {"type": "string"},
                        "run_id": {"type": "string"},
                        "operator": {"type": "string"},
                        "description": {"type": "string"}
                    }
                },
                "adc": {
                    "type": "object",
                    "properties": {
                        "range": {"type": "string", "enum": ["±1V", "±2V", "±5V", "±10V"]},
                        "sample_rate": {"type": "integer", "minimum": 1000, "maximum": 1000000},
                        "resolution": {"type": "integer", "enum": [8, 12, 14, 16, 24]},
                        "trigger_source": {"type": "string", "enum": ["internal", "external", "software"]}
                    }
                },
                "threshold": {
                    "type": "object",
                    "properties": {
                        "trigger": {"type": "number", "minimum": 0.0, "maximum": 5.0},
                        "noise": {"type": "number", "minimum": 0.0, "maximum": 1.0},
                        "pileup": {"type": "number", "minimum": 0.0, "maximum": 10.0}
                    }
                },
                "gain": {
                    "type": "string",
                    "enum": ["1x", "2x", "4x", "8x", "16x", "32x", "64x"]
                },
                "test_pulse": {
                    "type": "object",
                    "properties": {
                        "enabled": {"type": "boolean"},
                        "frequency": {"type": "integer", "minimum": 1, "maximum": 10000},
                        "amplitude": {"type": "number", "minimum": 0.0, "maximum": 5.0},
                        "width": {"type": "integer", "minimum": 1, "maximum": 1000}
                    }
                },
                "mask": {
                    "type": "object",
                    "properties": {
                        "enabled": {"type": "boolean"},
                        "channels": {"type": "array", "items": {"type": "string"}},
                        "auto_mask": {"type": "boolean"},
                        "threshold": {"type": "number", "minimum": 0.0, "maximum": 100.0}
                    }
                },
                "histogram": {
                    "type": "object",
                    "properties": {
                        "enabled": {"type": "boolean"},
                        "bins": {"type": "integer", "minimum": 10, "maximum": 10000},
                        "range_min": {"type": "number"},
                        "range_max": {"type": "number"},
                        "auto_range": {"type": "boolean"},
                        "log_scale": {"type": "boolean"}
                    }
                },
                "data_output": {
                    "type": "object",
                    "properties": {
                        "format": {"type": "string", "enum": ["raw", "processed", "both"]},
                        "compression": {"type": "boolean"},
                        "file_prefix": {"type": "string"},
                        "output_dir": {"type": "string"},
                        "max_file_size": {"type": "integer", "minimum": 1, "maximum": 10000}
                    }
                },
                "network": {
                    "type": "object",
                    "properties": {
                        "daq_host": {"type": "string"},
                        "daq_port": {"type": "integer", "minimum": 1, "maximum": 65535},
                        "pv_prefix": {"type": "string"},
                        "timeout": {"type": "integer", "minimum": 1, "maximum": 60}
                    }
                }
            },
            "required": ["mode", "channels"]
        }
        
    def load_config(self, config_file: str) -> Dict[str, Any]:
        """
        加载配置文件
        
        Args:
            config_file: 配置文件路径
            
        Returns:
            配置字典
            
        Raises:
            FileNotFoundError: 文件不存在
            json.JSONDecodeError: JSON解析错误
            ValueError: 配置验证错误
        """
        config_path = Path(config_file)
        
        if not config_path.exists():
            raise FileNotFoundError(f"配置文件不存在: {config_file}")
            
        try:
            with open(config_path, 'r', encoding='utf-8') as f:
                config = json.load(f)
                
            logger.info(f"成功加载配置文件: {config_file}")
            
            # 验证配置
            self._validate_config(config)
            
            self.current_config = config
            return config
            
        except json.JSONDecodeError as e:
            logger.error(f"JSON解析错误: {e}")
            raise
        except Exception as e:
            logger.error(f"加载配置文件失败: {e}")
            raise
            
    def save_config(self, config_file: str, config: Dict[str, Any]) -> None:
        """
        保存配置文件
        
        Args:
            config_file: 配置文件路径
            config: 配置字典
            
        Raises:
            ValueError: 配置验证错误
            IOError: 文件写入错误
        """
        try:
            # 验证配置
            self._validate_config(config)
            
            # 确保配置目录存在
            config_path = Path(config_file)
            config_path.parent.mkdir(parents=True, exist_ok=True)
            
            # 添加版本和时间戳信息
            config['version'] = '1.0'
            from datetime import datetime
            config['timestamp'] = datetime.now().isoformat()
            
            # 保存配置
            with open(config_path, 'w', encoding='utf-8') as f:
                json.dump(config, f, indent=2, ensure_ascii=False)
                
            logger.info(f"成功保存配置文件: {config_file}")
            
        except Exception as e:
            logger.error(f"保存配置文件失败: {e}")
            raise
            
    def _validate_config(self, config: Dict[str, Any]) -> None:
        """
        验证配置是否符合模式定义
        
        Args:
            config: 配置字典
            
        Raises:
            ValueError: 配置验证错误
        """
        # 基本验证
        if not isinstance(config, dict):
            raise ValueError("配置必须是字典类型")
            
        # 检查必需字段
        required_fields = self.config_schema.get('required', [])
        for field in required_fields:
            if field not in config:
                raise ValueError(f"缺少必需字段: {field}")
                
        # 检查模式类型
        if 'mode' in config and config['mode'] not in ['expert', 'device', 'user']:
            raise ValueError(f"无效的模式: {config['mode']}")
            
        # 检查通道配置
        if 'channels' in config:
            channels_value = config['channels']
            if isinstance(channels_value, list):
                pass
            elif isinstance(channels_value, dict):
                available = channels_value.get('available')
                default_selected = channels_value.get('default_selected')
                if available is not None and not isinstance(available, list):
                    raise ValueError("channels.available必须是列表类型")
                if default_selected is not None and not isinstance(default_selected, list):
                    raise ValueError("channels.default_selected必须是列表类型")
            else:
                raise ValueError("channels必须是列表或对象类型")
                
        # 检查数值范围
        self._validate_numeric_ranges(config)
        
        logger.debug("配置验证通过")
        
    def _validate_numeric_ranges(self, config: Dict[str, Any]) -> None:
        """验证数值范围"""
        # 检查ADC采样率
        if 'adc' in config and 'sample_rate' in config['adc']:
            sample_rate = config['adc']['sample_rate']
            if not (1000 <= sample_rate <= 1000000):
                raise ValueError(f"采样率超出范围: {sample_rate}")
                
        # 检查阈值
        if 'threshold' in config:
            threshold = config['threshold']
            if 'trigger' in threshold and not (0.0 <= threshold['trigger'] <= 5.0):
                raise ValueError(f"触发阈值超出范围: {threshold['trigger']}")
            if 'noise' in threshold and not (0.0 <= threshold['noise'] <= 1.0):
                raise ValueError(f"噪声阈值超出范围: {threshold['noise']}")
                
        # 检查测试脉冲频率
        if 'test_pulse' in config and 'frequency' in config['test_pulse']:
            freq = config['test_pulse']['frequency']
            if not (1 <= freq <= 10000):
                raise ValueError(f"测试脉冲频率超出范围: {freq}")
                
    def get_config(self) -> Dict[str, Any]:
        """
        获取当前配置
        
        Returns:
            当前配置字典
        """
        return self.current_config.copy()
        
    def update_config(self, updates: Dict[str, Any]) -> None:
        """
        更新配置
        
        Args:
            updates: 更新的配置项
        """
        self.current_config.update(updates)
        
    def get_config_value(self, key: str, default: Any = None) -> Any:
        """
        获取配置值
        
        Args:
            key: 配置键，支持点分路径如 'adc.sample_rate'
            default: 默认值
            
        Returns:
            配置值
        """
        keys = key.split('.')
        value = self.current_config
        
        for k in keys:
            if isinstance(value, dict) and k in value:
                value = value[k]
            else:
                return default
                
        return value
        
    def set_config_value(self, key: str, value: Any) -> None:
        """
        设置配置值
        
        Args:
            key: 配置键，支持点分路径如 'adc.sample_rate'
            value: 配置值
        """
        keys = key.split('.')
        target = self.current_config
        
        for k in keys[:-1]:
            if k not in target:
                target[k] = {}
            target = target[k]
            
        target[keys[-1]] = value
        
    def create_default_config(self, mode: str = 'expert') -> Dict[str, Any]:
        """
        创建默认配置
        
        Args:
            mode: 工作模式
            
        Returns:
            默认配置字典
        """
        default_config = {
            "mode": mode,
            "version": "1.0",
            "channels": ["ch0", "ch1", "ch2", "ch3"],
            "experiment": {
                "name": "TPX4 Test Experiment",
                "run_id": "RUN_001",
                "operator": "Operator",
                "description": "Default configuration"
            },
            "adc": {
                "range": "±5V",
                "sample_rate": 100000,
                "resolution": 14,
                "trigger_source": "internal"
            },
            "threshold": {
                "trigger": 1.0,
                "noise": 0.1,
                "pileup": 2.0
            },
            "gain": "1x",
            "test_pulse": {
                "enabled": False,
                "frequency": 100,
                "amplitude": 1.0,
                "width": 100
            },
            "mask": {
                "enabled": False,
                "channels": [],
                "auto_mask": False,
                "threshold": 50.0
            },
            "histogram": {
                "enabled": True,
                "bins": 1000,
                "range_min": 0,
                "range_max": 100,
                "auto_range": True,
                "log_scale": False
            },
            "data_output": {
                "format": "both",
                "compression": True,
                "file_prefix": "tpx4_data",
                "output_dir": "./data",
                "max_file_size": 1000
            },
            "network": {
                "daq_host": "localhost",
                "daq_port": 8080,
                "pv_prefix": "TPX4",
                "timeout": 5
            }
        }
        
        # 根据模式调整配置
        if mode == 'device':
            default_config.update({
                "device": "Device0",
                "fpga": "FPGA0",
                "function": "DCS"
            })
        elif mode == 'user':
            default_config.update({
                "auto_save": True,
                "plot_update_rate": 10,
                "alarm_threshold": {
                    "rate_high": 10000,
                    "rate_low": 100
                }
            })
            
        return default_config
        
    def load_device_config(self, device_name: str) -> Dict[str, Any]:
        """
        加载设备特定配置
        
        Args:
            device_name: 设备名称
            
        Returns:
            设备配置字典
        """
        device_config_file = self.config_dir / f"{device_name.lower()}_config.json"
        
        if device_config_file.exists():
            return self.load_config(str(device_config_file))
        else:
            logger.warning(f"设备配置文件不存在，使用默认配置: {device_name}")
            return self.create_default_config('device')
            
    def save_device_config(self, device_name: str, config: Dict[str, Any]) -> None:
        """
        保存设备特定配置
        
        Args:
            device_name: 设备名称
            config: 配置字典
        """
        device_config_file = self.config_dir / f"{device_name.lower()}_config.json"
        self.save_config(str(device_config_file), config)
        
    def get_channel_mapping(self) -> Dict[str, str]:
        """
        获取通道映射
        
        Returns:
            通道映射字典
        """
        # 这里定义GUI通道到硬件通道的映射
        channel_mapping = {
            "ch0": "device0.fpga0.adc0",
            "ch1": "device0.fpga0.adc1", 
            "ch2": "device0.fpga0.adc2",
            "ch3": "device0.fpga0.adc3",
            "ch4": "device0.fpga1.adc0",
            "ch5": "device0.fpga1.adc1",
            "ch6": "device0.fpga1.adc2",
            "ch7": "device0.fpga1.adc3",
            "ch8": "device1.fpga0.adc0",
            "ch9": "device1.fpga0.adc1",
            "ch10": "device1.fpga0.adc2",
            "ch11": "device1.fpga0.adc3",
            "ch12": "device1.fpga1.adc0",
            "ch13": "device1.fpga1.adc1",
            "ch14": "device1.fpga1.adc2",
            "ch15": "device1.fpga1.adc3"
        }
        
        return channel_mapping
        
    def get_function_mapping(self) -> Dict[str, str]:
        """
        获取功能映射
        
        Returns:
            功能映射字典
        """
        function_mapping = {
            "DCS": "Digital Control System",
            "ADC": "Analog to Digital Converter", 
            "TDC": "Time to Digital Converter",
            "DAQ": "Data Acquisition"
        }
        
        return function_mapping
        
    def generate_tree_config(self, base_path: str, params: Dict[str, Any]) -> Dict[str, Any]:
        """
        生成树状配置
        
        Args:
            base_path: 基础路径，如 "device0.fpga1.DCS"
            params: 参数字典
            
        Returns:
            树状配置字典
        """
        tree_config = {
            "path": base_path,
            "parameters": params,
            "timestamp": "",
            "version": "1.0"
        }
        
        # 添加参数验证信息
        for param_name, param_value in params.items():
            tree_config["parameters"][param_name] = {
                "value": param_value,
                "type": type(param_value).__name__,
                "writable": True,
                "readable": True
            }
            
        return tree_config
        
    def export_config_for_daq(self, config: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
        """
        导出DAQ系统使用的配置格式
        
        Args:
            config: 配置字典，如果为None则使用当前配置
            
        Returns:
            DAQ配置字典
        """
        if config is None:
            config = self.current_config
            
        daq_config = {
            "header": {
                "version": config.get("version", "1.0"),
                "timestamp": config.get("timestamp", ""),
                "mode": config.get("mode", "expert")
            },
            "system": {
                "channels": config.get("channels", []),
                "adc_config": config.get("adc", {}),
                "threshold_config": config.get("threshold", {}),
                "gain_config": config.get("gain", "1x"),
                "test_pulse_config": config.get("test_pulse", {}),
                "mask_config": config.get("mask", {})
            },
            "histogram": config.get("histogram", {}),
            "data_output": config.get("data_output", {}),
            "network": config.get("network", {})
        }
        
        # 添加实验信息
        if "experiment" in config:
            daq_config["experiment"] = config["experiment"]
            
        # 添加设备特定配置
        if "device" in config:
            daq_config["device"] = {
                "name": config["device"],
                "fpga": config.get("fpga", "FPGA0"),
                "function": config.get("function", "DCS")
            }
            
        return daq_config
        
    def import_config_from_daq(self, daq_config: Dict[str, Any]) -> Dict[str, Any]:
        """
        从DAQ配置导入
        
        Args:
            daq_config: DAQ配置字典
            
        Returns:
            GUI配置字典
        """
        gui_config = {
            "version": daq_config["header"]["version"],
            "timestamp": daq_config["header"]["timestamp"],
            "mode": daq_config["header"]["mode"]
        }
        
        # 导入系统配置
        if "system" in daq_config:
            system = daq_config["system"]
            gui_config.update({
                "channels": system.get("channels", []),
                "adc": system.get("adc_config", {}),
                "threshold": system.get("threshold_config", {}),
                "gain": system.get("gain_config", "1x"),
                "test_pulse": system.get("test_pulse_config", {}),
                "mask": system.get("mask_config", {})
            })
            
        # 导入其他配置
        for key in ["histogram", "data_output", "network", "experiment", "device"]:
            if key in daq_config:
                gui_config[key] = daq_config[key]
                
        return gui_config
        
    def create_config_template(self, template_name: str) -> Dict[str, Any]:
        """
        创建配置模板
        
        Args:
            template_name: 模板名称
            
        Returns:
            配置模板字典
        """
        templates = {
            "high_rate": {
                "name": "高计数率模式",
                "description": "适用于高计数率实验的配置",
                "adc": {
                    "sample_rate": 500000,
                    "resolution": 12
                },
                "threshold": {
                    "trigger": 0.5,
                    "noise": 0.05
                },
                "histogram": {
                    "bins": 2000,
                    "auto_range": True
                }
            },
            "high_resolution": {
                "name": "高分辨率模式", 
                "description": "适用于需要高能量分辨率的实验",
                "adc": {
                    "sample_rate": 100000,
                    "resolution": 16
                },
                "threshold": {
                    "trigger": 1.0,
                    "noise": 0.02
                },
                "histogram": {
                    "bins": 5000,
                    "auto_range": False,
                    "range_min": 0,
                    "range_max": 100
                }
            },
            "timing": {
                "name": "时间测量模式",
                "description": "适用于时间测量的配置", 
                "adc": {
                    "sample_rate": 1000000,
                    "resolution": 8
                },
                "threshold": {
                    "trigger": 0.8,
                    "noise": 0.1
                },
                "test_pulse": {
                    "enabled": True,
                    "frequency": 1000
                }
            }
        }
        
        return templates.get(template_name, {})
        
    def list_saved_configs(self) -> List[str]:
        """
        列出已保存的配置文件
        
        Returns:
            配置文件列表
        """
        configs = []
        
        if self.config_dir.exists():
            for file in self.config_dir.glob("*.json"):
                configs.append(file.stem)
                
        return configs
        
    def delete_config(self, config_name: str) -> bool:
        """
        删除配置文件
        
        Args:
            config_name: 配置名称（不含扩展名）
            
        Returns:
            是否成功删除
        """
        config_file = self.config_dir / f"{config_name}.json"
        
        try:
            if config_file.exists():
                config_file.unlink()
                logger.info(f"删除配置文件: {config_name}")
                return True
            else:
                logger.warning(f"配置文件不存在: {config_name}")
                return False
        except Exception as e:
            logger.error(f"删除配置文件失败: {e}")
            return False


# 全局配置管理器实例
config_manager = ConfigManager()
