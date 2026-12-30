# T06 B线 D3 控制台测试包（tests/d3-tests）

> 2026-12-30 的 `feat/data` 工作区编译。**请保留整个文件夹**（两个 exe、DLL、plugins、config），不要只复制 exe。
> 这是数据层控制台测试，不是项目正式界面；正式页面看 `/ui` 和 `charging_ui.exe`。

## 1. 单元测试（不需要 MySQL 密码）

双击 **`charging_data_d3_unit_tests.exe`** 或 `run-d3-unit-tests.cmd`。程序会自动读取同目录的 `config/tariff.json`，结束时等待回车；控制台已切换 UTF-8 代码页。

预期最后一行：

```text
charging_data D3 tests: PASS (87 checks)
```

覆盖签到、开始充电、结算三行费用、取消费用、过期回收、4 种写失败回滚重试、活跃预约索引和工单最大堆；不连接也不修改 MySQL。

## 2. 真实 MySQL D3 集成测试

1. 确认本机 MySQL84 服务正在运行。
2. 双击 **`charging_data_d3_mysql_tests.exe`**（或 `run-d3-mysql-tests.cmd`）。控制台出现 `Enter t06_app MySQL password (input hidden):` 后输入 `t06_app` 密码，输入不显示；密码只在本次进程内存使用，不写文件、不打印。
3. 预期最后一行：`charging_data D3 MySQL integration: PASS (35/35 checks)`。

- 测试走真实 QMYSQL：reserve → checkIn → startCharging → finishAndSettle，核对三行 `fee_line` 合计等于 total，重新连接可读；还覆盖 fee_line/COMMIT 失败回滚、cancel、expireOverdue。
- 只临时写入车牌前缀 `D3IT-` 的预约，结束前自己清理；只操作 charger 1/2/4，不删除其他历史预约。
- 前置：8 个 charger 全为 Idle，且 charger 1/2/4 当前没有既有预约。当前本库有 3 条 charger 3 的历史预约，日志会显示 baseline 与 after_cleanup 均为 `reservation=3`；这是正常的，不要为测试清空其他数据。
- 没有交互控制台（例如 Qt Creator 把输入重定向）或已在环境设置 `T06_DB_PASSWORD` 时：无变量的 SKIP 返回 77（**不是通过**）；有变量则直接使用它。
- 控制台输出是纯文本；如果字体/终端不能显示中文，请用 Windows Terminal / `run-d3-*.cmd`，或设置 `chcp 65001`。

## 3. 文件与源码

- `charging_data_d3_unit_tests.exe`、`charging_data_d3_mysql_tests.exe`：控制台测试。
- `config/tariff.json`：与仓库根 `config/tariff.json` 一致（谷30/峰90 分，节假日120%，宽限10分钟，超时5分/分钟）。
- 测试源码：`data/tests/d3_tests.cpp`、`data/tests/mysql_d3_tests.cpp`；说明见 `data/docs/day3-runbook.md`。
- `run-d3-*.cmd` 仅做启动和 pause 包装，不含密码。
- 全部 QMYSQL/QtCore/QtSql 运行库已随包提供；包内无密码、无构建缓存。
