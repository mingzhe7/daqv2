# 问题梳理：TPX4:Image PV 空数据分析

## 问题描述
- IOC 启动成功
- DMAClient 处于模拟模式
- 执行 `pvget TPX4:Image` 返回空数据
- 需要找出数据流阻塞点

## 核心疑问
1. DataDispatcher 是否正确发布图像数据？
2. DMAClient 模拟模式是否生成了有效数据？
3. ImagePublisher 是否正确配置和初始化？
4. PVAccess 图像 PV 的数据结构是否正确？
5. 是否有日志或错误信息被忽略？

## 分析策略
1. 追踪数据流路径：DMAClient → DataDispatcher → ImagePublisher → PV
2. 检查每个环节的初始化和数据传递
3. 验证模拟数据生成逻辑
4. 检查 PV 更新机制
5. 查找可能的条件判断导致数据丢失

## 预期输出
- 根本原因定位
- 具体代码行定位
- 可行的修复方案
