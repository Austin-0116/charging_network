# T06 data 目录说明

> 适用范围：`feat/data` 的数据线目录。目录整理只做分组和路径更新；2026-12-28 对齐修订另为 reservation 新增时间戳非负 CHECK（已有库的迁移见下），其余 SQL 语义、数据库内容或业务接口未改。
> 运行步骤见 [docs/db-runbook.md](docs/db-runbook.md)，D1 当时实测记录见 [docs/evidence/day1-db-verification.md](docs/evidence/day1-db-verification.md)。

## 目录地图

```text
data/
├── CMakeLists.txt                         # charging_data 静态库 + D1 自动自检入口
├── README.md                              # 本目录地图
├── sql/
│   ├── schema.sql                         # 正式：四表 DDL
│   ├── seed.sql                           # 正式：8 个初始充电桩
│   └── migrations/
│       └── 2026-12-28_reservation_times_nonnegative.sql  # 已有 reservation 表的 CHECK 迁移
├── src/
│   ├── database_connection.cpp            # 正式：charging_data 的实现
│   └── include/charging_data/
│       └── database_connection.h          # 正式：公开头
├── tests/
│   └── smoke/                             # 所有冒烟集中在这里
│       ├── d1_data_smoke.cpp              # 自动自检：配置 + 驱动，不登录 MySQL
│       └── db-smoke/                      # 手动 GUI 冒烟：真实连接 MySQL
│           ├── CMakeLists.txt
│           └── main.cpp
├── docs/
│   ├── db-runbook.md                      # D1 运行手册（当前路径以此为准）
│   ├── evidence/day1-db-verification.md   # D1 实测证据（历史路径有整理注记）
│   └── 开发日志.md                         # 项目开发日志
└── archive/
    └── test_MySQL/                        # 旧 Qt Creator 生成缓存，仅归档
```

## 正式功能和脚本

- `src/` 与 `data/CMakeLists.txt` 属于正式功能 `charging_data`。公开头在 `src/include/charging_data/`，`target_include_directories` 的 PUBLIC 目录也已改到 `src/include`；调用方仍写 `#include "charging_data/database_connection.h"`。
- 当前正式功能只到 B 线 D1：`DatabaseConnectionConfig::fromEnvironment()` 和只读的 `probeMySqlConnection()`。D2 的 DAO、预约事务、回滚和工单堆尚未实现。
- `sql/` 是正式建库脚本：`schema.sql` 建四表，`seed.sql` 以幂等方式写入 8 个桩。不要把它们当测试夹具或随意重跑。
- `sql/migrations/2026-12-28_reservation_times_nonnegative.sql`：因 `CREATE TABLE IF NOT EXISTS` 不会改已有表，已建过 reservation 的库需在 `schema.sql` 之后单独执行本迁移一次；新库的 schema 已含该 CHECK。执行前先阅读 [运行手册第 4 节](docs/db-runbook.md)。用户回报已于 2026-12-28 在本机真实库执行成功，助手未持有密码独立复核。

## 冒烟测试（tests/smoke/）

| 位置 | 怎么跑 | 验证什么 | 会不会登录 MySQL |
| --- | --- | --- | --- |
| `tests/smoke/d1_data_smoke.cpp` | 由 `data/CMakeLists.txt` 构建，CTest 名称 `charging_data_d1_smoke` | 默认 host/port/db/user、四个 `T06_DB_*` 覆盖、QMYSQL 驱动可用 | 不登录；不能替代真实连接验收 |
| `tests/smoke/db-smoke/` | 独立 Qt Widgets 工程，目标 `db_smoke`，需手动运行 | 调用正式 `charging_data::probeMySqlConnection()`，输入密码后真实连接，弹窗显示 `ok / serverVersion / dataDirectory / currentDatabase` | 会；密码来自 `T06_DB_PASSWORD` 或密码框，不写入文件 |

- `db-smoke` 是手动 GUI 验收工具，不是 CTest 自动测试；它已改为通过公开的 `probeMySqlConnection()` 探测，不再自行直接连接 Qt SQL。自动回归只跑 `d1_data_smoke`；独立配置和构建 `db-smoke` 不能证明已经登录过数据库。
- 构建配置、PATH 和预期输出见 [docs/db-runbook.md 第 6 节](docs/db-runbook.md)。D1 自动 smoke 应看到 9 个 `[PASS]`、CTest `1/1 Passed`，最后一行包含 `no database login`。

## 文档与归档

- `docs/db-runbook.md` 是当前操作手册，路径已按整理后的目录更新。
- `docs/evidence/day1-db-verification.md` 是 14:xx 当时实测的历史记录。它保留当时看到的结果与时间，顶部加了整理前后路径对应注记；不要用旧路径去定位现在的文件。
- `docs/开发日志.md` 记录过程，较早条目里的 `tools/db-smoke`、`data/include` 等是历史路径。本轮整理已追加说明，旧条目不改写。
- `archive/test_MySQL/` 只有旧的 Qt Creator 生成缓存，没有源码，也没有 CMakeLists.txt，不是仍在运行的测试，不参与当前构建。

## 旧 build 缓存怎么处理

`tests/smoke/db-smoke/build/` 和 `archive/test_MySQL/build/` 是随文件一起移动的历史构建缓存，目的是不丢掉版本库里已有的内容。里面的 CMakeCache、Makefile 等仍写着整理前的绝对路径，**不要直接复用或据此判断当前源码能否构建**；请在空的临时构建目录用 CMake 重新配置。`tests/smoke/db-smoke/build/Desktop_Qt_6_12_1_MinGW_64_bit_Debug/libmysql.dll` 仅作为本机运行库，其位置已写进 runbook。

## 后续新增文件放哪

- 正式实现、公开头：`src/`、`src/include/charging_data/`。
- 冒烟测试：`tests/smoke/`；独立的 GUI 冒烟各自建子目录，自动测试接在 `data/CMakeLists.txt` 或后续的根测试目标。
- 操作手册和证据：`docs/`；不要覆盖旧证据，新的复验追加新记录。
- 生成物：优先放仓库外的构建目录，或仓库内已忽略的临时目录；不要把新 build 提交进版本库。
