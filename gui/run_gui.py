#!/usr/bin/env python3
"""
TPX4 DAQ GUI 启动脚本
"""
import sys
import os
import argparse
from pathlib import Path

# 添加当前目录到Python路径
current_dir = Path(__file__).parent
sys.path.insert(0, str(current_dir))

def main():
    """主函数"""
    parser = argparse.ArgumentParser(description='TPX4 DAQ GUI')
    parser.add_argument('--config', '-c', 
                       default='tpx4gui.json',
                       help='配置文件路径')
    parser.add_argument('--host', '-H',
                       default=None,
                       help='DAQ服务器主机名（默认从配置文件 network.daq_host 读取）')
    parser.add_argument('--port', '-p',
                       type=int,
                       default=None,
                       help='DAQ服务器端口（默认从配置文件 network.daq_port 读取）')
    parser.add_argument('--no-pva',
                       action='store_true',
                       help='禁用pvAccess，使用模拟模式')
    parser.add_argument('--debug',
                       action='store_true',
                       help='启用调试模式')
    
    args = parser.parse_args()
    
    # 设置环境变量
    if args.no_pva:
        os.environ['PVA_DISABLE'] = '1'
        
    if args.debug:
        os.environ['DEBUG'] = '1'
        
    # 导入主模块
    try:
        from tpx4_gui_main import main as gui_main
        # 将 CLI host/port 传入 GUI 主程序
        gui_main(host=args.host, port=args.port)
    except ImportError as e:
        print(f"导入错误: {e}")
        print("请确保所有依赖模块已正确安装")
        sys.exit(1)
        
if __name__ == "__main__":
    main()