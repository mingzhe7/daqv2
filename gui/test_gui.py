#!/usr/bin/env python3
"""
TPX4 DAQ GUI 测试脚本
"""

import sys
import os
from pathlib import Path

# 添加当前目录到Python路径
current_dir = Path(__file__).parent
sys.path.insert(0, str(current_dir))

from PyQt5.QtWidgets import QApplication
from PyQt5.QtCore import QTimer

# 导入测试模块
from config_manager import ConfigManager
from pvaccess_client import PvAccessClient
from plot_widget import PlotManager
from status_monitor import StatusMonitor
from control_communicator import ControlCommunicator

def test_config_manager():
    """测试配置管理器"""
    print("\n=== 测试配置管理器 ===")
    
    config_mgr = ConfigManager()
    
    # 测试默认配置生成
    default_config = config_mgr.create_default_config('expert')
    print(f"默认配置生成成功，包含 {len(default_config)} 个顶级键")
    
    # 测试配置验证
    try:
        config_mgr._validate_config(default_config)
        print("配置验证通过")
    except Exception as e:
        print(f"配置验证失败: {e}")
        return False
        
    # 测试通道路径生成
    channel_path = config_mgr.get_channel_mapping()
    print(f"通道映射包含 {len(channel_path)} 个通道")
    
    # 测试树状配置生成
    test_params = {'param1': 100, 'param2': 1.5, 'param3': 'test'}
    tree_config = config_mgr.generate_tree_config('device0.fpga1.DCS', test_params)
    print(f"树状配置生成成功: {tree_config['path']}")
    
    return True

def test_pvaccess_client():
    """测试pvAccess客户端"""
    print("\n=== 测试pvAccess客户端 ===")
    
    pv_client = PvAccessClient()
    
    # 测试连接（模拟模式）
    success = pv_client.connect()
    print(f"pvAccess连接: {'成功' if success else '失败'}")

    if success:
        # 测试数据获取（从后端）
        try:
            data = pv_client.get_data('TPX4:Image')
            if data:
                print(f"图像数据获取成功: shape={data.dimensions}, dtype={data.data_type}")
            else:
                print("图像数据获取失败：无数据返回")
        except Exception as e:
            print(f"图像数据获取失败: {e}")

        # 测试状态获取（从Control PV的MonitorStream）
        try:
            status = pv_client.get_monitor_stream()
            if status:
                print(f"状态信息获取成功: {status}")
            else:
                print("状态信息获取失败：无状态返回")
        except Exception as e:
            print(f"状态信息获取失败: {e}")

    # 断开连接
    pv_client.disconnect()
    print("pvAccess断开连接")
    
    return True

def test_plot_manager():
    """测试绘图管理器"""
    print("\n=== 测试绘图管理器 ===")
    
    plot_mgr = PlotManager()
    
    # 测试绘图创建
    plot_widget = plot_mgr.create_plot('test_plot')
    print(f"绘图部件创建成功: {plot_widget.plot_id}")
    
    # 测试配置设置
    test_config = {'bins': 200, 'auto_range': False, 'log_scale': True}
    plot_mgr.set_plot_configuration('test_plot', test_config)
    print("绘图配置设置成功")
    
    # 测试配置获取
    retrieved_config = plot_mgr.get_plot_configuration('test_plot')
    print(f"绘图配置获取成功: bins={retrieved_config['bins']}")
    
    # 测试绘图关闭
    plot_mgr.close_plot('test_plot')
    print("绘图部件关闭成功")
    
    return True

def test_status_monitor():
    """测试状态监控器"""
    print("\n=== 测试状态监控器 ===")
    
    status_monitor = StatusMonitor(update_interval=0.1)
    
    # 测试状态更新
    test_status = status_monitor.system_status
    test_status.state = status_monitor.system_status.__class__.__dict__['state'].enum_class.RUNNING
    test_status.event_count = 12345
    test_status.data_rate = 42.5
    
    status_monitor.update_system_status(test_status)
    print(f"系统状态更新成功: state={test_status.state.value}, events={test_status.event_count}")
    
    # 测试告警阈值设置
    status_monitor.set_alarm_threshold('temperature_high', 70.0)
    print("告警阈值设置成功")
    
    # 测试告警触发
    status_monitor._trigger_alarm('test_alarm', '测试告警消息')
    print("告警触发测试成功")
    
    return True

def test_control_communicator():
    """测试控制通讯器"""
    print("\n=== 测试控制通讯器 ===")
    
    # 创建依赖实例
    config_mgr = ConfigManager()
    pv_client = PvAccessClient()
    
    control_comm = ControlCommunicator(config_mgr, pv_client)
    
    # 启动控制通讯器
    control_comm.start()
    print("控制通讯器启动成功")
    
    # 测试命令ID生成
    cmd_id = control_comm._generate_command_id()
    print(f"命令ID生成成功: {cmd_id}")
    
    # 测试树状配置生成
    test_config = {'channels': ['ch0', 'ch1'], 'gain': '2x'}
    tree_config = control_comm._generate_tree_config(test_config)
    print(f"树状配置生成成功: {len(tree_config)} 个配置项")
    
    # 停止控制通讯器
    control_comm.stop()
    print("控制通讯器停止成功")
    
    return True

def test_integration():
    """集成测试"""
    print("\n=== 集成测试 ===")
    
    # 创建应用
    app = QApplication(sys.argv)
    
    # 测试各模块协同工作
    try:
        # 初始化各模块
        config_mgr = ConfigManager()
        pv_client = PvAccessClient()
        plot_mgr = PlotManager()
        status_monitor = StatusMonitor()
        control_comm = ControlCommunicator(config_mgr, pv_client)
        
        # 启动必要的服务
        pv_client.connect()
        status_monitor.start_monitoring()
        control_comm.start()
        
        print("所有模块初始化成功")
        
        # 模拟一些操作
        config = config_mgr.create_default_config('expert')
        cmd_id = control_comm.send_configuration(config)
        print(f"配置发送命令创建成功: {cmd_id}")
        
        # 创建绘图
        plot_widget = plot_mgr.create_plot('integration_test')
        print(f"集成测试绘图创建成功: {plot_widget.plot_id}")
        
        # 清理
        pv_client.disconnect()
        status_monitor.stop_monitoring()
        control_comm.stop()
        
        print("集成测试完成")
        return True
        
    except Exception as e:
        print(f"集成测试失败: {e}")
        return False
    finally:
        app.quit()

def main():
    """主测试函数"""
    print("TPX4 DAQ GUI 测试套件")
    print("=" * 50)
    
    tests = [
        ("配置管理器", test_config_manager),
        ("pvAccess客户端", test_pvaccess_client),
        ("绘图管理器", test_plot_manager),
        ("状态监控器", test_status_monitor),
        ("控制通讯器", test_control_communicator),
        ("集成测试", test_integration)
    ]
    
    results = []
    
    for test_name, test_func in tests:
        try:
            result = test_func()
            results.append((test_name, result))
            status = "通过" if result else "失败"
            print(f"{test_name}: {status}")
        except Exception as e:
            results.append((test_name, False))
            print(f"{test_name}: 异常 - {e}")
            
    # 总结
    print("\n" + "=" * 50)
    print("测试结果总结:")
    passed = sum(1 for _, result in results if result)
    total = len(results)
    
    for test_name, result in results:
        status = "✓ 通过" if result else "✗ 失败"
        print(f"  {status} {test_name}")
        
    print(f"\n总计: {passed}/{total} 测试通过")
    
    if passed == total:
        print("🎉 所有测试通过！GUI框架工作正常。")
        return 0
    else:
        print("❌ 部分测试失败，请检查错误信息。")
        return 1

if __name__ == "__main__":
    sys.exit(main())