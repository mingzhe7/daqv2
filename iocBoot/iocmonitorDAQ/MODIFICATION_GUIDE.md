# IOC 与 GUI 联通修改指南

## 📅 修改日期：2025年10月8日

## ✅ 第一步：修改 IOC 启动脚本 st.cmd

### 已完成的修改

#### 1. 添加 pvAccess 服务器配置

**文件**: `st.cmd`

**修改内容**:
```bash
#####################################################
## pvAccess Server Configuration for GUI Connection
#####################################################
# Set PV prefix to match GUI configuration (tpx4gui.json)
epicsEnvSet("PV_PREFIX", "TPX4")

# Configure pvAccess network settings
epicsEnvSet("EPICS_PVA_SERVER_PORT", "5075")
epicsEnvSet("EPICS_PVA_BROADCAST_PORT", "5076")
epicsEnvSet("EPICS_PVA_AUTO_ADDR_LIST", "YES")
epicsEnvSet("EPICS_PVA_ADDR_LIST", "")

# Enable pvAccess server debug (optional, comment out in production)
#epicsEnvSet("EPICS_PVA_DEBUG", "1")
```

**说明**:
- ✅ 设置 PV 前缀为 `TPX4`，与 GUI 配置文件 `tpx4gui.json` 中的 `network.pv_prefix` 匹配
- ✅ 配置 pvAccess 服务器监听端口 5075（标准 pvAccess 端口）
- ✅ 配置广播端口 5076
- ✅ 启用自动地址列表发现
- ✅ 预留了调试开关（生产环境可注释）

#### 2. 启用 monitor.db 数据库文件

**修改内容**:
```bash
# Load monitor/control records for GUI connection
# Using PV_PREFIX variable to match GUI configuration
dbLoadRecords("db/monitor.db","P=${PV_PREFIX},PORT=monitorROSDriver,ADDR=0,TIMEOUT=10")
```

**说明**:
- ✅ 取消了原来被注释的 `monitor.db` 加载
- ✅ 使用 `${PV_PREFIX}` 变量，自动替换为 `TPX4`
- ✅ 保持与其他数据库文件相同的端口和超时配置

#### 3. 添加 pvAccess 服务器启动说明

**修改内容**:
```bash
#####################################################
## Start pvAccess Server after IOC initialization
#####################################################
# pvAccess server is automatically started by qsrv module
# All PVs loaded above are now accessible via pvAccess protocol
```

**说明**:
- ✅ 记录了 pvAccess 服务器的启动机制
- ✅ 说明所有加载的 PV 都可以通过 pvAccess 协议访问

---

## 🔍 验证方法

### 1. 启动 IOC
```bash
cd /home/egcs/scratch0/work/daq-v01/asynROS_monitor_zhangmz/iocBoot/iocmonitorDAQ
./st.cmd
```

### 2. 检查启动日志
确认看到以下信息：
- ✅ `iocInit() complete`
- ✅ `Starting PVA server` 或类似 pvAccess 相关信息
- ✅ `dbl` 命令输出中包含 `TPX4:` 开头的 PV

### 3. 测试 PV 可访问性
在另一个终端执行：
```bash
# 列出所有 PV
pvlist

# 获取特定 PV 的值
pvget TPX4:temper:ai
pvget TPX4:state:ai
pvget TPX4:ctrl:so
```

### 4. 检查网络监听
```bash
# 检查 5075 端口是否在监听
netstat -tuln | grep 5075

# 或使用 ss 命令
ss -tuln | grep 5075
```

---

## 📋 下一步计划

### 第二步：修改数据库文件 monitor.db ✅
- [x] 调整 PV 命名，添加 GUI 需要的 PV
- [x] 添加 CONFIG、STATUS、DATA、CONTROL 相关 PV
- [x] 确保数据类型与 GUI 期望一致

### 第三步：修改应用程序代码
- [ ] 检查 EpicsPvServer.cpp 中的 PV 发布逻辑
- [ ] 添加配置接收和解析功能
- [ ] 实现数据推送到正确的 PV

### 第四步：修改 GUI 配置
- [ ] 更新 tpx4gui.json 中的网络配置
- [ ] 修改 pvaccess_client.py 连接逻辑
- [ ] 添加环境变量设置

### 第五步：联调测试
- [ ] IOC 和 GUI 同时运行
- [ ] 测试连接建立
- [ ] 测试配置下发
- [ ] 测试数据接收

---

## ⚠️ 注意事项

1. **PV 前缀一致性**
   - IOC: `PV_PREFIX = "TPX4"`
   - GUI: `network.pv_prefix = "TPX4"`
   - 必须保持完全一致

2. **网络配置**
   - 确保防火墙允许 5075 和 5076 端口
   - 如果 IOC 和 GUI 在不同机器，需要配置 `EPICS_PVA_ADDR_LIST`

3. **依赖检查**
   - 确认 IOC 已链接 pvAccess、pvData、pvDatabase 库
   - 确认 qsrv 模块已加载（EPICS 7.x 自带）

4. **调试建议**
   - 初期可以打开 `EPICS_PVA_DEBUG` 查看详细日志
   - 使用 `pvlist` 和 `pvget` 工具验证 PV 可访问性
   - 检查 IOC 启动日志中的错误信息

---

## 📝 修改历史

| 日期 | 步骤 | 文件 | 状态 |
|------|------|------|------|
| 2025-10-08 | 1 | st.cmd | ✅ 完成 |
| 2025-10-08 | 2 | monitor.db | ✅ 完成 |
| 待定 | 3 | EpicsPvServer.cpp | ⏳ 待进行 |
| 待定 | 4 | tpx4gui.json | ⏳ 待进行 |
| 待定 | 5 | 联调测试 | ⏳ 待进行 |

---

## 🔗 相关文件

- **IOC 配置**: `st.cmd`, `envPaths`, `config.json`
- **数据库文件**: `monitor.db`, `neutrons.db`, `heatmap_pvs.db`
- **应用代码**: `EpicsPvServer.cpp/.h`, `HeatmapController.cpp/.h`
- **GUI 配置**: `tpx4gui.json`
- **GUI 客户端**: `pvaccess_client.py`, `run_gui.py`

---

## 📞 问题排查

如果遇到问题，请检查：

1. **IOC 启动失败**
   - 检查 `envPaths` 中的路径是否正确
   - 确认所有依赖库都已安装
   - 查看错误日志

2. **pvAccess 服务器未启动**
   - 确认 EPICS 版本 >= 7.0（qsrv 模块）
   - 检查 Makefile 中是否链接了 pvAccess 库
   - 查看 `dbd/monitorROS.dbd` 是否包含 qsrv.dbd

3. **PV 无法访问**
   - 使用 `dbl` 命令查看 PV 是否已加载
   - 检查 PV 前缀是否正确
   - 确认网络配置和防火墙设置

---

**第一步已完成！✅**

准备好进行第二步了吗？
