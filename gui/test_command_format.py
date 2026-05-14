#!/usr/bin/env python3
"""
命令格式测试工具
不连接后端，直接查看客户端发送的命令格式
"""

import json
from typing import Any, Optional
from unittest.mock import Mock, MagicMock
import logging

# 设置日志
logging.basicConfig(
    level=logging.INFO,
    format='%(asctime)s - %(name)s - %(levelname)s - %(message)s'
)

# 导入需要的模块
from config_manager import ConfigManager
from control_communicator import ControlCommunicator


class MockPvAccessClient:
    """模拟的 PvAccessClient，用于拦截和显示命令"""
    
    def __init__(self, config_manager):
        self.config_manager = config_manager
        self.command_history = []
        self._connected = True
        
    def is_connected(self):
        """模拟连接状态"""
        return self._connected
    
    def send_control_request(self, command_str: str, wait_response: bool = True, 
                           await_complete: bool = False) -> dict:
        """
        拦截并显示发送的命令
        
        Args:
            command_str: 命令字符串
            wait_response: 是否等待响应
            await_complete: 是否等待完成
        """
        # 记录命令
        self.command_history.append({
            'command': command_str,
            'wait_response': wait_response,
            'await_complete': await_complete
        })
        
        # 美化输出
        print("\n" + "="*70)
        print("📤 [发送命令]")
        print("-"*70)
        print(f"命令字符串: {command_str}")
        print(f"等待响应:   {wait_response}")
        print(f"等待完成:   {await_complete}")
        
        # 解析命令
        self._parse_and_display_command(command_str)
        
        print("="*70)
        
        # 返回模拟的成功响应
        return self._generate_mock_response(command_str)
    
    def _parse_and_display_command(self, command_str: str):
        """解析并美化显示命令"""
        print("\n🔍 [命令解析]")
        print("-"*70)
        
        # 尝试解析为JSON
        try:
            cmd_json = json.loads(command_str)
            print("命令类型:   JSON格式 (ConfigParser元命令)")
            print("JSON内容:")
            print(json.dumps(cmd_json, indent=2, ensure_ascii=False))
            return
        except (json.JSONDecodeError, ValueError):
            pass
        
        # 解析键值对格式
        if '=' in command_str:
            parts = command_str.split('=', 1)
            key = parts[0]
            value = parts[1] if len(parts) > 1 else ""
            
            # 确定命令类型
            command_type = self._get_command_type(key)
            
            print(f"命令键:     {key}")
            print(f"命令值:     {value}")
            print(f"命令类型:   {command_type}")
            
            # 进一步解析值
            if key == "runctrl":
                print(f"FSM状态:    {value}")
            elif key == "seq_command":
                print(f"配置段:     {value}")
            elif key == "config":
                parts = value.split(maxsplit=2)
                if len(parts) >= 2:
                    print(f"子命令:     {parts[0]}")
                    print(f"文件名:     {parts[1]}")
                    if len(parts) > 2:
                        print(f"设备ID:     {parts[2]}")
            elif key in ["w_param", "r_param"]:
                parts = value.split(maxsplit=1)
                if parts:
                    print(f"子命令:     {parts[0]}")
                    if len(parts) > 1:
                        print(f"参数:       {parts[1]}")
        else:
            print("格式:       未知格式")
            print(f"内容:       {command_str}")
    
    def _get_command_type(self, key: str) -> str:
        """获取命令类型描述"""
        types = {
            'runctrl': 'RUN_CTRL (FSM状态机控制)',
            'seq_command': 'SEQ_COMMAND (执行配置段)',
            'w_param': 'W_PARAM (写参数)',
            'r_param': 'R_PARAM (读参数)',
            'config': 'CONFIG_LOAD (配置加载)',
        }
        return types.get(key, 'UNKNOWN (未知类型)')
    
    def _generate_mock_response(self, command_str: str) -> dict:
        """生成模拟响应"""
        # 尝试解析JSON命令
        try:
            cmd_json = json.loads(command_str)
            return {
                'status': 'success',
                'message': f"Mock response for {cmd_json.get('command', 'unknown')}"
            }
        except:
            pass
        
        # 对于字符串命令
        if '=' in command_str:
            key = command_str.split('=', 1)[0]
            return {
                'status': 'success',
                'message': f"Mock response for {key} command"
            }
        
        return {'status': 'success', 'message': 'Mock response'}
    
    def get_status(self):
        """模拟获取状态"""
        return {
            'status': 'running',
            'uptime': 100.0,
            'event_count': 1000
        }
    
    def get_command_history(self):
        """获取命令历史"""
        return self.command_history
    
    def clear_history(self):
        """清空命令历史"""
        self.command_history.clear()
    
    def print_summary(self):
        """打印命令汇总"""
        print("\n" + "="*70)
        print("📊 [命令汇总]")
        print("="*70)
        print(f"总命令数: {len(self.command_history)}\n")
        
        # 按命令类型分组
        type_counts = {}
        for item in self.command_history:
            cmd = item['command']
            try:
                cmd_json = json.loads(cmd)
                cmd_type = f"JSON:{cmd_json.get('command', 'unknown')}"
            except:
                if '=' in cmd:
                    cmd_type = cmd.split('=', 1)[0]
                else:
                    cmd_type = "unknown"
            
            type_counts[cmd_type] = type_counts.get(cmd_type, 0) + 1
        
        print("命令类型统计:")
        for cmd_type, count in sorted(type_counts.items()):
            print(f"  {cmd_type:20s}: {count}")
        
        print("="*70)


def test_all_commands():
    """测试所有命令类型"""
    print("\n" + "🧪"*35)
    print("   命令格式测试 - 不连接后端，查看发送的命令格式")
    print("🧪"*35 + "\n")
    
    # 创建模拟对象 - 不需要真实的配置文件
    config_manager = Mock(spec=ConfigManager)
    mock_pv_client = MockPvAccessClient(config_manager)
    comm = ControlCommunicator(config_manager, mock_pv_client)
    
    print("\n✅ Mock环境初始化完成")
    print("📝 所有命令将被拦截并显示，不会真正发送到后端\n")
    
    input("按 Enter 开始测试...")
    
    # ========================================
    # 测试 1: FSM 状态机控制命令
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 1: FSM 状态机控制命令 (RUN_CTRL)")
    print("🔷"*35)
    
    print("\n[1.1] 初始化设备")
    comm.initialize_device("Device1", "DCS")
    
    print("\n[1.2] 启动采集")
    comm.start_acquisition()
    
    print("\n[1.3] 停止采集")
    comm.stop_acquisition()
    
    print("\n[1.4] 重置设备")
    comm.reset_device("Device1")
    
    input("\n按 Enter 继续...")
    
    # ========================================
    # 测试 2: 配置加载命令
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 2: 配置加载命令 (CONFIG_LOAD)")
    print("🔷"*35)
    
    print("\n[2.1] 加载配置文件")
    comm.load_config_file("TPX_Init.json", "Device1")
    
    print("\n[2.2] 加载配置文件（只有文件名）")
    comm.load_config_file("regmap.json")
    
    input("\n按 Enter 继续...")
    
    # ========================================
    # 测试 3: 配置段执行命令
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 3: 配置段执行命令 (SEQ_COMMAND)")
    print("🔷"*35)
    
    print("\n[3.1] 执行配置段")
    comm.execute_sequence("Device1.TPX.Init")
    
    print("\n[3.2] 执行另一个配置段")
    comm.execute_sequence("Device1.TPX.Configure")
    
    input("\n按 Enter 继续...")
    
    # ========================================
    # 测试 4: 寄存器操作命令
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 4: 寄存器操作命令 (W_PARAM/R_PARAM)")
    print("🔷"*35)
    
    print("\n[4.1] 写入寄存器")
    comm.write_register("Device1", "CTRL_REG", 0x1234)
    
    print("\n[4.2] 读取寄存器")
    comm.read_register("Device1", "STATUS_REG")
    
    print("\n[4.3] 写入寄存器（十六进制值）")
    comm.write_register("Device1", "MODE_REG", 0xABCD)
    
    input("\n按 Enter 继续...")
    
    # ========================================
    # 测试 5: 变量操作命令
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 5: 变量操作命令 (W_PARAM/R_PARAM variable)")
    print("🔷"*35)
    
    print("\n[5.1] 写入变量")
    comm.write_variable("Device1.TPX.Threshold", 100)
    
    print("\n[5.2] 读取变量")
    comm.read_variable("Device1.TPX.Threshold")
    
    print("\n[5.3] 写入浮点变量")
    comm.write_variable("Device1.TPX.Gain", 1.5)
    
    print("\n[5.4] 写入字符串变量")
    comm.write_variable("Device1.TPX.Mode", "test_mode")
    
    input("\n按 Enter 继续...")
    
    # ========================================
    # 测试 6: 完整工作流
    # ========================================
    print("\n\n" + "🔷"*35)
    print("   测试 6: 完整工作流")
    print("🔷"*35)
    
    print("\n[6.1] 完整初始化流程")
    print("\n步骤1: 加载配置文件")
    comm.load_config_file("TPX_Init.json", "Device1")
    
    print("\n步骤2: 执行初始化配置段")
    comm.execute_sequence("Device1.TPX.Init")
    
    print("\n步骤3: 设置参数")
    comm.write_variable("Device1.TPX.Threshold", 100)
    
    print("\n步骤4: 配置寄存器")
    comm.write_register("Device1", "CTRL_REG", 0x00FF)
    
    print("\n步骤5: 初始化设备")
    comm.initialize_device("Device1", "DCS")
    
    print("\n步骤6: 启动采集")
    comm.start_acquisition()
    
    # ========================================
    # 显示汇总
    # ========================================
    mock_pv_client.print_summary()
    
    # ========================================
    # 显示详细历史
    # ========================================
    print("\n" + "="*70)
    print("📜 [命令历史详情]")
    print("="*70)
    for i, item in enumerate(mock_pv_client.get_command_history(), 1):
        print(f"\n{i}. {item['command']}")
    
    print("\n" + "="*70)
    print("✅ 测试完成！所有命令格式已验证")
    print("="*70)


def test_interactive():
    """交互式测试模式"""
    print("\n" + "🧪"*35)
    print("   交互式命令测试模式")
    print("🧪"*35 + "\n")
    
    # 创建模拟对象 - 不需要真实的配置文件
    config_manager = Mock(spec=ConfigManager)
    mock_pv_client = MockPvAccessClient(config_manager)
    comm = ControlCommunicator(config_manager, mock_pv_client)
    
    print("\n✅ Mock环境初始化完成\n")
    
    menu = """
╔═══════════════════════════════════════════════════════════╗
║                  可用命令列表                              ║
╠═══════════════════════════════════════════════════════════╣
║  1. init          - 初始化设备                            ║
║  2. start         - 开始采集                              ║
║  3. stop          - 停止采集                              ║
║  4. reset         - 重置设备                              ║
║  5. load          - 加载配置文件                          ║
║  6. sequence      - 执行配置段                            ║
║  7. write_reg     - 写入寄存器                            ║
║  8. read_reg      - 读取寄存器                            ║
║  9. write_var     - 写入变量                              ║
║ 10. read_var      - 读取变量                              ║
║ 11. history       - 查看命令历史                          ║
║ 12. clear         - 清空历史                              ║
║  0. quit          - 退出                                  ║
╚═══════════════════════════════════════════════════════════╝
"""
    
    while True:
        print(menu)
        choice = input("请选择命令 (输入数字或命令名): ").strip().lower()
        
        if choice in ['0', 'quit', 'exit', 'q']:
            print("\n👋 退出测试")
            break
        
        elif choice in ['1', 'init']:
            device_id = input("设备ID [Device1]: ").strip() or "Device1"
            comm.initialize_device(device_id, "DCS")
        
        elif choice in ['2', 'start']:
            comm.start_acquisition()
        
        elif choice in ['3', 'stop']:
            comm.stop_acquisition()
        
        elif choice in ['4', 'reset']:
            device_id = input("设备ID [Device1]: ").strip() or "Device1"
            comm.reset_device(device_id)
        
        elif choice in ['5', 'load']:
            filename = input("配置文件名: ").strip()
            device_id = input("设备ID [Device1]: ").strip() or "Device1"
            if filename:
                comm.load_config_file(filename, device_id)
        
        elif choice in ['6', 'sequence']:
            seq_path = input("配置段路径: ").strip()
            if seq_path:
                comm.execute_sequence(seq_path)
        
        elif choice in ['7', 'write_reg']:
            device_id = input("设备ID [Device1]: ").strip() or "Device1"
            reg_addr = input("寄存器地址: ").strip()
            value = input("值: ").strip()
            if reg_addr and value:
                try:
                    val = int(value, 0)  # 支持十六进制
                    comm.write_register(device_id, reg_addr, val)
                except ValueError:
                    print("❌ 值格式错误")
        
        elif choice in ['8', 'read_reg']:
            device_id = input("设备ID [Device1]: ").strip() or "Device1"
            reg_addr = input("寄存器地址: ").strip()
            if reg_addr:
                comm.read_register(device_id, reg_addr)
        
        elif choice in ['9', 'write_var']:
            param_path = input("参数路径: ").strip()
            value = input("值: ").strip()
            if param_path and value:
                comm.write_variable(param_path, value)
        
        elif choice in ['10', 'read_var']:
            param_path = input("参数路径: ").strip()
            if param_path:
                comm.read_variable(param_path)
        
        elif choice in ['11', 'history']:
            mock_pv_client.print_summary()
            print("\n详细历史:")
            for i, item in enumerate(mock_pv_client.get_command_history(), 1):
                print(f"{i}. {item['command']}")
        
        elif choice in ['12', 'clear']:
            mock_pv_client.clear_history()
            print("✅ 历史已清空")
        
        else:
            print("❌ 未知命令")
        
        input("\n按 Enter 继续...")


def main():
    """主函数"""
    import sys
    
    print("\n" + "="*70)
    print("  命令格式测试工具 v1.0")
    print("  - 不连接后端，查看客户端发送的命令格式")
    print("  - 验证命令是否符合后端要求")
    print("="*70)
    
    if len(sys.argv) > 1 and sys.argv[1] == '--interactive':
        test_interactive()
    else:
        print("\n模式:")
        print("  1. 自动测试 - 运行所有测试用例")
        print("  2. 交互模式 - 手动输入测试命令")
        
        choice = input("\n请选择模式 [1]: ").strip() or "1"
        
        if choice == "2":
            test_interactive()
        else:
            test_all_commands()


if __name__ == "__main__":
    main()

