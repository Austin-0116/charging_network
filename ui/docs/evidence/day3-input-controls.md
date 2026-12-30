# D3 后续：时间与车牌输入控件

> 2026-12-30，用户反馈后的修改；这是 day3-ui.md 之后的增量，不改 core / data 的计费口径。

## 修改

- **预约时间**：改为 DateTimePicker 组合控件：日期 QDateEdit（日历弹出，也可输入）；小时、分钟各有独立可编辑 QComboBox（小时 00–23、分钟 00–59），可下拉/滚轮选择，也可直接输入；提交仍转 Asia/Shanghai 的 epoch 分钟，走原 reserve → checkIn → startCharging → finishAndSettle 服务链路。
- **车牌号**：省份简称下拉（31 个省级简称）+ 发牌机关字母下拉（24 个，A–Z 去掉 I/O，可编辑）+ 后 5–6 位输入框；输入转大写，提交时拼接，例如 沪 + A + 12345 → 沪A12345。
- 未改价格公式与配置；旧 day3-ui.md / day3-tests.txt 保留为改控件前的历史证据。

## 验证（2026-12-30）

- ui/order_tests.cpp 增加断言：省份 31 项、字母 24 项；小时 24 项/分钟 60 项且可编辑；选小时 23、分钟 45 后 dateTime=23:45；直接输入 7、5 得 07:05。
- 同一 UI 测试继续走完整 InMemory reserve→conflict→checkIn→early start→same-minute finish→settled→getBill 流程：PASS（账单算例按 C 既有 60000 Wh / 1985 分）。
- 新空构建 configure/build exit 0；无密码 CTest：6 项 Passed、2 项 MySQL Skipped、0 failed；ui_order_tests 通过。本次控件改动未单独重跑真实 MySQL UI（B 的 D3 MySQL 此前 35/35；数据层未改）。

## 显示宽度修复（2026-12-30 14:24）

- 用户反馈选完小时/分钟后文本框内容被遮住。根因是全局 QSS 给 QComboBox/QDateEdit 的 14px 水平内边距用在固定 54px 的小控件上，选中文字区被箭头和 padding 挤没。
- `ui/resources/style.qss` 增加 `QDateEdit#date`、`QComboBox#hour`、`QComboBox#minute` 专用规则：减小 padding、内部 QLineEdit padding=0/无边框、drop-down 16px；DateTimePicker 日期最小宽度 132，小时/分钟各 60px。
- `ui/order_tests.cpp` 增加显示宽度断言：小时/分钟的内部 lineEdit 宽度分别 >= "23"/"59" 的字体度量；CTest 8 项中 6 passed、2 MySQL skipped、0 failed；ui_order_tests 通过。

## 车牌显示宽度修复（2026-12-30 14:29）

- 用户反馈省份/字母/后几位同样被挡住。`ui/resources/style.qss` 为 `QLineEdit#plate`、`QComboBox#plateProvince`、`QComboBox#plateCity` 增加局部 padding/箭头规则；宽度改为省 60px、字母 54px、后段最小 86px。
- `ui/order_tests.cpp` 增加本地显示宽度断言：省份可容纳当前汉字、字母内部 QLineEdit 可容纳 A、后段输入框可容纳 12345。新空构建 CTest 6 Passed/2 MySQL Skipped，ui_order_tests 通过。
