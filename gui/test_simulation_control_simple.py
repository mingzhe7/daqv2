#!/usr/bin/env python3
"""
模拟数据控制功能单元测试 - 简化版
直接测试方法逻辑，不依赖完整的 ControlCommunicator 初始化
"""

import unittest
from unittest.mock import Mock

# 测试辅助函数
def is_success_response(response):
    """判断响应是否表示成功（从 ControlCommunicator 复制）"""
    if response is None:
        return False
    if isinstance(response, dict):
        status = response.get('status') or response.get('result')
        if isinstance(status, str):
            return status.lower() == 'success'
    if isinstance(response, str):
        return "success" in response.lower()
    return False


def enable_simulation_logic(send_func):
    """启用模拟逻辑（简化版）"""
    response = send_func("simctrl=enable")
    return is_success_response(response)


def disable_simulation_logic(send_func):
    """禁用模拟逻辑（简化版）"""
    response = send_func("simctrl=disable")
    return is_success_response(response)


def query_simulation_status_logic(send_func):
    """查询模拟状态逻辑（简化版）"""
    response = send_func("simctrl=status")
    if is_success_response(response) and isinstance(response, dict):
        sim_enabled = response.get('simEnabled')
        if sim_enabled is not None:
            return sim_enabled
    return None


class TestSimulationControlLogic(unittest.TestCase):
    """模拟控制逻辑测试"""

    def test_enable_simulation_success(self):
        """测试成功启用模拟模式"""
        mock_send = Mock(return_value={
            "status": "success",
            "message": "Simulation mode enabled.",
            "simEnabled": True
        })

        result = enable_simulation_logic(mock_send)

        self.assertTrue(result)
        mock_send.assert_called_once_with("simctrl=enable")

    def test_enable_simulation_failure(self):
        """测试启用模拟模式失败"""
        mock_send = Mock(return_value={
            "status": "error",
            "message": "Simulation enable failed."
        })

        result = enable_simulation_logic(mock_send)

        self.assertFalse(result)

    def test_disable_simulation_success(self):
        """测试成功禁用模拟模式"""
        mock_send = Mock(return_value={
            "status": "success",
            "message": "Simulation mode disabled.",
            "simEnabled": False
        })

        result = disable_simulation_logic(mock_send)

        self.assertTrue(result)
        mock_send.assert_called_once_with("simctrl=disable")

    def test_disable_simulation_failure(self):
        """测试禁用模拟模式失败"""
        mock_send = Mock(return_value=None)

        result = disable_simulation_logic(mock_send)

        self.assertFalse(result)

    def test_query_simulation_status_enabled(self):
        """测试查询模拟状态（已启用）"""
        mock_send = Mock(return_value={
            "status": "success",
            "message": "Simulation status queried.",
            "simEnabled": True
        })

        result = query_simulation_status_logic(mock_send)

        self.assertTrue(result)
        mock_send.assert_called_once_with("simctrl=status")

    def test_query_simulation_status_disabled(self):
        """测试查询模拟状态（已禁用）"""
        mock_send = Mock(return_value={
            "status": "success",
            "message": "Simulation status queried.",
            "simEnabled": False
        })

        result = query_simulation_status_logic(mock_send)

        self.assertFalse(result)

    def test_query_simulation_status_failure(self):
        """测试查询模拟状态失败"""
        mock_send = Mock(return_value={
            "status": "error",
            "message": "Query failed."
        })

        result = query_simulation_status_logic(mock_send)

        self.assertIsNone(result)

    def test_enable_simulation_network_error(self):
        """测试启用模拟模式时网络错误"""
        mock_send = Mock(return_value=None)

        result = enable_simulation_logic(mock_send)

        self.assertFalse(result)

    def test_disable_simulation_invalid_response(self):
        """测试禁用模拟模式时响应格式无效"""
        mock_send = Mock(return_value="invalid response")

        result = disable_simulation_logic(mock_send)

        self.assertFalse(result)

    def test_query_simulation_status_missing_field(self):
        """测试查询模拟状态时响应缺少 simEnabled 字段"""
        mock_send = Mock(return_value={
            "status": "success",
            "message": "Status queried."
        })

        result = query_simulation_status_logic(mock_send)

        self.assertIsNone(result)


class TestResponseParsingEdgeCases(unittest.TestCase):
    """响应解析边界条件测试"""

    def test_is_success_response_with_none(self):
        """测试 None 响应"""
        self.assertFalse(is_success_response(None))

    def test_is_success_response_with_success_dict(self):
        """测试成功字典响应"""
        self.assertTrue(is_success_response({"status": "success"}))

    def test_is_success_response_with_error_dict(self):
        """测试错误字典响应"""
        self.assertFalse(is_success_response({"status": "error"}))

    def test_is_success_response_with_success_string(self):
        """测试成功字符串响应"""
        self.assertTrue(is_success_response("success"))

    def test_is_success_response_with_mixed_case(self):
        """测试大小写混合的响应"""
        self.assertTrue(is_success_response({"status": "SUCCESS"}))

    def test_is_success_response_with_result_field(self):
        """测试使用 result 字段的响应"""
        self.assertTrue(is_success_response({"result": "success"}))


if __name__ == '__main__':
    unittest.main(verbosity=2)
