#include "charging_data/database_connection.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>
#include <QtGlobal>

namespace charging::data {
namespace {

QString envOrDefault(const char *name, const QString &fallback)
{
    const QString value = qEnvironmentVariable(name).trimmed();
    return value.isEmpty() ? fallback : value;
}

} // namespace

DatabaseConnectionConfig DatabaseConnectionConfig::fromEnvironment()
{
    DatabaseConnectionConfig config;
    config.host = envOrDefault("T06_DB_HOST", config.host);

    const QString portText = envOrDefault("T06_DB_PORT", QString::number(config.port));
    bool portOk = false;
    const int port = portText.toInt(&portOk);
    if (portOk && port > 0 && port <= 65535) {
        config.port = port;
    }

    config.databaseName = envOrDefault("T06_DB_NAME", config.databaseName);
    config.userName = envOrDefault("T06_DB_USER", config.userName);
    return config;
}

DatabaseConnectionInfo probeMySqlConnection(
    const DatabaseConnectionConfig &config,
    const QString &password,
    const QString &connectionName)
{
    DatabaseConnectionInfo info;

    if (connectionName.trimmed().isEmpty()) {
        info.errorMessage = QStringLiteral("Qt 连接名不能为空。");
        return info;
    }
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QMYSQL"))) {
        info.errorMessage = QStringLiteral("Qt 未加载 QMYSQL 驱动。当前可用驱动：%1")
            .arg(QSqlDatabase::drivers().join(QStringLiteral(", ")));
        return info;
    }
    if (QSqlDatabase::contains(connectionName)) {
        info.errorMessage = QStringLiteral("Qt 连接名已存在：%1").arg(connectionName);
        return info;
    }

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), connectionName);
        db.setHostName(config.host);
        db.setPort(config.port);
        db.setDatabaseName(config.databaseName);
        db.setUserName(config.userName);
        db.setPassword(password);

        if (!db.open()) {
            info.errorMessage = db.lastError().text();
        } else {
            QSqlQuery query(db);
            query.setForwardOnly(true);
            if (!query.exec(QStringLiteral(
                    "SELECT VERSION() AS server_version, @@datadir AS data_directory, "
                    "DATABASE() AS current_database"))) {
                info.errorMessage = query.lastError().text();
            } else if (!query.next()) {
                info.errorMessage = QStringLiteral("连接成功，但只读探测查询没有返回行。");
            } else {
                info.serverVersion = query.value(0).toString();
                info.dataDirectory = query.value(1).toString();
                info.currentDatabase = query.value(2).toString();
                info.ok = true;
            }
            query.finish();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return info;
}

} // namespace charging::data
