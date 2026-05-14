#!/usr/bin/env python3
"""
命令使用示例
演示如何使用 ControlCommunicator 的各种命令方法
"""

from control_communicator import ControlCommunicator
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient


def example_basic_commands(comm: ControlCommunicator):
    """基本命令示例"""
    print("=== 基本命令示例 ===\n")
    
    # 1. 初始化设备
    print("1. 初始化设备...")
    comm.initialize_device("Device1", "DCS")
    
    # 2. 启动采集
    print("2. 启动数据采集...")
    comm.start_acquisition()
    
    # 3. 停止采集
    print("3. 停止数据采集...")
    comm.stop_acquisition()
    
    # 4. 重置设备
    print("4. 重置设备...")
    comm.reset_device("Device1")


def example_config_commands(comm: ControlCommunicator):
    """配置命令示例"""
    print("\n=== 配置命令示例 ===\n")
    
    # 1. 加载配置文件（使用新的 config=loadConfig 格式）
    print("1. 加载配置文件...")
    def on_config_loaded(success, message):
        if success:
            print(f"   ✓ {message}")
        else:
            print(f"   ✗ 加载失败: {message}")
    
    comm.load_config_file("TPX_Init.json", "Device1", on_config_loaded)
    
    # 2. 执行配置段
    print("2. 执行配置段...")
    def on_sequence_executed(success, message):
        if success:
            print(f"   ✓ {message}")
        else:
            print(f"   ✗ 执行失败: {message}")
    
    comm.execute_sequence("Device1.TPX.Init", on_sequence_executed)


def example_register_commands(comm: ControlCommunicator):
    """寄存器操作示例"""
    print("\n=== 寄存器操作示例 ===\n")
    
    # 1. 写入寄存器
    print("1. 写入寄存器...")
    def on_write(success, message):
        if success:
            print(f"   ✓ {message}")
        else:
            print(f"   ✗ 写入失败: {message}")
    
    comm.write_register("Device1", "CTRL_REG", 0x1234, on_write)
    
    # 2. 读取寄存器
    print("2. 读取寄存器...")
    def on_read(success, value):
        if success:
            print(f"   ✓ 读取到的值: {value}")
        else:
            print(f"   ✗ 读取失败")
    
    comm.read_register("Device1", "STATUS_REG", on_read)


def example_variable_commands(comm: ControlCommunicator):
    """变量操作示例（configManager）"""
    print("\n=== 变量操作示例 ===\n")
    
    # 1. 写入变量
    print("1. 写入变量到 configManager...")
    def on_var_write(success, message):
        if success:
            print(f"   ✓ {message}")
        else:
            print(f"   ✗ 写入失败: {message}")
    
    comm.write_variable("Device1.TPX.Threshold", 100, on_var_write)
    
    # 2. 读取变量
    print("2. 从 configManager 读取变量...")
    def on_var_read(success, value):
        if success:
            print(f"   ✓ 读取到的值: {value}")
        else:
            print(f"   ✗ 读取失败")
    
    comm.read_variable("Device1.TPX.Threshold", on_var_read)


def example_advanced_workflow(comm: ControlCommunicator):
    """高级工作流示例"""
    print("\n=== 高级工作流示例 ===\n")
    
    print("执行完整的初始化和配置流程...")
    
    # 步骤1: 加载配置文件
    print("\n步骤1: 加载配置文件")
    comm.load_config_file("TPX_Init.json", "Device1")
    comm.load_config_file("regmap.json", "Device1")
    
    # 步骤2: 执行初始化序列
    print("\n步骤2: 执行初始化配置段")
    comm.execute_sequence("Device1.TPX.Init")
    
    # 步骤3: 设置参数
    print("\n步骤3: 配置系统参数")
    comm.write_variable("Device1.TPX.Threshold", 100)
    comm.write_variable("Device1.TPX.Gain", "1x")
    
    # 步骤4: 初始化设备
    print("\n步骤4: 初始化设备")
    comm.initialize_device("Device1", "DCS")
    
    # 步骤5: 配置寄存器
    print("\n步骤5: 配置关键寄存器")
    comm.write_register("Device1", "CTRL_REG", 0x00FF)
    comm.write_register("Device1", "MODE_REG", 0x0003)
    
    # 步骤6: 验证配置
    print("\n步骤6: 验证配置")
    def verify_config(success, value):
        if success:
            print(f"   配置验证通过: {value}")
        else:
            print(f"   配置验证失败")
    
    comm.read_register("Device1", "CTRL_REG", verify_config)
    comm.read_variable("Device1.TPX.Threshold", verify_config)
    
    # 步骤7: 启动采集
    print("\n步骤7: 启动数据采集")
    comm.start_acquisition()
    
    print("\n工作流完成！")


def main():
    """主函数"""
    print("╔═══════════════════════════════════════════════════════╗")
    print("║   ControlCommunicator 命令使用示例                     ║")
    print("║   展示后端5种命令类型的完整使用方法                     ║")
    print("╚═══════════════════════════════════════════════════════╝\n")
    
    # 初始化
    print("初始化通信组件...")
    config_manager = ConfigManager('tpx4gui.json')
    pv_client = PvAccessClient(config_manager)
    comm = ControlCommunicator(config_manager, pv_client)
    
    # 检查连接
    if not pv_client.is_connected():
        print("警告: PV未连接，命令可能无法执行")
        print("请确保 EPICS IOC 正在运行\n")
    
    # 运行示例
    try:
        # 1. 基本命令
        example_basic_commands(comm)
        
        # 2. 配置命令
        example_config_commands(comm)
        
        # 3. 寄存器操作
        example_register_commands(comm)
        
        # 4. 变量操作
        example_variable_commands(comm)
        
        # 5. 高级工作流
        example_advanced_workflow(comm)
        
    except Exception as e:
        print(f"\n错误: {e}")
    finally:
        print("\n示例程序结束")


if __name__ == "__main__":
    main()




