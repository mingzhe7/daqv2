#!/usr/bin/env python3
"""
TPX4 DAQ GUI 安装和设置脚本
"""

import os
import sys
import subprocess
import shutil
from pathlib import Path

def check_python_version():
    """检查Python版本"""
    print(f"Python版本: {sys.version}")
    if sys.version_info < (3, 7):
        print("错误: 需要Python 3.7或更高版本")
        return False
    return True

def install_dependencies():
    """安装依赖包"""
    print("\n=== 安装依赖包 ===")
    
    try:
        # 升级pip
        subprocess.run([sys.executable, "-m", "pip", "install", "--upgrade", "pip"], 
                      check=True)
        
        # 安装基础依赖
        subprocess.run([sys.executable, "-m", "pip", "install", "-r", "requirements.txt"], 
                      check=True)
        
        print("✓ 依赖包安装成功")
        return True
        
    except subprocess.CalledProcessError as e:
        print(f"✗ 依赖包安装失败: {e}")
        return False

def create_directories():
    """创建必要的目录"""
    print("\n=== 创建目录结构 ===")
    
    directories = [
        "configs",
        "data", 
        "logs",
        "exports"
    ]
    
    for dir_name in directories:
        Path(dir_name).mkdir(exist_ok=True)
        print(f"✓ 创建目录: {dir_name}")
        
    return True

def setup_permissions():
    """设置文件权限"""
    print("\n=== 设置文件权限 ===")
    
    # 设置可执行文件权限
    executable_files = [
        "run_gui.py",
        "test_gui.py"
    ]
    
    for file in executable_files:
        if Path(file).exists():
            os.chmod(file, 0o755)
            print(f"✓ 设置执行权限: {file}")
            
    return True

def create_config_template():
    """创建配置模板"""
    print("\n=== 创建配置模板 ===")
    
    config_dir = Path("configs")
    
    # 创建设备配置文件
    device0_config = {
        "device_id": "device0",
        "name": "TPX4 Detector 0",
        "fpgas": {
            "fpga0": {
                "channels": ["ch0", "ch1", "ch2", "ch3"],
                "function": "DCS",
                "status": "online"
            },
            "fpga1": {
                "channels": ["ch4", "ch5", "ch6", "ch7"],
                "function": "ADC", 
                "status": "online"
            }
        },
        "calibration": {
            "status": "calibrated",
            "date": "2024-01-01",
            "parameters": {
                "gain": [1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0],
                "offset": [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
            }
        }
    }
    
    with open(config_dir / "device0_config.json", "w") as f:
        import json
        json.dump(device0_config, f, indent=2)
        
    print("✓ 创建设备配置模板")
    
    # 创建实验配置模板
    experiment_config = {
        "name": "Test Experiment",
        "run_id": "RUN_001",
        "operator": "Test Operator",
        "description": "Test experiment configuration",
        "start_time": "2024-01-01T10:00:00Z",
        "expected_duration": 3600,
        "data_targets": {
            "raw_data": true,
            "histograms": true,
            "statistics": true
        }
    }
    
    with open(config_dir / "experiment_template.json", "w") as f:
        json.dump(experiment_config, f, indent=2)
        
    print("✓ 创建实验配置模板")
    
    return True

def check_optional_dependencies():
    """检查可选依赖"""
    print("\n=== 检查可选依赖 ===")
    
    optional_deps = {
        "pvaccess": "EPICS pvAccess支持",
        "pydm": "PyDM框架支持",
        "pyepics": "EPICS通道访问支持"
    }
    
    for dep, desc in optional_deps.items():
        try:
            __import__(dep)
            print(f"✓ {dep}: {desc} - 已安装")
        except ImportError:
            print(f"✗ {dep}: {desc} - 未安装 (可选)")
            
    return True

def create_startup_script():
    """创建启动脚本"""
    print("\n=== 创建启动脚本 ===")
    
    # Windows批处理文件
    if sys.platform.startswith('win'):
        batch_content = """@echo off
echo Starting TPX4 DAQ GUI...
python run_gui.py %*
pause
"""
        with open("start_gui.bat", "w") as f:
            f.write(batch_content)
        print("✓ 创建Windows启动脚本: start_gui.bat")
        
    # Unix shell脚本
    else:
        shell_content = """#!/bin/bash
echo "Starting TPX4 DAQ GUI..."
python3 run_gui.py "$@"
"""
        with open("start_gui.sh", "w") as f:
            f.write(shell_content)
        os.chmod("start_gui.sh", 0o755)
        print("✓ 创建Unix启动脚本: start_gui.sh")
        
    return True

def main():
    """主设置函数"""
    print("TPX4 DAQ GUI 设置程序")
    print("=" * 50)
    
    # 检查Python版本
    if not check_python_version():
        return 1
        
    # 安装依赖
    if not install_dependencies():
        return 1
        
    # 创建目录
    if not create_directories():
        return 1
        
    # 设置权限
    if not setup_permissions():
        return 1
        
    # 创建配置模板
    if not create_config_template():
        return 1
        
    # 检查可选依赖
    check_optional_dependencies()
    
    # 创建启动脚本
    if not create_startup_script():
        return 1
        
    print("\n" + "=" * 50)
    print("✅ 设置完成！")
    print("\n使用方法:")
    print("  1. 运行GUI: python run_gui.py")
    print("  2. 或使用启动脚本")
    print("  3. 测试: python test_gui.py")
    print("\n配置文件位置:")
    print("  - 主配置: tpx4gui.json")
    print("  - 设备配置: configs/")
    print("  - 数据输出: data/")
    print("  - 日志文件: logs/")
    
    return 0

if __name__ == "__main__":
    sys.exit(main())