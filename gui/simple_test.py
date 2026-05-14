#!/usr/bin/env python3
"""
超简单命令格式测试
完全独立运行，不依赖其他模块
直接展示应该发送的命令格式
"""

def show_command_formats():
    """展示所有命令格式"""
    
    print("\n" + "="*70)
    print("  DAQ 系统命令格式参考")
    print("  后端支持的 5 种命令类型")
    print("="*70 + "\n")
    
    # 1. RUN_CTRL
    print("【1. RUN_CTRL - FSM 状态机控制】")
    print("-"*70)
    print("  格式: runctrl=<command>")
    print()
    print("  示例:")
    print("    runctrl=init          # 初始化系统")
    print("    runctrl=start         # 开始数据采集")
    print("    runctrl=stop          # 停止数据采集")
    print()
    
    # 2. CONFIG_LOAD
    print("【2. CONFIG_LOAD - 配置文件加载】⭐ 新增独立命令")
    print("-"*70)
    print("  格式: config=loadConfig <filename> [deviceId]")
    print()
    print("  示例:")
    print("    config=loadConfig TPX_Init.json Device1")
    print("    config=loadConfig regmap.json Device1")
    print("    config=loadConfig CLK.json")
    print()
    print("  说明: 这是从 w_param 中独立出来的新命令类型")
    print()
    
    # 3. SEQ_COMMAND
    print("【3. SEQ_COMMAND - 配置段执行】")
    print("-"*70)
    print("  格式: seq_command=<configPath>")
    print()
    print("  示例:")
    print("    seq_command=Device1.TPX.Init")
    print("    seq_command=Device1.TPX.Configure")
    print("    seq_command=Device1.CLK.Setup")
    print()
    
    # 4. W_PARAM
    print("【4. W_PARAM - 写参数】")
    print("-"*70)
    print("  格式: w_param=<subcommand> <params>")
    print()
    print("  子命令:")
    print()
    print("  4.1 writeReg - 写普通寄存器")
    print("      w_param=writeReg <registerName> <value> [deviceId]")
    print("      示例: w_param=writeReg CTRL_REG 1234 Device1")
    print()
    print("  4.2 writeTPX4Reg - 写TPX4寄存器")
    print("      w_param=writeTPX4Reg <registerName> <value> [deviceId]")
    print("      示例: w_param=writeTPX4Reg PIX_CONFIG 0xABCD Device1")
    print()
    print("  4.3 variable - 写configManager变量")
    print("      w_param=variable <paramPath> <value>")
    print("      示例: w_param=variable Device1.TPX.Threshold 100")
    print()
    
    # 5. R_PARAM
    print("【5. R_PARAM - 读参数】")
    print("-"*70)
    print("  格式: r_param=<subcommand> <params>")
    print()
    print("  子命令:")
    print()
    print("  5.1 readReg - 读普通寄存器")
    print("      r_param=readReg <registerName> [deviceId]")
    print("      示例: r_param=readReg STATUS_REG Device1")
    print()
    print("  5.2 readTPX4Reg - 读TPX4寄存器")
    print("      r_param=readTPX4Reg <registerName> [deviceId]")
    print("      示例: r_param=readTPX4Reg PIX_STATUS Device1")
    print()
    print("  5.3 variable - 读configManager变量")
    print("      r_param=variable <paramPath>")
    print("      示例: r_param=variable Device1.TPX.Threshold")
    print()
    
    print("="*70)
    print()


def show_typical_workflow():
    """展示典型工作流的命令序列"""
    
    print("\n" + "="*70)
    print("  典型工作流命令序列")
    print("="*70 + "\n")
    
    commands = [
        ("步骤1: 加载配置文件", [
            "config=loadConfig TPX_Init.json Device1",
            "config=loadConfig regmap.json Device1",
            "config=loadConfig CLK.json Device1",
        ]),
        ("步骤2: 执行初始化配置段", [
            "seq_command=Device1.TPX.Init",
        ]),
        ("步骤3: 设置参数", [
            "w_param=variable Device1.TPX.Threshold 100",
            "w_param=variable Device1.TPX.Gain 1.5",
        ]),
        ("步骤4: 配置寄存器", [
            "w_param=writeReg CTRL_REG 255 Device1",
            "w_param=writeReg MODE_REG 3 Device1",
        ]),
        ("步骤5: 初始化系统", [
            "runctrl=init",
        ]),
        ("步骤6: 验证配置", [
            "r_param=readReg CTRL_REG Device1",
            "r_param=variable Device1.TPX.Threshold",
        ]),
        ("步骤7: 启动采集", [
            "runctrl=start",
        ]),
    ]
    
    for step_name, step_commands in commands:
        print(f"\n{step_name}")
        print("-"*70)
        for cmd in step_commands:
            print(f"  → {cmd}")
    
    print("\n" + "="*70)
    print()


def show_python_api_mapping():
    """展示Python API到命令的映射"""
    
    print("\n" + "="*70)
    print("  Python API 到后端命令的映射")
    print("="*70 + "\n")
    
    mappings = [
        ("comm.initialize_device('Device1', 'DCS')", 
         "runctrl=init"),
        
        ("comm.start_acquisition()", 
         "runctrl=start"),
        
        ("comm.stop_acquisition()", 
         "runctrl=stop"),
        
        ("comm.load_config_file('TPX_Init.json', 'Device1')", 
         "config=loadConfig TPX_Init.json Device1"),
        
        ("comm.execute_sequence('Device1.TPX.Init')", 
         "seq_command=Device1.TPX.Init"),
        
        ("comm.write_register('Device1', 'CTRL_REG', 0x1234)", 
         "w_param=writeReg CTRL_REG 4660 Device1"),
        
        ("comm.read_register('Device1', 'STATUS_REG')", 
         "r_param=readReg STATUS_REG Device1"),
        
        ("comm.write_variable('Device1.TPX.Threshold', 100)", 
         "w_param=variable Device1.TPX.Threshold 100"),
        
        ("comm.read_variable('Device1.TPX.Threshold')", 
         "r_param=variable Device1.TPX.Threshold"),
    ]
    
    for python_call, backend_cmd in mappings:
        print(f"Python:")
        print(f"  {python_call}")
        print(f"后端命令:")
        print(f"  {backend_cmd}")
        print()
    
    print("="*70)
    print()


def show_command_types_summary():
    """展示命令类型汇总"""
    
    print("\n" + "="*70)
    print("  命令类型汇总表")
    print("="*70 + "\n")
    
    print("┌─────────────────┬──────────────────────────────────────┬─────────┐")
    print("│  命令类型       │  格式                                │  新增   │")
    print("├─────────────────┼──────────────────────────────────────┼─────────┤")
    print("│ 1. RUN_CTRL     │ runctrl=init/start/stop              │         │")
    print("│ 2. CONFIG_LOAD  │ config=loadConfig <file> [device]    │   ⭐    │")
    print("│ 3. SEQ_COMMAND  │ seq_command=<path>                   │         │")
    print("│ 4. W_PARAM      │ w_param=writeReg/variable ...        │         │")
    print("│ 5. R_PARAM      │ r_param=readReg/variable ...         │         │")
    print("└─────────────────┴──────────────────────────────────────┴─────────┘")
    print()
    print("说明:")
    print("  ⭐ CONFIG_LOAD 是新增的独立命令类型")
    print("     原来的 w_param=loadConfigJson 已经移除")
    print("     现在使用 config=loadConfig 替代")
    print()


def main():
    """主函数"""
    
    print("\n" + "🔷"*35)
    print("   DAQ 系统命令格式完整参考")
    print("🔷"*35)
    
    # 显示所有命令格式
    show_command_formats()
    
    input("按 Enter 查看典型工作流...")
    
    # 显示典型工作流
    show_typical_workflow()
    
    input("按 Enter 查看 Python API 映射...")
    
    # 显示 Python API 映射
    show_python_api_mapping()
    
    input("按 Enter 查看命令类型汇总...")
    
    # 显示命令类型汇总
    show_command_types_summary()
    
    print("="*70)
    print("✅ 完成！")
    print()
    print("提示:")
    print("  - 运行 python quick_test.py 查看实际发送的命令")
    print("  - 运行 python test_command_format.py 进行详细测试")
    print("="*70)
    print()


if __name__ == "__main__":
    main()
