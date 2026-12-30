# T06 D3 全组联调页面（tests/qt-d3-integrated）

> 这是当前 `main`（`2267050`，已合入 A 的 core D3、B 的 data D3、C 的 ui D3）的**正式 `ui/` 构建**，并包含 2026-12-30 后续“时间/车牌选择控件”修改。不是临时另写的页面。
> 请保留整个文件夹（exe、DLL、plugins、config）；测试结束建议用“重置/刷新”或直接关掉窗口。


## 1. 点开看界面（推荐：离线演示，不需要密码）

双击 **`run-inmemory-ui.cmd`**（等价于 `charging_ui.exe --inmemory`），打开「充电网 · 智能预约与动态计费」。

页面上有四个标签：充电桩地图、时段预约、计费明细、故障工单（故障工单仍是 D4 占位）。

D3 人工走查步骤：

1. 点“时段预约”：选 GF-F01。车牌是“省份简称 + 发牌机关字母 + 后 5–6 位”：例如下拉选 沪 + A，再输入 12345。日期用日历选；小时 00–23、分钟 00–59 用下拉框选，也可以直接输入。然后点“提交预约”；
2. 选中新预约行，点“签到”；
3. 切到“计费明细”：选择该预约单，点“开始充电”；等一分钟或点顶部“+1 分钟”后再点“结束并结算”。同一分钟结算会被正确拒绝（InvalidInput）；
4. 账单明细会显示分段用电、三行费用、合计；可点“刷新账单”核对是从 getBill 读回的数据。地图页的充电桩状态也会同步变化。
5. 可另建一单后点“取消预约”验证取消；顶部“+30 分钟 / −1 分钟 / 回到现在”只调整业务时钟。

顶部勾选地图页的“显示演示预约”会切到带样例预约的 InMemory 存储（D2 已有功能）。

## 2. 用真实 MySQL 联调

双击 **`charging_ui.exe`**（或 `run-mysql-ui.cmd`）启动正式 MySQL 模式：
1. 右上角显示“MySQL · 未连接”时，点 **“连接数据库”**；
2. 在密码框输入本机 MySQL 账号 `t06_app` 的密码（默认 `127.0.0.1:3306 / charging_network`；密码只在本次运行的内存中，不写入文件）；
3. 连接后按第 1 节同样的步骤操作。所有写操作都走正式 `ChargingService`，界面不写 SQL；关闭重新打开或刷新后数据仍在。

注意：当前本机 `charging_network` 库里还有 **3 条旧的 Expired 预约（id 4–6，charger 3）**，这是前面联调留下的历史数据，不是本轮页面错误，也不影响 charger 1 的新预约/结算。界面会显示它们；不要为了本验收手动删除业务数据。

## 3. 自动 UI 回归（可选）

双击 **`run-inmemory-autotest.cmd`**：运行 C 的官方 `ui_order_tests.exe --inmemory -platform offscreen`，应看到：
- `PASS InMemory UI: #1 reserve, conflict, checkIn, startCharging, finishAndSettle, getBill, Idle`
- `PASS rejected early check-in, early start, same-minute finish and busy check-in; cancelled #2`
- `PASS 60000 Wh, 2 slices, 1800 + 180 + 5 = 1985 cents, bill reload and stale amount clearing`
- `PASS InMemory: expired order is read-only`

`ui_map_tests.exe` 也在包内（地图/D2 回归）；`ui_order_tests.exe` 依赖同目录的 DLL、plugins、config。

## 4. 本次复验结论（2026-12-30）

- 全新空目录 configure + build exit 0（Qt 6.12.1 MinGW / g++ 15.1.0 / MinGW Makefiles）。
- 新增控件断言：31 个省份、24 个字母、24 小时、60 分钟、可编辑、23:45/07:05 正确；并检查选中文本的显示宽度（23/59/沪/A/12345 均可完整显示）。
- 无密码 CTest：`data_tests`、`core_tests`（31 组、419 断言）、`charging_data_d2_unit_tests`、`charging_data_d3_unit_tests`（87 checks）、`ui_map_tests`、`ui_order_tests` 6 项 Passed；2 个 MySQL 测试 Skipped。
- 单独设真实 `T06_DB_PASSWORD` 跑 `charging_data_d3_mysql_tests`：**PASS (35/35 checks)**；MySQL 数据仅清理 `D3IT-%` 并恢复原计数（reservation=3，未动旧记录）。
- C 的 [day3-ui.md](../../ui/docs/evidence/day3-ui.md) 与 [day3-tests.txt](../../ui/docs/evidence/day3-tests.txt) 记录了其独立临时测试库上的全 8 项与 MySQL 跨年界面验收；D3 UI 的 `ui_order_tests` 在本次 InMemory 构建里也直接通过。
- 未发现阻断 D3 主流程的错误。代码审阅记录了两个非阻断的已知小边界：过期预约仍依赖写用例触发惰性回收，界面只读刷新不主动调用 `expireOverdue`（服务端仍会拒绝过期单的写操作，C 的测试在触发回收后验证了过期单不可操作）；MySQL 模式遇到非 `DatabaseFailure` 的读取错误时，顶部标签没有同步切成“查询失败”。

## 5. 来源

- exe：本轮从仓库根 CMake 的 `charging_ui` 目标全新构建；`ui_order_tests.exe`、`ui_map_tests.exe` 来自同一构建。
- 没有改 `core/`、`data/`、`ui/` 源文件，只新增了本测试包。
- 旧的数据层复制包仍在 `tests/d3-tests/`（控制台 87 项/MySQL 35 项测试）；旧 `tests/qt-d2-wiring` 是 D2 当时的演示，不是本次的 D3 页面，请以本目录为准。
