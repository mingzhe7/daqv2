#!/usr/bin/env python3
"""
模拟数据控制功能单元测试
测试 enable_simulation, disable_simulation, query_simulation_status 方法
"""

import unittest
from unittest.mock import Mock, MagicMock
import sys
import json
import types

# 模拟 PyQt5 和其他依赖
pyqt5_mod = types.ModuleType("PyQt5")
qtcore_mod = types.ModuleType("PyQt5.QtCore")
qtcore_mod.QObject = object
qtcore_mod.QThread = object
qtcore_mod.QTimer = object
qtcore_mod.QMutex = object
qtcore_mod.QWaitCondition = object
qtcore_mod.pyqtSignal = lambda *args, **kwargs: None

sys.modules['PyQt5'] = pyqt5_mod
sys.modules['PyQt5.QtCore'] = qtcore_mod
sys.modules['PyQt5.QtWidgets'] = types.ModuleType("PyQt5.QtWidgets")
sys.modules['PyQt5.QtGui'] = types.ModuleType("PyQt5.QtGui")
sys.modules['pydm'] = MagicMock()
sys.modules['pydm.widgets'] = MagicMock()
sys.modules['pydm.PyQt'] = MagicMock()
sys.modules['pydm.PyQt.QtCore'] = MagicMock()
sys.modules['numpy'] = MagicMock()

from control_communicator import ControlCommunicator


class TestSimulationControl(unittest.TestCase):
    """模拟控制功能测试套件"""

    def setUp(self):
        """测试前准备"""
        # 创建模拟的配置管理器和 PV 客户端
        self.mock_config_manager = Mock()
        self.mock_pv_client = Mock()
        self.mock_pv_client.is_connected.return_value = True

        # 直接绕过 __init__，避免启动线程/依赖 PyQt5
        self.comm = ControlCommunicator.__new__(ControlCommunicator)
        self.comm.config_manager = self.mock_config_manager
        self.comm.pv_client = self.mock_pv_client

    def test_enable_simulation_success(self):
        """测试成功启用模拟模式"""
        # 模拟成功的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation mode enabled.",
            "simEnabled": True
        })

        result = self.comm.enable_simulation()

        # 验证结果
        self.assertTrue(result)
        self.comm._send_control_string.assert_called_once_with("simctrl=enable")

    def test_enable_simulation_failure(self):
        """测试启用模拟模式失败"""
        # 模拟失败的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "error",
            "message": "Simulation enable failed."
        })

        result = self.comm.enable_simulation()

        # 验证结果
        self.assertFalse(result)

    def test_disable_simulation_success(self):
        """测试成功禁用模拟模式"""
        # 模拟成功的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation mode disabled.",
            "simEnabled": False
        })

        result = self.comm.disable_simulation()

        # 验证结果
        self.assertTrue(result)
        self.comm._send_control_string.assert_called_once_with("simctrl=disable")

    def test_disable_simulation_failure(self):
        """测试禁用模拟模式失败"""
        # 模拟失败的响应
        self.comm._send_control_string = Mock(return_value=None)

        result = self.comm.disable_simulation()

        # 验证结果
        self.assertFalse(result)

    def test_query_simulation_status_enabled(self):
        """测试查询模拟状态（已启用）"""
        # 模拟成功的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation status queried.",
            "simEnabled": True
        })

        result = self.comm.query_simulation_status()

        # 验证结果
        self.assertTrue(result)
        self.comm._send_control_string.assert_called_once_with("simctrl=status")

    def test_query_simulation_status_disabled(self):
        """测试查询模拟状态（已禁用）"""
        # 模拟成功的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation status queried.",
            "simEnabled": False
        })

        result = self.comm.query_simulation_status()

        # 验证结果
        self.assertFalse(result)

    def test_query_simulation_status_failure(self):
        """测试查询模拟状态失败"""
        # 模拟失败的响应（无 simEnabled 字段）
        self.comm._send_control_string = Mock(return_value={
            "status": "error",
            "message": "Query failed."
        })

        result = self.comm.query_simulation_status()

        # 验证结果
        self.assertIsNone(result)

    def test_enable_simulation_network_error(self):
        """测试启用模拟模式时网络错误"""
        # 模拟网络错误（返回 None）
        self.comm._send_control_string = Mock(return_value=None)

        result = self.comm.enable_simulation()

        # 验证结果
        self.assertFalse(result)

    def test_disable_simulation_invalid_response(self):
        """测试禁用模拟模式时响应格式无效"""
        # 模拟无效响应（字符串而非字典）
        self.comm._send_control_string = Mock(return_value="invalid response")

        result = self.comm.disable_simulation()

        # 验证结果
        self.assertFalse(result)

    def test_query_simulation_status_missing_field(self):
        """测试查询模拟状态时响应缺少 simEnabled 字段"""
        # 模拟成功但缺少字段的响应
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Status queried."
            # 缺少 simEnabled 字段
        })

        result = self.comm.query_simulation_status()

        # 验证结果
        self.assertIsNone(result)

    def test_set_simulation_interval_success(self):
        """测试成功设置模拟包间隔"""
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation interval set."
        })

        result = self.comm.set_simulation_interval(1000)

        self.assertTrue(result)
        self.comm._send_control_string.assert_called_once_with("simctrl=interval 1000")

    def test_set_simulation_interval_zero_allowed(self):
        """测试允许设置 0us（无延迟）"""
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation interval set."
        })

        result = self.comm.set_simulation_interval(0)

        self.assertTrue(result)
        self.comm._send_control_string.assert_called_once_with("simctrl=interval 0")

    def test_set_simulation_interval_negative_rejected(self):
        """测试负数间隔会被拒绝"""
        self.comm._send_control_string = Mock(return_value={"status": "success"})

        result = self.comm.set_simulation_interval(-1)

        self.assertFalse(result)
        self.comm._send_control_string.assert_not_called()


class TestSimulationControlEdgeCases(unittest.TestCase):
    """边界条件测试"""

    def setUp(self):
        """测试前准备"""
        self.mock_config_manager = Mock()
        self.mock_pv_client = Mock()
        self.mock_pv_client.is_connected.return_value = True

        # 直接绕过 __init__，避免启动线程/依赖 PyQt5
        self.comm = ControlCommunicator.__new__(ControlCommunicator)
        self.comm.config_manager = self.mock_config_manager
        self.comm.pv_client = self.mock_pv_client

    def test_enable_simulation_when_already_enabled(self):
        """测试已启用时再次启用"""
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation already enabled.",
            "simEnabled": True
        })

        result = self.comm.enable_simulation()

        # 应该返回成功
        self.assertTrue(result)

    def test_disable_simulation_when_already_disabled(self):
        """测试已禁用时再次禁用"""
        self.comm._send_control_string = Mock(return_value={
            "status": "success",
            "message": "Simulation already disabled.",
            "simEnabled": False
        })

        result = self.comm.disable_simulation()

        # 应该返回成功
        self.assertTrue(result)

    def test_rapid_toggle(self):
        """测试快速切换模拟模式"""
        # 模拟快速切换：启用 → 禁用 → 启用
        self.comm._send_control_string = Mock(side_effect=[
            {"status": "success", "simEnabled": True},
            {"status": "success", "simEnabled": False},
            {"status": "success", "simEnabled": True}
        ])

        result1 = self.comm.enable_simulation()
        result2 = self.comm.disable_simulation()
        result3 = self.comm.enable_simulation()

        # 验证所有操作成功
        self.assertTrue(result1)
        self.assertTrue(result2)
        self.assertTrue(result3)
        self.assertEqual(self.comm._send_control_string.call_count, 3)


def run_tests():
    """运行所有测试"""
    loader = unittest.TestLoader()
    suite = unittest.TestSuite()

    # 添加测试用例
    suite.addTests(loader.loadTestsFromTestCase(TestSimulationControl))
    suite.addTests(loader.loadTestsFromTestCase(TestSimulationControlEdgeCases))

    # 运行测试
    runner = unittest.TextTestRunner(verbosity=2)
    result = runner.run(suite)

    # 返回测试结果
    return result.wasSuccessful()


if __name__ == '__main__':
    success = run_tests()
    sys.exit(0 if success else 1)
