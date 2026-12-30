# Qt D2 演示程序（可直接运行）

这是从构建目录整理出来的 Windows x64 预构建演示包，直接运行 `charging_ui.exe`，不需要安装 Qt 或设置 PATH。

## 运行

- **离线演示（InMemory）**：在本目录打开终端，执行 `.\charging_ui.exe --inmemory`。地图会显示 8 个桩，时段预约页可直接提交预约并查看缓冲冲突。
- **MySQL 模式**：直接运行 `charging_ui.exe`，点顶部的“连接 MySQL”，运行时输入数据库密码。默认连接参数与 D2 的 `data/docs/day2-runbook.md` 一致，密码不会保存。

## 目录说明

- `charging_ui.exe`：Qt 演示程序（包含 D2 数据接线、地图/下拉状态更新和时间滚动选择器）。
- `config/tariff.json`：费率配置，必须和 exe 保持相对路径；程序启动时从这里加载。
- `Qt6*.dll`、`libgcc_s_seh-1.dll`、`libstdc++-6.dll`、`libwinpthread-1.dll`：Qt 和 MinGW 运行库。
- `libmysql.dll`、`libssl-3-x64.dll`、`libcrypto-3-x64.dll`、`msvcp140.dll`、`vcruntime140*.dll`：MySQL 驱动直接依赖的本地运行库。
- `plugins/platforms/qwindows.dll`：Windows 平台插件；`plugins/sqldrivers/qsqlmysql.dll`：MySQL SQL 驱动；另外保留 style 与 ico 插件。

**上传时请把整个 `tests/qt-d2-wiring` 目录一起提交**，只上传 exe 会缺少 Qt 运行库和插件。此包是直接运行用的演示构建，不替代 `core/tests`、`data/tests` 里的源码测试，也无需依赖 `.dsh-tmp`。
