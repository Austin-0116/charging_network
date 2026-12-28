#pragma once

#include <QString>

namespace charging::data {

// D1 最小数据层骨架：只保存连接参数并做一次只读连通性探测。
// 本库 API 不读取、不保存密码：密码必须由调用方在运行时显式传入 probeMySqlConnection。
// 仅独立的手动工具 data/tests/smoke/db-smoke 为方便提供 T06_DB_PASSWORD 环境变量或密码框入口。
struct DatabaseConnectionConfig {
    QString host = QStringLiteral("127.0.0.1");
    int port = 3306;
    QString databaseName = QStringLiteral("charging_network");
    QString userName = QStringLiteral("t06_app");

    // 读取 T06_DB_HOST / T06_DB_PORT / T06_DB_NAME / T06_DB_USER；未设置时用上面的默认值。
    static DatabaseConnectionConfig fromEnvironment();
};

struct DatabaseConnectionInfo {
    bool ok = false;
    QString errorMessage;
    QString serverVersion;
    QString dataDirectory;
    QString currentDatabase;
};

// 用 QMYSQL 建立临时连接，只读查询 VERSION()、@@datadir、DATABASE()。
// 无论成功失败都关闭并移除该命名连接；connectionName 已被占用时直接返回失败。
DatabaseConnectionInfo probeMySqlConnection(
    const DatabaseConnectionConfig &config,
    const QString &password,
    const QString &connectionName = QStringLiteral("t06_d1_probe"));

} // namespace charging::data
