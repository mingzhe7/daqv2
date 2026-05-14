#!/usr/bin/env python3
"""
测试远程 pvAccess 连接
"""
import os
import sys

# 配置连接参数
IOC_HOST = '10.1.53.220'  # ← 修改为您的 IOC 服务器 IP
PV_NAME = 'TPX4:Control'

# 设置环境变量
os.environ['EPICS_PVA_ADDR_LIST'] = IOC_HOST
os.environ['EPICS_PVA_AUTO_ADDR_LIST'] = 'NO'
os.environ['EPICS_PVA_SERVER_PORT'] = '5075'
os.environ['EPICS_PVA_BROADCAST_PORT'] = '5076'

print(f"Connecting to {IOC_HOST}...")
print(f"PV: {PV_NAME}\n")

from p4p.client.thread import Context

ctx = Context('pva')

try:
    # 获取 PV
    print(f"Attempting to get {PV_NAME}...")
    value = ctx.get(PV_NAME, timeout=5.0)
    
    print(f"\n✅ Success! PV Value:")
    print(value)
    
    # 如果是结构体，打印各个字段
    if hasattr(value, 'items'):
        print(f"\nFields:")
        for field, val in value.items():
            print(f"  {field}: {val}")
    
except Exception as e:
    print(f"\n❌ Error: {e}")
    print(f"\nTroubleshooting:")
    print(f"1. Check IOC is running on {IOC_HOST}")
    print(f"2. Check firewall allows ports 5075-5076")
    print(f"3. Verify PV name with: pvlist")
    sys.exit(1)
finally:
    ctx.close()

print("\n✅ Test completed successfully!")
