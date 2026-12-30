# D3 验收记录：充电切片、计价与超时罚款（2026-12-30，A）

> 依据：`T06-充电网6天设计书.md` §3.1–§3.3 / §7.1、`T06-充电网6天执行手册.md` §4-D3。
> 接口沿用 D1 冻结签名，D3 无签名变更。

## 1. 交付与验收对应

| 任务要求 | 实现 | 单测位置与断言要点 |
|---|---|---|
| 恒定功率按分钟推 Wh、按峰谷/午夜/日期/节假日边界切片、非空才保留、整数向下取整 | `core/pricing.cpp` `buildEnergySlices`：边界 = 每日 00:00 + 各峰谷时段起止；逐片用累计整数电量差分 `floor(P*(e-start)/60) - floor(P*(s-start)/60)`，`wh <= 0` 跳过；每片带 `startAt/endAt/wh/rateCentsPerKwh/holidayPercent/holidayName/bandName` | `test_pricing.cpp`「跨峰谷 / 午夜 / 节假日日期切片」：2026-10-01 22:50 → 2026-10-02 08:10，120kW，切 4 片，逐片精确 Wh = 20000 / 120000 / 960000 / 20000，合计 1,120,000 Wh；节假日名称/倍率只落在 10-01；另断言极低功率不足 1 分钟不产生 0Wh 切片 |
| PricingStrategy / TimeOfUsePricingStrategy、int64 累计防溢出、整单只舍入一次、基础费与最终费分离、节假日加价取差额 | `PricingStrategy` 抽象接口 + `TimeOfUsePricingStrategy` 直接返回 `computeEnergyCharge`；`checkedMul/checkedAdd` 逐步防溢出；`(N+50000)/100000` 整单一次舍入；`holidayPremium = energyCents - energyBaseCents` | `test_pricing.cpp`「设计书 §3.2 三个可核验算例」：两段 500Wh×45 → **45 分**（并断言逐片舍入错误口径得 **46 分** ≠ 45）；普通 500Wh×45 + 节假日 500Wh×45×120% → **50 分 = 基础 45 + 加价 5**；1000Wh×40 → **40 分**。另含舍入边界 49/50、溢出返回 `Overflow`、倍率 <100 返回 `InvalidInput` |
| 跨天与峰谷切片合计/舍入的精确预期 | 同上 | 上述 4 片合计：`N=3,942,000,000 → 39420 分`，基础 `37800 分`，加价 `1620 分`，`totalWh=1,120,000`，全部逐项断言 |
| 超时罚款与故障免罚：`finish=end+grace` 不罚、超 1 分钟计 1 分钟、独立于倍率 | `core/penalty.cpp` `computeOvertimePenalty`：`max(0, finish-(end+grace)) × centsPerMinute`；`faultTerminated=true` 直接 0；不做任何倍率乘法 | `test_penalty.cpp`「超时罚款边界」：1000 结束 +10 宽限 → 1010 不罚、1011 计 1 分钟 5 分、1020 计 10 分钟 50 分；故障中止 5000 仍 0；跨天 23:50 结束 +10 宽限 → 次日 00:00 不罚、00:01 计 1 分钟；宽限 0 边界；负数 `InvalidInput`、宽限相加溢出 `Overflow` |
| 给 B 的结算返回可直接保存的总 Wh、能源费、罚款、三项费用和切片 | `core/penalty.cpp` `buildBill`：返回 `Bill{energyWh, energyCents, penaltyCents, totalCents, feeLines(固定3行), slices}`；行和与总额不一致/溢出均拒绝 | `test_penalty.cpp`「固定三行账单与合计对账」：`energyWh=1000`、`energyCents=50`、`penaltyCents=10`（不乘 120%）→ `total=60`；三行 `45+5+10`；`bill.slices` 完整保留并逐字段断言；「错误传播」验证计价溢出/非法切片/总额溢出/行合计不一致均返回 `Result`，不抛异常 |
| 对不合理输入给出明确错误、不静默吃溢出 | `buildEnergySlices` 校验配置、`0 <= start < finish`、功率非负，电量分子溢出返回 `Overflow`；`computeEnergyCharge` 对负 Wh/负费率/倍率<100 返回 `InvalidInput` | `test_pricing.cpp`：非法配置、`start==finish`、负功率返回 `InvalidInput`，`INT_MAX` 功率 × 5e9 分钟返回 `Overflow`；`test_penalty.cpp` 溢出与非法输入同上 |

## 2. 运行命令与真实输出

```bash
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -Werror -Icore core/*.cpp core/tests/*.cpp -o core_tests.exe
./core_tests.exe
```

```text
t06 charging_core 规则自测开始

== 值对象 Money / TimeRange / 安全整数运算 ==

== Charger 抽象基类与 FastCharger / SlowCharger ==

== ErrorCode / 中文显示映射 ==

== 配置校验 validateTariffConfig ==

== Asia/Shanghai 本地时间转换 ==

== 充电桩状态机显式迁移表 ==

== 预约状态机显式迁移表 ==

== 惰性过期回收判定 expireDecision ==

== 预约入口前置校验 ==

== 恒定功率整数电量 computeEnergyWh ==

== D2 不变式：仅 Idle 可签到 ==

== D2 不变式：未来预约不改桩状态 ==

== D2 不变式：维修桩回空闲只走工单 ==

== D2 不变式：无权改状态不产生副作用 ==

== 基础闭开区间重叠 overlaps ==

== D2 真值表 C01-C12：同桩缓冲快照冲突 ==

== D2 真值表 C13-C15：不同桩与活跃状态过滤 ==

== D2 真值表 C16-C17：缓冲取记录快照，不取当前配置 ==

== D2 真值表 C18：多条命中返回首个冲突 id ==

== D2 真值表 C19：非法输入先校验、非活跃记录跳过 ==

== 同桩混合输入与缓冲占位溢出回归 ==

== 设计书 §3.2 三个可核验算例（整单一次舍入） ==

== 四舍五入边界与溢出保护 ==

== 跨峰谷 / 午夜 / 节假日日期切片 ==

== 超时罚款边界（独立于电价与节假日倍率） ==

== 固定三行账单与合计对账 ==

== buildBill 错误传播：计价溢出/非法切片/总额溢出均返回 Result，不抛异常 ==

== 工单优先级计算（报障时快照） ==

== 最大堆完整排序：priority DESC, reportedAt ASC, id ASC ==

== 只允许完成堆顶、重建顺序一致 ==

== 活跃预约哈希索引：同车牌多条活跃单与清理 ==

----------------------------------------
core_tests: 31 组, 419 项断言, 0 项失败
```

- 编译：`-Wall -Wextra -pedantic -Werror` 零警告；运行退出码 0。
- 结论：D3 三个固定算例、跨天/峰谷切片、罚款免罚及三行账单按精确预期值全部通过，可交 B 对接结算。
