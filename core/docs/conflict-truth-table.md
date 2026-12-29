# 冲突真值表（D1 冻结，D2 验收依据）

> 依据：`T06-充电网6天设计书.md` §2.1、`T06-充电网6天执行手册.md` §2 / §4-D2 第 3 条。
> 本表在 D1 冻结，D2 实现 `findConflict` / `findConflictInReservations` 后逐行跑通并提交真实通过输出。

## 1. 判定公式与口径

```text
new.startAt < old.endAt + old.bufferMinutes
&& old.startAt < new.endAt + new.bufferMinutes  → 冲突
```

- 区间左闭右开 `[startAt, endAt)`，只比较**同一充电桩**的记录；`startAt < endAt`，跨天合法。
- 占用区间为 `[startAt, endAt + bufferMinutes)`（左闭右开），因此**首尾相接不冲突**。
- **缓冲取记录快照**：`buffer_minutes` 与 `created_at` 在预约创建时写入 `reservation` 行；检测时逐条读取该记录自己的 `buffer_minutes`，不读取当前 `config/tariff.json` 的 `defaultBufferMinutes`。拟约同理使用本次预约采用的缓冲快照。已结算/已取消记录不因配置变更而重算。
- **活跃状态**：只比较 `Pending / CheckedIn / Charging`；排除 `Completed / Cancelled / Expired`。
- **返回值**：冲突时返回 `ConflictResult{conflict=true, conflictReservationId=命中的已有预约 id}`，上层转为 `Result::conflict(id)`（`ErrorCode::Conflict` + 中文提示）；无冲突返回 `conflict=false` 且 id 为空。
- **事务口径**：必须在 `SELECT … FOR UPDATE` 锁桩、同事务回收过期预约之后，以当前读构造输入；不得用锁前旧快照，也不得用 `WHERE start_at BETWEEN` 代替本公式。

为便于阅读，下表用 `Asia/Shanghai` 本地时刻表示；测试中换算为 `int64_t` epoch 分钟。设 `T` 为某日 00:00 的 epoch 分钟，则 16:00 = `T+960`，17:00 = `T+1020`，17:05 = `T+1025`，17:10 = `T+1030`，18:00 = `T+1080`，23:30 = `T+1410`，次日 00:20 = `T+1460`，次日 00:30 = `T+1470`。

## 2. 真值表

| 编号 | 场景 | 已有预约（同桩，除非注明） | 拟约 | 期望 | 返回 id |
|---|---|---|---|---|---|
| C01 | `buffer=0` 首尾相接 | 16:00–17:00，b=0，`Pending` | 17:00–18:00，b=0 | **不冲突** | 无 |
| C02 | `buffer=0` 部分重叠 | 16:00–17:00，b=0，`Pending` | 16:30–17:30，b=0 | 冲突 | 已有 id |
| C03 | **默认缓冲 17:05 例** | 16:00–17:00，b=10，`Pending`（占位至 17:10） | 17:05–18:00，b=10 | **冲突** | 已有 id |
| C04 | **默认缓冲 17:10 例** | 16:00–17:00，b=10，`Pending`（占位至 17:10） | 17:10–18:00，b=10 | **不冲突** | 无 |
| C05 | 仅新单带缓冲 | 16:00–17:00，b=0，`Pending` | 17:05–18:00，b=10 | 不冲突 | 无 |
| C06 | 仅旧单带缓冲 | 16:00–17:00，b=10，`Pending` | 17:10–18:00，b=0 | 不冲突 | 无 |
| C07 | 有缓冲的部分重叠 | 16:00–17:00，b=10，`Pending` | 16:55–17:30，b=10 | 冲突 | 已有 id |
| C08 | 完全包含（新包旧） | 16:30–16:45，b=0，`Pending` | 16:00–17:00，b=0 | 冲突 | 已有 id |
| C09 | 完全包含（旧包新） | 16:00–17:00，b=0，`Pending` | 16:20–16:40，b=0 | 冲突 | 已有 id |
| C10 | 区间相等 | 16:00–17:00，b=10，`Pending` | 16:00–17:00，b=10 | 冲突 | 已有 id |
| C11 | **跨午夜重叠** | 23:30–次日 00:20，b=10，`Pending`（占位至次日 00:30） | 次日 00:25–01:00，b=10 | **冲突** | 已有 id |
| C12 | **跨午夜边界相等** | 23:30–次日 00:20，b=10，`Pending`（占位至次日 00:30） | 次日 00:30–01:00，b=10 | 不冲突 | 无 |
| C13 | **不同桩** | 桩 1：16:00–17:00，b=10，`Pending` | 桩 2：16:30–17:30，b=10 | **不冲突** | 无 |
| C14 | **不同状态（活跃）** | 分别取 `Pending` / `CheckedIn` / `Charging` 各一条 16:00–17:00，b=10 | 16:30–17:30，b=10 | 三种均**冲突** | 对应已有 id |
| C15 | **不同状态（已结束）** | 分别取 `Completed` / `Cancelled` / `Expired` 各一条 16:00–17:00，b=10 | 16:30–17:30，b=10 | 三种均**不冲突** | 无 |
| C16 | **缓冲快照：旧单大于新配置** | 创建时 b=10 的 16:00–17:00（当前配置已改为 `defaultBufferMinutes=0`） | 17:05–18:00，b=0（按新配置快照） | **冲突**（按旧单快照 17:10 判） | 已有 id |
| C17 | **缓冲快照：旧单小于新配置** | 创建时 b=0 的 16:00–17:00（当前配置已改为 `defaultBufferMinutes=10`） | 17:05–18:00，b=10（按新配置快照） | **不冲突**（按旧单快照 17:00 判） | 无 |
| C18 | 多条命中 | 同桩两条均冲突的已有预约 id=7、id=9 | 16:00–17:00，b=0 | 冲突，返回首个命中的已有 id（确定性顺序由输入顺序决定） | 7 |
| C19 | 非法输入 | — | `startAt >= endAt` 或 `bufferMinutes < 0` | 调用方先返回 `InvalidInput`，不进入冲突比较 | 无 |

## 3. D2 验收方式

- 以 `vector<Interval>` / `vector<ReservationRecord>` 构造上述输入，逐行断言 `conflict` 与 `conflictReservationId`，其中 C14 三条活跃状态、C15 三条结束状态都要单独断言。
- 额外回归：同桩 + 不同桩混合输入、过期记录先回收后再检测、冲突错误经 `Result::conflict(id)` 映射后 `error == ErrorCode::Conflict` 且 `message` 含“冲突”。
- 提交真实运行输出（C 的中文提示映射亦可用同一组错误码核对）。

## 4. D2 验收结果（2026-12-29，A）

- 真值表 C01–C19 已在 `core/tests/core/test_conflict.cpp` 逐行断言，测试分组名与编号一致（C01–C12、C13–C15、C16–C17、C18、C19）；C14 三个活跃状态、C15 三个终态分别单独断言并校验各自返回 id / 无冲突。
- 运行命令：`g++ -std=c++17 -Wall -Wextra -pedantic -Werror -Icore/src/core/include core/src/core/src/*.cpp core/tests/core/*.cpp -o core_tests.exe && ./core_tests.exe`
- 真实输出（节选）：`core_tests: 31 组, 384 项断言, 0 项失败`（含 D2 状态机不变式与 Charger 契约用例，零编译警告；`-O2` 同样全过）。
- 结论：D1 冻结的冲突口径（同桩、只比较活跃预约、左闭右开、逐条使用记录快照缓冲、返回冲突预约 id）与实现一致，D2 冲突纯函数及状态机可通过验收。
