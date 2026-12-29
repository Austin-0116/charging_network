# T06 第一天 · C 界面与工程集成

**已冻结（2026-12-28）**。三方确认记录见 [核心接口冻结文档 §11](../../core/docs/interface-freeze.md)。以该文档为准，变更由三方同步。本页只记录 C 的接入约定。

## 界面确认项

- [x] 失败时显示 `Result::message`。发生冲突且消息未包含对应单号时，补充 `conflictReservationId`。枚举统一调用 `t06::displayName()`，例如 `FaultCancel` 为“报障取消”，`Expired` 作为关闭原因为“过期回收”。
- [x] 地图按 `chargerId` 对 `listReservations` 返回的有序活跃预约分组，派生当前和下一预约，空项显示“暂无”。保留 `listChargers` 返回的原始桩状态。空闲桩有当前待签到预约时，地图显示“已预约”并同步扣减分区空闲数。无需逐桩查询。
- [x] 在“时段预约”页选中 `Pending` 订单后调用 `checkIn(reservationId, now)`。服务校验签到条件，成功后刷新预约和地图。
- [x] 四页共用业务时钟。每轮操作只取一次 `now`，以 epoch 分钟显式传入服务。界面按上海时区显示，时间按钮只调整演示偏移。
- [x] 按 §6 展示 `getBill` 返回的三行费用与分段快照。抢修队列按 `listWorkOrders` 的顺序显示，首条 `Open` 工单为堆顶。

## D1 接入范围

从[根工程](../../CMakeLists.txt)接入 `core`、`core/tests`、`data` 和 `ui`。[数据工程](../../data/CMakeLists.txt)提供 `charging_data`，根工程用[现有冒烟测试](../../data/tests/smoke/d1_data_smoke.cpp)注册 `data_tests`。

四页目前提供布局、演示时间和状态提示。默认模式可手动调用数据层的只读连接检测。签到、预约、计费和工单服务尚未接线。
