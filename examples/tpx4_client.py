#!/usr/bin/env python3
"""
TPX4 数据采集系统 - Python 客户端
版本: 1.0
日期: 2025-11-06

使用方法:
    python tpx4_client.py --help
"""

import argparse
import json
import time
from p4p.client.thread import Context

class TPX4Client:
    """TPX4 系统客户端类"""
    
    def __init__(self, server='10.1.53.220', pv_prefix='TPX4'):
        """
        初始化客户端
        
        Args:
            server: 服务器 IP 地址
            pv_prefix: PV 前缀（默认 TPX4）
        """
        self.ctx = Context('pva')
        self.pv_prefix = pv_prefix
        self.server = server
        print(f"✓ 连接到服务器: {server}")
        print(f"✓ PV 前缀: {pv_prefix}")
    
    def send_command(self, command, wait_time=0.2):
        """
        发送命令并返回响应
        
        Args:
            command: 命令字符串
            wait_time: 等待响应的时间（秒）
            
        Returns:
            dict: 解析后的 JSON 响应
        """
        try:
            # 发送命令
            self.ctx.put(f'{self.pv_prefix}:Control', {'Request': command})
            print(f"→ 命令已发送: {command}")
            
            # 等待处理
            time.sleep(wait_time)
            
            # 获取响应
            response_str = self.ctx.get(f'{self.pv_prefix}:Control.Response')
            
            # 解析 JSON
            try:
                response = json.loads(response_str)
                return response
            except json.JSONDecodeError:
                return {'status': 'error', 'message': response_str}
                
        except Exception as e:
            return {'status': 'error', 'message': str(e)}
    
    def init(self):
        """初始化系统"""
        print("\n[1/3] 正在初始化系统...")
        result = self.send_command('runctrl=init')
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def start(self):
        """启动采集"""
        print("\n[2/3] 正在启动数据采集...")
        result = self.send_command('runctrl=start')
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def stop(self):
        """停止采集"""
        print("\n[3/3] 正在停止数据采集...")
        result = self.send_command('runctrl=stop')
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def load_config(self, filename, device='Device1'):
        """加载配置文件"""
        print(f"\n正在加载配置文件: {filename} (设备: {device})...")
        cmd = f'config=loadConfig {filename} {device}'
        result = self.send_command(cmd)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def write_register(self, reg_name, value, device='Device1'):
        """写入寄存器"""
        print(f"\n正在写入寄存器: {reg_name} = {value} (设备: {device})...")
        cmd = f'w_param=write {reg_name} {value} {device}'
        result = self.send_command(cmd)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def read_register(self, reg_name, device='Device1'):
        """读取寄存器（异步）"""
        print(f"\n正在读取寄存器: {reg_name} (设备: {device})...")
        print("⚠️  注意: 读取是异步的，结果会通过 MonitorStream 返回")
        cmd = f'r_param=read {reg_name} {device}'
        result = self.send_command(cmd)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def write_variable(self, param_path, value):
        """写入配置变量"""
        print(f"\n正在写入变量: {param_path} = {value}...")
        cmd = f'w_param=variable {param_path} {value}'
        result = self.send_command(cmd)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def read_variable(self, param_path):
        """读取配置变量"""
        print(f"\n正在读取变量: {param_path}...")
        cmd = f'r_param=variable {param_path}'
        result = self.send_command(cmd, wait_time=0.5)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def execute_sequence(self, seq_name):
        """执行命令序列"""
        print(f"\n正在执行序列: {seq_name}...")
        cmd = f'seq_command={seq_name}'
        result = self.send_command(cmd)
        print(f"← 响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        return result
    
    def monitor_stream(self, callback=None, duration=10):
        """
        监控异步消息流
        
        Args:
            callback: 回调函数，接收消息字符串
            duration: 监控时长（秒）
        """
        print(f"\n开始监控 MonitorStream (持续 {duration} 秒)...")
        print("按 Ctrl+C 提前停止")
        
        def default_callback(value):
            if value:
                print(f"[MonitorStream] {value}")
        
        cb = callback or default_callback
        
        try:
            subscription = self.ctx.monitor(
                f'{self.pv_prefix}:Control.MonitorStream',
                cb
            )
            time.sleep(duration)
            subscription.close()
            print("✓ 监控结束")
        except KeyboardInterrupt:
            print("\n✓ 监控被用户中断")
    
    def get_response(self):
        """获取当前响应值"""
        response_str = self.ctx.get(f'{self.pv_prefix}:Control.Response')
        try:
            return json.loads(response_str)
        except:
            return {'raw': response_str}
    
    def get_monitor_stream(self):
        """获取当前 MonitorStream 值"""
        return self.ctx.get(f'{self.pv_prefix}:Control.MonitorStream')
    
    def get_pv_info(self):
        """获取 PV 信息"""
        print(f"\n查询 PV 信息: {self.pv_prefix}:Control")
        try:
            structure = self.ctx.get(f'{self.pv_prefix}:Control')
            print(f"PV 结构:\n{structure}")
        except Exception as e:
            print(f"错误: {e}")
    
    def close(self):
        """关闭连接"""
        self.ctx.close()
        print("\n✓ 连接已关闭")


def main():
    """主函数"""
    parser = argparse.ArgumentParser(
        description='TPX4 数据采集系统 Python 客户端',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog='''
示例:
  # 运行完整采集流程
  python tpx4_client.py --workflow
  
  # 初始化系统
  python tpx4_client.py --init
  
  # 发送自定义命令
  python tpx4_client.py --command "runctrl=init"
  
  # 写入寄存器
  python tpx4_client.py --write-reg CTRL_REG 0x0001
  
  # 读取变量
  python tpx4_client.py --read-var Device1.threshold
  
  # 监控异步消息
  python tpx4_client.py --monitor 30
        '''
    )
    
    parser.add_argument('--server', default='10.1.53.220', help='服务器 IP 地址')
    parser.add_argument('--prefix', default='TPX4', help='PV 前缀')
    
    # 命令选项
    parser.add_argument('--workflow', action='store_true', help='运行完整工作流程')
    parser.add_argument('--init', action='store_true', help='初始化系统')
    parser.add_argument('--start', action='store_true', help='启动采集')
    parser.add_argument('--stop', action='store_true', help='停止采集')
    parser.add_argument('--command', type=str, help='发送自定义命令')
    parser.add_argument('--load-config', type=str, metavar='FILE', help='加载配置文件')
    parser.add_argument('--write-reg', nargs=2, metavar=('REG', 'VALUE'), help='写入寄存器')
    parser.add_argument('--read-reg', type=str, metavar='REG', help='读取寄存器')
    parser.add_argument('--write-var', nargs=2, metavar=('PATH', 'VALUE'), help='写入变量')
    parser.add_argument('--read-var', type=str, metavar='PATH', help='读取变量')
    parser.add_argument('--sequence', type=str, metavar='NAME', help='执行序列')
    parser.add_argument('--monitor', type=int, metavar='SECONDS', help='监控消息流（秒）')
    parser.add_argument('--info', action='store_true', help='显示 PV 信息')
    parser.add_argument('--get-response', action='store_true', help='获取当前响应')
    
    args = parser.parse_args()
    
    # 创建客户端
    client = TPX4Client(server=args.server, pv_prefix=args.prefix)
    
    try:
        # 执行相应的操作
        if args.workflow:
            # 完整工作流程
            print("\n" + "="*50)
            print("运行完整采集工作流程")
            print("="*50)
            
            client.load_config('device_config.json')
            time.sleep(1)
            
            client.init()
            time.sleep(1)
            
            client.write_variable('Device1.threshold', '100')
            time.sleep(1)
            
            client.start()
            print("\n正在采集数据 (5秒)...")
            time.sleep(5)
            
            client.stop()
            
            print("\n" + "="*50)
            print("工作流程完成")
            print("="*50)
            
        elif args.init:
            client.init()
        elif args.start:
            client.start()
        elif args.stop:
            client.stop()
        elif args.command:
            result = client.send_command(args.command)
            print(f"\n响应: {json.dumps(result, indent=2, ensure_ascii=False)}")
        elif args.load_config:
            client.load_config(args.load_config)
        elif args.write_reg:
            client.write_register(args.write_reg[0], args.write_reg[1])
        elif args.read_reg:
            client.read_register(args.read_reg)
        elif args.write_var:
            client.write_variable(args.write_var[0], args.write_var[1])
        elif args.read_var:
            client.read_variable(args.read_var)
        elif args.sequence:
            client.execute_sequence(args.sequence)
        elif args.monitor:
            client.monitor_stream(duration=args.monitor)
        elif args.info:
            client.get_pv_info()
        elif args.get_response:
            response = client.get_response()
            print(f"\n当前响应: {json.dumps(response, indent=2, ensure_ascii=False)}")
        else:
            parser.print_help()
            
    except KeyboardInterrupt:
        print("\n\n✓ 被用户中断")
    except Exception as e:
        print(f"\n✗ 错误: {e}")
        import traceback
        traceback.print_exc()
    finally:
        client.close()


if __name__ == '__main__':
    main()




