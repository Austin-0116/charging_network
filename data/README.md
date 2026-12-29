# T06 data 目录说明

> 适用范围：`feat/data` 的 B 线数据层（D1 数据库/连接 + D2 配置/仓储/预约事务）。
> 当前上手入口：[docs/day2-runbook.md](docs/day2-runbook.md)。D1 的建库、权限和连接探测仍见 [docs/db-runbook.md](docs/db-runbook.md)（该文是 D1 阶段手册，顶部有版本说明）。
> 实测证据：[D1](docs/evidence/day1-db-verification.md)、[D2 真实 MySQL](docs/evidence/day2-mysql-verification.md)。过程记录见 [开发日志](docs/开发日志.md)。

## 目录地图

```text
data/
├── CMakeLists.txt                         # charging_data 静态库 + D1 独立 smoke + D2 单元/MySQL 测试
├── README.md                              # 本目录地图（D2 已实现范围与测试入口）
├── sql/
│   ├── schema.sql                         # 正式：四表 DDL
│   ├── seed.sql                           # 正式：8 个初始充电桩（全部 Idle）
│   └── migrations/
│       └── 2026-12-28_reservation_times_nonnegative.sql  # 已有 reservation 表的 CHECK 迁移
├── src/
│   ├── database_connection.cpp            # D1：连接配置与只读探测
│   ├── tariff_config.cpp                  # D2：费率 JSON 严格加载
│   ├── in_memory_unit_of_work.cpp         # D2：内存仓储（快照事务；单测/演示）
│   ├── mysql_unit_of_work.cpp             # D2：QMYSQL 仓储与锁桩事务
│   ├── charging_service.cpp               # D2：统一业务入口与事务守卫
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
│   └── smoke/                             # D1 冒烟集中在这里
│       ├── d1_data_smoke.cpp              # 配置 + 驱动，不登录 MySQL
│       └── db-smoke/                      # 手动 GUI 冒烟：真实连接 + 只读探测
├── docs/
│   ├── day2-runbook.md                    # D2 构建、测试与真实 MySQL 操作
│   ├── db-runbook.md                      # D1 阶段运行手册（保留建库/权限/探测说明）
│   ├── evidence/day1-db-verification.md   # D1 实测证据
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

**D2 未实现**：D3/D4 的签到、开始/结束充电、结算、取消、故障工单、抢修堆、账单/工单查询，以及双连接并发验证（D4 做）。本分支只改 B 线允许的文件，不改 `core/`、`ui/` 和根 `CMakeLists.txt`；UI 由 C 接入。

## 正式配置 `config/tariff.json`（演示假设）

- 谷电 30 分/kWh：`[00:00,07:00)`、`[23:00,24:00)`；峰电 90 分/kWh：`[07:00,23:00)`。
- 节假日 2027-01-01（元旦）、2027-02-06（春节）示例 percent=120；`checkInLeadMinutes=15`、`defaultBufferMinutes=10`、`graceMinutes=10`、`overtimeCentsPerMinute=5`、`highwayPriorityWeight=10`、`vipPriorityWeight=20`。
- 日期和费率是为联调/测试固定的演示值，**不是官方电价**；修改配置后跑 `charging_data_d2_unit_tests` 会按字段校验，并锁住演示值对应的测试预期。

## 测试与证据

根工程当前 4 个 CTest：

| CTest 名称 | 需要 MySQL | 验证内容 |
| --- | --- | --- |
| `data_tests` | 否 | D1：配置默认/环境覆盖 + QMYSQL 驱动可用 |
| `core_tests` | 否 | A 线规则回归（本轮未改 core） |
| `charging_data_d2_unit_tests` | 否 | 费率正反例、列表过滤/排序、reserve 边界/缓冲/过期/非法输入、事务守卫回滚；2026-12-29 实测 99 checks 全 PASS |
| `charging_data_d2_mysql_tests` | 是 | 真 MySQL：写 Pending 并由第二连接读回、冲突不落库、endAt+buffer 边界、手工事务回滚、清理回基线；2026-12-29 实测 26/26 PASS |

- 无 `T06_DB_PASSWORD` 时 MySQL 集成测试打印 `[SKIP]` 并返回 77，CTest 记 **Skipped**，不是通过证据。本轮无密码全量运行：3 项 Passed、1 项 Skipped。
- 有密码时：`ctest --test-dir <build> -R "^charging_data_d2_mysql_tests$" -V`；测试只使用/清理车牌前缀 `D2IT-` 的行，开始前要求 `charger=8、Idle=8、reservation/fee_line/work_order=0`，否则拒绝执行。
- 详细命令、环境、逐条输出和缺陷修复：[day2-runbook.md](docs/day2-runbook.md)、[day2-mysql-verification.md](docs/evidence/day2-mysql-verification.md)。
- D1 独立配置时仍会建 `charging_data_d1_smoke`；根工程复用同一份 D1 smoke 源码为 `data_tests`，不在根中重复建该目标。

## 文档与旧缓存

- `docs/day2-runbook.md` 是当前 D2 的操作入口；`docs/db-runbook.md` 保留 D1 的建库、权限、seed 与 `probeMySqlConnection` 探测；历史条目/旧路径不改写。
- `docs/evidence/day1-db-verification.md` 与 `day2-mysql-verification.md` 分别记录各自时点的真实结果；不要用新记录覆盖旧证据。
- `tests/smoke/db-smoke/build/` 和 `archive/test_MySQL/build/` 是随文件移动的历史构建缓存，CMakeCache 里仍是旧绝对路径，**不要复用或据此判断当前能否构建**。请在空构建目录重新配置。`tests/smoke/db-smoke/build/Desktop_Qt_6_12_1_MinGW_64_bit_Debug/libmysql.dll` 仅是本机可用的旧运行库位置之一。

## 后续新增文件放哪

- 正式实现/公开头：`src/`、`src/include/charging_data/`；配置放仓库根 `config/`。
- 自动测试：新增 D2+ 测试接在 `data/CMakeLists.txt`；独立 GUI 冒烟仍放 `tests/smoke/` 各自子目录。
- 操作手册与证据：`docs/`；新复验追加新记录，不覆盖旧证据。
- 生成物：优先放仓库外构建目录，或仓库内已忽略的临时目录；不要把 build 提交版本库。
