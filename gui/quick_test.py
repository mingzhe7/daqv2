#!/usr/bin/env python3
"""
快速命令格式测试
只需运行此脚本即可查看所有命令格式，无需后端连接
"""

from unittest.mock import Mock
from control_communicator import ControlCommunicator


# 创建 Mock PV 客户端，拦截并打印命令
class CommandSpy:
    def __init__(self):
        self.commands = []
    
    def is_connected(self):
        return True
    
    def send_control_request(self, cmd, **kwargs):
        self.commands.append(cmd)
        print(f"  → {cmd}")
        return {'status': 'success'}
    
    def get_status(self):
        return {'status': 'running'}


def main():
    print("\n" + "="*70)
    print("  快速命令格式测试 - 查看发送的命令字符串")
    print("="*70 + "\n")
    
    # 初始化 - 不需要真实的配置文件
    config_manager = Mock()  # 使用 Mock 对象
    spy = CommandSpy()
    comm = ControlCommunicator(config_manager, spy)
    
    # 测试所有命令类型
    print("【1. FSM 状态控制】")
    comm.initialize_device("Device1", "DCS")
    comm.start_acquisition()
    comm.stop_acquisition()
    
    print("\n【2. 配置加载】(新命令格式)")
    comm.load_config_file("TPX_Init.json", "Device1")
    
    print("\n【3. 配置段执行】")
    comm.execute_sequence("Device1.TPX.Init")
    
    print("\n【4. 寄存器操作】")
    comm.write_register("Device1", "CTRL_REG", 0x1234)
    comm.read_register("Device1", "STATUS_REG")
    
    print("\n【5. 变量操作】")
    comm.write_variable("Device1.TPX.Threshold", 100)
    comm.read_variable("Device1.TPX.Threshold")
    
    # 汇总
    print("\n" + "="*70)
    print(f"✅ 测试完成！共发送 {len(spy.commands)} 条命令")
    print("="*70)
    
    print("\n命令列表:")
    for i, cmd in enumerate(spy.commands, 1):
        print(f"{i:2d}. {cmd}")
    
    print("\n" + "="*70)


if __name__ == "__main__":
    main()

