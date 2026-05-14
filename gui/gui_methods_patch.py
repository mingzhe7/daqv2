"""
GUI方法补丁 - 添加到 ExpertModeWidget 和 DeviceModeWidget 类中
将这些方法复制到相应的类中
"""

# ExpertModeWidget 类需要添加的方法：

def populate_channels(self):
    """填充通道列表"""
    self.channel_tree.clear()

    # 模拟通道结构
    channels = {
        'TPX4': ['DATA', 'HIST', 'STATUS'],
        'ADC': ['CH0', 'CH1', 'CH2', 'CH3'],
        'TDC': ['T0', 'T1', 'T2', 'T3']
    }

    from PyQt5.QtCore import Qt
    from PyQt5.QtWidgets import QTreeWidgetItem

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


def update_plot(self, channel_name: str, data):
    """更新图表显示"""
    try:
        # 更新活动图表
        for plot_widget in self.parent.active_plots.values():
            if hasattr(plot_widget, 'update_data'):
                plot_widget.update_data(data.data, channel_name)

        # 更新配置显示，包含数据统计信息
        stats_info = f"\n\n数据统计 ({channel_name}):\n"
        stats_info += f"  数据点数: {len(data.data)}\n"
        stats_info += f"  均值: {data.attributes.get('mean', 0):.2f}\n"
        stats_info += f"  标准差: {data.attributes.get('std', 0):.2f}\n"
        stats_info += f"  时间戳: {data.timestamp:.2f}\n"

        current_text = self.config_display.toPlainText()
        if "数据统计" in current_text:
            # 替换旧的统计信息
            parts = current_text.split("\n\n数据统计")
            self.config_display.setText(parts[0] + stats_info)
        else:
            self.config_display.append(stats_info)

    except Exception as e:
        import logging
        logging.error(f"更新图表失败: {e}")


# DeviceModeWidget 类需要添加的方法：

def populate_devices(self):
    """填充设备列表"""
    # 这个方法已经在 __init__ 中通过 device_combo 实现了
    # 但可以在这里添加更多设备或动态更新
    pass

