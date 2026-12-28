#include <QApplication>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QString>

#include "charging_data/database_connection.h"

// B 线 D1 手动验收工具：只调用公开的 charging_data::probeMySqlConnection()。
// 连接参数由 fromEnvironment() 读取，密码仅来自本次进程的环境或密码框，不写入源码/日志。
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    const charging::data::DatabaseConnectionConfig config =
        charging::data::DatabaseConnectionConfig::fromEnvironment();

    // 与旧版 db-smoke 一样：优先 T06_DB_PASSWORD；没有配置时弹窗输入。
    // 密码只在本次进程内存中使用，不保存到磁盘。
    QString password = qEnvironmentVariable("T06_DB_PASSWORD");
    if (password.isEmpty()) {
        bool accepted = false;
        password = QInputDialog::getText(
            nullptr, QStringLiteral("db_smoke - MySQL 登录"),
            QStringLiteral("请输入 MySQL 用户 '%1' 的密码：").arg(config.userName),
            QLineEdit::Password, QString(), &accepted);
        if (!accepted)
            return 4;
    }

    // 验收目标是真正调用公开探测 API，不再在这里自行用 QSqlDatabase 直连。
    const charging::data::DatabaseConnectionInfo info =
        charging::data::probeMySqlConnection(config, password);
    if (!info.ok) {
        const QString detail = info.errorMessage.isEmpty()
            ? QStringLiteral("（未提供错误信息）") : info.errorMessage;
        QMessageBox::critical(
            nullptr, QStringLiteral("db_smoke - 失败"),
            QStringLiteral("probeMySqlConnection 返回 ok = false。\n\n错误：%1")
                .arg(detail)
            + QStringLiteral("\n\n用户：%1\n库：%2\n地址：%3:%4")
                  .arg(config.userName, config.databaseName, config.host)
                  .arg(config.port));
        return 2;
    }

    QMessageBox::information(
        nullptr, QStringLiteral("db_smoke - 成功"),
        QStringLiteral("charging_data::probeMySqlConnection 已连通！\n\n")
        + QStringLiteral("ok = true\nserverVersion = %1\ndataDirectory = %2\ncurrentDatabase = %3")
              .arg(info.serverVersion, info.dataDirectory, info.currentDatabase));
    return 0;
}
