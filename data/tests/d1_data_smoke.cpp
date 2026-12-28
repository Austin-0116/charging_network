#include "charging_data/database_connection.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QSqlDatabase>
#include <QString>
#include <QtGlobal>
#include <iostream>

namespace {

int failures = 0;

void expect(bool condition, const char *message)
{
    if (condition) {
        std::cout << "[PASS] " << message << "\n";
    } else {
        std::cout << "[FAIL] " << message << "\n";
        ++failures;
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    using charging::data::DatabaseConnectionConfig;

    const char *environmentNames[] = {"T06_DB_HOST", "T06_DB_PORT", "T06_DB_NAME", "T06_DB_USER"};
    bool wasSet[4] = {false, false, false, false};
    QByteArray oldValue[4];
    for (int i = 0; i < 4; ++i) {
        wasSet[i] = qEnvironmentVariableIsSet(environmentNames[i]);
        oldValue[i] = qgetenv(environmentNames[i]);
        qunsetenv(environmentNames[i]);
    }

    DatabaseConnectionConfig config = DatabaseConnectionConfig::fromEnvironment();
    expect(config.host == QStringLiteral("127.0.0.1"), "default host is 127.0.0.1");
    expect(config.port == 3306, "default port is 3306");
    expect(config.databaseName == QStringLiteral("charging_network"), "default database is charging_network");
    expect(config.userName == QStringLiteral("t06_app"), "default user is t06_app");

    qputenv("T06_DB_HOST", "db.example.test");
    qputenv("T06_DB_PORT", "13306");
    qputenv("T06_DB_NAME", "charging_override");
    qputenv("T06_DB_USER", "override_user");
    config = DatabaseConnectionConfig::fromEnvironment();
    expect(config.host == QStringLiteral("db.example.test"), "T06_DB_HOST overrides host");
    expect(config.port == 13306, "T06_DB_PORT overrides port");
    expect(config.databaseName == QStringLiteral("charging_override"), "T06_DB_NAME overrides database");
    expect(config.userName == QStringLiteral("override_user"), "T06_DB_USER overrides user");

    for (int i = 0; i < 4; ++i) {
        if (wasSet[i]) {
            qputenv(environmentNames[i], oldValue[i]);
        } else {
            qunsetenv(environmentNames[i]);
        }
    }

    const bool mysqlDriverAvailable = QSqlDatabase::isDriverAvailable(QStringLiteral("QMYSQL"));
    expect(mysqlDriverAvailable, "QMYSQL driver is available (libmysql.dll must be loadable)");
    if (!mysqlDriverAvailable) {
        std::cout << "Available Qt SQL drivers: "
                  << QSqlDatabase::drivers().join(QStringLiteral(", ")).toStdString() << "\n";
    }

    if (failures != 0) {
        std::cout << "charging_data D1 smoke: FAIL (" << failures << " checks)\n";
        return 1;
    }
    std::cout << "charging_data D1 smoke: PASS (configuration + QMYSQL availability; no database login)\n";
    return 0;
}
