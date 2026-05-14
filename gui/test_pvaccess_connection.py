#!/usr/bin/env python3
"""
pvAccess 连接测试工具
用于验证pvAccess是否正确安装和配置
"""

import sys
import os

def test_import():
    """测试 pvAccess 模块导入"""
    print("\n" + "="*70)
    print("  步骤 1: 测试 pvAccess 模块导入")
    print("="*70)
    
    try:
        import pvaccess as pva
        print("✅ pvAccess 模块导入成功")
        
        # 尝试获取版本信息
        if hasattr(pva, '__version__'):
            print(f"   版本: {pva.__version__}")
        
        return True, pva
    except ImportError as e:
        print(f"❌ pvAccess 模块导入失败: {e}")
        print("\n建议:")
        print("  1. 安装 pvaPy: pip install pvaPy")
        print("  2. 或安装 p4p: pip install p4p")
        return False, None


def test_environment():
    """测试 EPICS 环境变量"""
    print("\n" + "="*70)
    print("  步骤 2: 检查 EPICS 环境变量")
    print("="*70)
    
    env_vars = {
        'EPICS_BASE': 'EPICS Base 安装路径',
        'EPICS_HOST_ARCH': 'EPICS 主机架构',
        'EPICS_PVA_ADDR_LIST': 'pvAccess 服务器地址列表',
        'EPICS_PVA_SERVER_PORT': 'pvAccess 服务器端口',
        'EPICS_PVA_BROADCAST_PORT': 'pvAccess 广播端口',
    }
    
    found_count = 0
    for var, desc in env_vars.items():
        value = os.environ.get(var)
        if value:
            print(f"✅ {var:25s} = {value}")
            found_count += 1
        else:
            print(f"⚠️  {var:25s} = (未设置) - {desc}")
    
    print(f"\n找到 {found_count}/{len(env_vars)} 个环境变量")
    
    if found_count == 0:
        print("\n提示: 可能需要设置 EPICS 环境变量")
        print("参考: PVACCESS_SETUP_GUIDE.md")
    
    return found_count > 0


def test_channel_connect(pva, pv_name="TPX4:DAQ:Control", timeout=3.0):
    """测试连接到特定PV"""
    print("\n" + "="*70)
    print(f"  步骤 3: 测试连接到 PV: {pv_name}")
    print("="*70)
    
    try:
        print(f"正在连接到 {pv_name}...")
        channel = pva.Channel(pv_name)
        
        # 尝试获取值
        print(f"正在获取 PV 值 (超时: {timeout}秒)...")
        value = channel.get(timeout=timeout)
        
        print(f"✅ 成功连接到 {pv_name}")
        print(f"   PV 结构: {type(value)}")
        print(f"   PV 值: {value}")
        
        return True
    except Exception as e:
        print(f"❌ 连接失败: {e}")
        print("\n可能的原因:")
        print(f"  1. 后端 IOC 未运行")
        print(f"  2. PV 名称不正确 (实际PV名称可能不是 {pv_name})")
        print(f"  3. 网络连接问题")
        print(f"  4. 防火墙阻止连接")
        
        return False


def test_pv_list(pva, timeout=3.0):
    """测试列出可用的PV"""
    print("\n" + "="*70)
    print("  步骤 4: 尝试列出可用的 PV")
    print("="*70)
    
    try:
        # 尝试使用 pva 的功能列出PV
        print("正在搜索可用的 PV...")
        
        # 注意: 不同的pvAccess实现可能有不同的API
        if hasattr(pva, 'pvlist'):
            pvs = pva.pvlist(timeout=timeout)
            print(f"✅ 找到 {len(pvs)} 个PV:")
            for pv in pvs[:10]:  # 只显示前10个
                print(f"   - {pv}")
            if len(pvs) > 10:
                print(f"   ... 还有 {len(pvs)-10} 个")
        else:
            print("⚠️  当前 pvAccess 版本不支持 pvlist 功能")
            print("   可以尝试连接已知的PV名称")
        
        return True
    except Exception as e:
        print(f"⚠️  列出PV失败: {e}")
        return False


def test_custom_pv():
    """测试连接到自定义PV"""
    print("\n" + "="*70)
    print("  步骤 5: 测试自定义 PV")
    print("="*70)
    
    pv_name = input("\n请输入要测试的 PV 名称 (留空跳过): ").strip()
    
    if not pv_name:
        print("跳过自定义PV测试")
        return
    
    try:
        import pvaccess as pva
        test_channel_connect(pva, pv_name)
    except Exception as e:
        print(f"❌ 测试失败: {e}")


def test_gui_client_config():
    """测试GUI客户端配置"""
    print("\n" + "="*70)
    print("  步骤 6: 检查 GUI 客户端配置")
    print("="*70)
    
    try:
        from pvaccess_client import PvAccessClient
        
        print("尝试初始化 PvAccessClient...")
        client = PvAccessClient(host='localhost', port=5075)
        
        print("✅ PvAccessClient 初始化成功")
        print(f"   控制 PV: {client.control_pv}")
        print(f"   主机: {client.host}")
        print(f"   端口: {client.port}")
        
        # 尝试连接
        print("\n尝试连接...")
        success = client.connect(timeout=3.0)
        
        if success:
            print("✅ 客户端连接成功")
            if client.is_connected():
                print("   连接状态: 已连接")
        else:
            print("⚠️  客户端连接失败")
        
        return success
    except Exception as e:
        print(f"❌ 测试失败: {e}")
        import traceback
        traceback.print_exc()
        return False


def show_summary(results):
    """显示测试总结"""
    print("\n" + "="*70)
    print("  测试总结")
    print("="*70)
    
    total = len(results)
    passed = sum(1 for r in results if r)
    
    print(f"\n通过: {passed}/{total} 项测试")
    print()
    
    if passed == total:
        print("🎉 所有测试通过！pvAccess 已正确配置")
        print()
        print("下一步:")
        print("  1. 确保后端 IOC 正在运行")
        print("  2. 运行: python run_gui.py --debug")
    elif passed == 0:
        print("❌ 所有测试失败")
        print()
        print("建议:")
        print("  1. 安装 pvAccess: pip install pvaPy")
        print("  2. 配置 EPICS 环境变量")
        print("  3. 参考: PVACCESS_SETUP_GUIDE.md")
    else:
        print("⚠️  部分测试通过")
        print()
        print("建议:")
        print("  1. 检查失败的测试项")
        print("  2. 确保后端 IOC 正在运行")
        print("  3. 参考: PVACCESS_SETUP_GUIDE.md")


def main():
    """主函数"""
    print("\n" + "🔷"*35)
    print("   pvAccess 连接测试工具")
    print("🔷"*35)
    
    results = []
    
    # 测试1: 导入
    success, pva = test_import()
    results.append(success)
    
    if not success:
        print("\n⚠️  无法继续测试，请先安装 pvAccess")
        show_summary(results)
        return
    
    # 测试2: 环境变量
    success = test_environment()
    results.append(success)
    
    # 测试3: 连接到默认PV
    success = test_channel_connect(pva)
    results.append(success)
    
    # 测试4: 列出PV
    success = test_pv_list(pva)
    results.append(success)
    
    # 测试5: 自定义PV (可选)
    # test_custom_pv()
    
    # 测试6: GUI客户端配置
    success = test_gui_client_config()
    results.append(success)
    
    # 显示总结
    show_summary(results)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\n\n测试被用户中断")
    except Exception as e:
        print(f"\n\n发生错误: {e}")
        import traceback
        traceback.print_exc()












