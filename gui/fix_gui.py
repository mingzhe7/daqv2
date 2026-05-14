#!/usr/bin/env python3
"""
修复GUI脚本 - 自动添加缺失的方法
"""

import re

# 读取原文件
with open('tpx4_gui_main.py', 'r', encoding='utf-8') as f:
    content = f.read()

# 要插入的方法代码
populate_channels_method = '''    
    def populate_channels(self):
        """填充通道列表"""
        self.channel_tree.clear()
        
        # 模拟通道结构
        channels = {
            'TPX4': ['DATA', 'HIST', 'STATUS'],
            'ADC': ['CH0', 'CH1', 'CH2', 'CH3'],
            'TDC': ['T0', 'T1', 'T2', 'T3']
        }
        
        for device, ch_list in channels.items():
            device_item = QTreeWidgetItem([device])
            device_item.setFlags(device_item.flags() | Qt.ItemIsUserCheckable)
            device_item.setCheckState(0, Qt.Unchecked)
            
            for channel in ch_list:
                channel_item = QTreeWidgetItem([f"{device}:{channel}"])
                channel_item.setFlags(channel_item.flags() | Qt.ItemIsUserCheckable)
                channel_item.setCheckState(0, Qt.Unchecked)
                device_item.addChild(channel_item)
            
            self.channel_tree.addTopLevelItem(device_item)
        
        self.channel_tree.expandAll()
'''

update_plot_method = '''    
    def update_plot(self, channel_name: str, data):
        """更新图表显示"""
        try:
            # 更新活动图表
            for plot_widget in self.parent.active_plots.values():
                if hasattr(plot_widget, 'update_data'):
                    plot_widget.update_data(data.data, channel_name)
            
            # 更新配置显示，包含数据统计信息
            stats_info = "\\n\\n数据统计 ({}):\\n".format(channel_name)
            stats_info += "  数据点数: {}\\n".format(len(data.data))
            stats_info += "  均值: {:.2f}\\n".format(data.attributes.get('mean', 0))
            stats_info += "  标准差: {:.2f}\\n".format(data.attributes.get('std', 0))
            stats_info += "  时间戳: {:.2f}\\n".format(data.timestamp)
            
            current_text = self.config_display.toPlainText()
            if "数据统计" in current_text:
                parts = current_text.split("\\n\\n数据统计")
                self.config_display.setText(parts[0] + stats_info)
            else:
                self.config_display.append(stats_info)
                
        except Exception as e:
            import logging
            logging.error("更新图表失败: {}".format(e))
'''

populate_devices_method = '''    
    def populate_devices(self):
        """填充设备列表"""
        # 设备已在 __init__ 中通过 device_combo 初始化
        pass
'''

# 检查方法是否已存在
if 'def populate_channels(self):' not in content:
    # 在 deselect_all_channels 方法后插入
    pattern = r'(self\.parent\.selected_channels\.clear\(\)\s+self\.update_config_display\(\))'
    replacement = r'\1' + populate_channels_method
    content = re.sub(pattern, replacement, content)
    print("✓ 已添加 populate_channels 方法")
else:
    print("✓ populate_channels 方法已存在")

if 'def update_plot(self):' not in content:
    # 在 populate_channels 方法后插入
    pattern = r'(self\.channel_tree\.expandAll\(\))'
    replacement = r'\1' + update_plot_method
    content = re.sub(pattern, replacement, content)
    print("✓ 已添加 update_plot 方法")
else:
    print("✓ update_plot 方法已存在")

# 在 DeviceModeWidget 类中添加 populate_devices
if 'class DeviceModeWidget' in content and 'def populate_devices(self):' not in content:
    pattern = r'(class DeviceModeWidget\(QWidget\):.*?def __init__\(self, parent\):.*?self\.init_ui\(\))'
    replacement = r'\1' + populate_devices_method
    content = re.sub(pattern, replacement, content, flags=re.DOTALL)
    print("✓ 已添加 populate_devices 方法")
else:
    print("✓ populate_devices 方法已存在或无需添加")

# 写回文件
with open('tpx4_gui_main.py', 'w', encoding='utf-8') as f:
    f.write(content)

print("\n✅ GUI修复完成！")
print("\n现在运行: python run_gui.py")
