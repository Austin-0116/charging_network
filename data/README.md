# T06 data 目录说明

> 适用范围：`feat/data` 的 B 线数据层（D1 数据库/连接 + D2 配置/仓储/预约 + D3 签到/充电/结算/账单/索引）。
> 当前上手入口：[docs/day3-runbook.md](docs/day3-runbook.md)；D2 流程见 [docs/day2-runbook.md](docs/day2-runbook.md)，D1 建库/授权/探测见 [docs/db-runbook.md](docs/db-runbook.md)。
> 实测证据：[D1](docs/evidence/day1-db-verification.md)、[D2 真实 MySQL](docs/evidence/day2-mysql-verification.md)、[D3 验证](docs/evidence/day3-verification.md)。过程记录见 [开发日志](docs/开发日志.md)。

## 目录地图

```text
data/
├── CMakeLists.txt                         # charging_data 静态库 + D1 独立 smoke + D2/D3 单元/MySQL 测试
├── README.md                              # 本目录地图（D2 已实现范围与测试入口）
├── sql/
│   ├── schema.sql                         # 正式：四表 DDL
│   ├── seed.sql                           # 正式：8 个初始充电桩（全部 Idle）
│   └── migrations/
│       └── 2026-12-28_reservation_times_nonnegative.sql  # 已有 reservation 表的 CHECK 迁移
├── src/
│   ├── database_connection.cpp            # D1：连接配置与只读探测
│   ├── tariff_config.cpp                  # D2：费率 JSON 严格加载
│   ├── in_memory_unit_of_work.cpp         # D2/D3：内存仓储（快照事务；单测/演示）
│   ├── mysql_unit_of_work.cpp             # D2/D3：QMYSQL 仓储、锁桩事务与费用行
│   ├── charging_service.cpp               # D2/D3：统一业务入口、充电流程、账单与索引
│   └── include/charging_data/
│       ├── database_connection.h
│       ├── tariff_config.h
│       ├── unit_of_work.h                 # 仓储/事务抽象
│       ├── in_memory_unit_of_work.h
│       ├── mysql_unit_of_work.h
│       └── charging_service.h
├── tests/
│   ├── d2_tests.cpp                       # D2：配置反例、InMemory、预约边界与守卫回滚（不连数据库）
│   ├── mysql_d2_tests.cpp                 # D2：真实 MySQL 写读/冲突/回滚/清理（需要运行时密码）
│   ├── d3_tests.cpp                       # D3：签到/充电/结算/取消/回滚/索引堆单测
│   ├── mysql_d3_tests.cpp                 # D3：真实 MySQL 全流程/回滚/重连/清理
│   └── smoke/                             # D1 冒烟集中在这里
│       ├── d1_data_smoke.cpp              # 配置 + 驱动，不登录 MySQL
│       └── db-smoke/                      # 手动 GUI 冒烟：真实连接 + 只读探测
├── docs/
│   ├── day3-runbook.md                    # D3 API、构建、MySQL 测试与快照格式
│   ├── day2-runbook.md                    # D2 构建、测试与真实 MySQL 操作
│   ├── db-runbook.md                      # D1 阶段运行手册（保留建库/权限/探测说明）
│   ├── evidence/day1-db-verification.md   # D1 实测证据
│   ├── evidence/day3-verification.md       # D3 验证结论/覆盖/边界
│   ├── evidence/day3-mysql-verification.txt # D3 真库测试原样输出
│   ├── evidence/day2-mysql-verification.md# D2 真实验证记录与缺陷修复
│   └── 开发日志.md                         # 项目开发日志
└── archive/
    └── test_MySQL/                        # 旧 Qt Creator 生成缓存，仅归档，不参与构建
```

仓库根的 `config/tariff.json` 是 D2 的正式费率配置（不在 `data/` 下）。当前数值是演示假设，见下文。

## D2 正式功能（当前）

- **配置**：`charging::data::loadTariffConfig(filePath)` / `parseTariffConfig(jsonText)` 返回 `t06::Result<t06::TariffConfig>`。未知键、缺失键、类型错误、越界都返回 `InvalidInput`，中文 `message` 指向字段（如 `bands[0].rateCentsPerKwh`）。费率时段必须全天覆盖且不重叠；节假日日期为合法且不重复的 `YYYY-MM-DD`，percent≥100；分钟/权重参数≥0。
- **仓储与事务边界**：`IUnitOfWork` 提供 `listChargers`（按站点/状态过滤）、`listReservations`（按桩/车牌/状态过滤；桩号、startAt、id 升序）、`begin/commit/rollbackTransaction`、`lockChargerForUpdate`、`expireOverdueForCharger`、`listActiveReservationsForChargerForUpdate`、`insertReservation`。写事务由 `ChargingService` 的作用域守卫收口，失败或异常整体回滚。
- **InMemoryUnitOfWork**：8 个种子桩和 0 条预约，事务保存/回滚整库快照；只用于单测与 `--inmemory` 演示，不能代替 MySQL 验收，也不提供多连接隔离语义。
- **MySqlUnitOfWork**：`create(config, password)` 打开 QMYSQL 连接并设置 `READ COMMITTED`；每个实例是独立命名连接、只由创建线程使用；密码仅在调用栈中传入，不保存或输出。锁桩后用 `SELECT … FOR UPDATE` 当前读，不自动重连。
- **ChargingService**：D2 只实现 `listChargers`、`listReservations`、`reserve(chargerId, plate, startAt, endAt, now)`，是 UI/调用方的统一入口。`now` 全部显式传入，单位为 Unix epoch 分钟；不读系统时间。
- **reserve 语义**：同一事务按“锁 charger 行 → 回收该桩过期预约 → 当前读活跃预约 → `validateReserve` → 含缓冲冲突检测 → 插入 Pending → 提交”执行；成功返回新 `id`，`createdAt=now`，`bufferMinutes=config.defaultBufferMinutes`，**不改 charger.state**。活跃预约的 buffer 用其创建时快照，新单用配置默认值。成功/失败、异常均不留半成品。
- **错误**：输入非法、桩不存在、`FaultMaintenance`、冲突、数据库失败分别用 core 的 ErrorCode 与中文 message；`Conflict` 必带 `conflictReservationId`。时间区间为左闭右开；`buffer=0` 时首尾相接不冲突；所有用例显式给 `now`。

`reserve` 的过期回收只在写用例内发生：`Pending` 的 `endAt<=now` 变 `Expired`；`CheckedIn` 到期变 `Expired`，且该桩不再有 CheckedIn 时把 `Reserved` 释放为 `Idle`；`Charging` 不在回收范围内。查询 `listReservations` 不隐式改数据。

## D3 已实现（当前，2026-12-30）

- **ChargingService** 新增 `checkIn(reservationId, now)`、`startCharging(reservationId, now)`、`finishAndSettle(reservationId, now)`、`cancel(reservationId, now)`、`getBill(reservationId)`、`expireOverdue(now)`、`listWorkOrders()`。每个写用例锁目标 charger、回收该桩过期记录、重读预约并验证所属桩，然后按 core 规则校验，在同一事务写预约/桩/三行 fee_line；失败或异常回滚。
- **计费**：`finishAndSettle` 调用 core 的 `buildEnergySlices` → `computeOvertimePenalty(false)` → `buildBill`，写 `Completed/UserFinish`、电量、能源费、罚款、合计、`energy_snapshot_json` 和固定三行 `fee_line`，charger 回 `Idle`；`getBill` 读回并核对切片、三行和合计。同分钟开始又结束为 `InvalidInput`。
- **索引与堆**：`ChargingService` 保存 `ActiveReservationIndex`（按车牌/桩号到活跃 id 集合）和只含 Open 工单的 `WorkOrderMaxHeap`，构造/显式 `rebuildIndexes()` 时从数据库重建，COMMIT 成功后刷新，失败不改。
- **边界**：仅 `Pending` 可取消（先回收过期）→ `Cancelled/UserCancel`；`CheckedIn` 到期释放 `Reserved` 桩；`Charging` 不自动结束。
- **D3 未实现**：D4 的报障/完成抢修事务、故障免罚完整链、真正的双连接并发验证。本轮未改 `core/`、`ui/`、根 `CMakeLists.txt`。

## 正式配置 `config/tariff.json`（演示假设）

- 谷电 30 分/kWh：`[00:00,07:00)`、`[23:00,24:00)`；峰电 90 分/kWh：`[07:00,23:00)`。
- 节假日 2027-01-01（元旦）、2027-02-06（春节）示例 percent=120；`checkInLeadMinutes=15`、`defaultBufferMinutes=10`、`graceMinutes=10`、`overtimeCentsPerMinute=5`、`highwayPriorityWeight=10`、`vipPriorityWeight=20`。
- 日期和费率是为联调/测试固定的演示值，**不是官方电价**；修改配置后跑 `charging_data_d2_unit_tests` 会按字段校验，并锁住演示值对应的测试预期。

## 测试与证据

根工程当前 7 个 CTest：

| CTest 名称 | 需要 MySQL | 验证内容 |
| --- | --- | --- |
| `data_tests` | 否 | D1：配置默认/环境覆盖 + QMYSQL 驱动可用 |
| `core_tests` | 否 | A 线规则回归 |
| `charging_data_d2_unit_tests` | 否 | D2 单元，99 checks（2026-12-29 实测） |
| `charging_data_d2_mysql_tests` | 是 | D2 真库旧门禁要求全库空表；2026-12-29 实测 26/26（当前库有历史预约时不适用） |
| `charging_data_d3_unit_tests` | 否 | D3 InMemory：签到/充电/结算/取消/回滚/索引/堆，2026-12-30 实测 87 checks PASS |
| `charging_data_d3_mysql_tests` | 是 | D3 真库：全流程、注入回滚、重连读、取消/过期；2026-12-30 实测 35/35 PASS |
| `ui_map_tests` | 否 | C 线 UI 回归（InMemory 离屏） |

- 2026-12-30 无密码全量：data_tests、core_tests、charging_data_d2_unit_tests、charging_data_d3_unit_tests、ui_map_tests **Passed**；两个 MySQL 集成测试 **Skipped**（0 failed）。完整输出：[day3-ctest.txt](docs/evidence/day3-ctest.txt)，D3 unit 原样输出：[day3-unit-tests.txt](docs/evidence/day3-unit-tests.txt)。
- MySQL 测试没有 `T06_DB_PASSWORD` 时打印 `[SKIP]` 并 return 77（CTest Skipped），不是通过。D3 MySQL 运行前要求 8 桩全 Idle 且 charger 1/2/4 无既有预约；当前库保留 3 条 charger 3 的历史预约，测试不删除它们；清理后计数与 baseline 相同（reservation=3）。完整证据：[day3-verification.md](docs/evidence/day3-verification.md)、[day3-mysql-verification.txt](docs/evidence/day3-mysql-verification.txt)。
- 旧 D2 MySQL 测试的 strict baseline（三表全空）目前不满足；本轮没有带密码重跑 D2 MySQL，也没有为其清理历史数据。D2 的 InMemory 单元仍通过。
- 详细命令与排障：[day3-runbook.md](docs/day3-runbook.md)，历史 D2 见 [day2-runbook.md](docs/day2-runbook.md)。
- 可执行测试包：[tests/d3-tests](../tests/d3-tests/README.md)：两个 D3 控制台测试 exe + 所需 DLL + config；无参数可运行，MySQL 版会隐藏输入密码。

## 文档与旧缓存

- `docs/day2-runbook.md` 是当前 D2 的操作入口；`docs/db-runbook.md` 保留 D1 的建库、权限、seed 与 `probeMySqlConnection` 探测；历史条目/旧路径不改写。
- `docs/evidence/day1-db-verification.md` 与 `day2-mysql-verification.md` 分别记录各自时点的真实结果；不要用新记录覆盖旧证据。
- `tests/smoke/db-smoke/build/` 和 `archive/test_MySQL/build/` 是随文件移动的历史构建缓存，CMakeCache 里仍是旧绝对路径，**不要复用或据此判断当前能否构建**。请在空构建目录重新配置。`tests/smoke/db-smoke/build/Desktop_Qt_6_12_1_MinGW_64_bit_Debug/libmysql.dll` 仅是本机可用的旧运行库位置之一。

## 后续新增文件放哪

- 正式实现/公开头：`src/`、`src/include/charging_data/`；配置放仓库根 `config/`。
- 自动测试：新增 D2+ 测试接在 `data/CMakeLists.txt`；独立 GUI 冒烟仍放 `tests/smoke/` 各自子目录。
- 操作手册与证据：`docs/`；新复验追加新记录，不覆盖旧证据。
- 生成物：优先放仓库外构建目录，或仓库内已忽略的临时目录；不要把 build 提交版本库。
