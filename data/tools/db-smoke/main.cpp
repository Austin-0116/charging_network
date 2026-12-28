#include <QApplication>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>

// D1 冒烟测试：确认 QMYSQL 驱动能加载，并真实连接 MySQL。
// 连接参数从环境变量读取，密码不写进源码。
// 使用弹窗显示结果，不依赖 Qt Creator 的控制台输出面板。
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    auto showError = [](const QString &title, const QString &detail) {
        QMessageBox::critical(nullptr, QStringLiteral("db_smoke - 失败"),
                              title + QStringLiteral("\n\n") + detail);
    };

    const QStringList drivers = QSqlDatabase::drivers();
    if (!drivers.contains(QStringLiteral("QMYSQL"))) {
        showError(QStringLiteral("驱动列表中没有 QMYSQL。当前驱动列表："),
                  drivers.join(QStringLiteral(", ")));
        return 1;
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"));
    db.setHostName(qEnvironmentVariable("T06_DB_HOST", "127.0.0.1"));
    db.setPort(qEnvironmentVariable("T06_DB_PORT", "3306").toInt());
    db.setDatabaseName(qEnvironmentVariable("T06_DB_NAME", "charging_network"));
    db.setUserName(qEnvironmentVariable("T06_DB_USER", "t06_app"));

    // 优先使用环境变量；没有配置时弹窗输入，避免出现 using password: NO。
    // 密码只保存在本次进程内存中，不写入源码或文件。
    QString password = qEnvironmentVariable("T06_DB_PASSWORD");
    if (password.isEmpty()) {
        bool accepted = false;
        password = QInputDialog::getText(
            nullptr, QStringLiteral("db_smoke - MySQL 登录"),
            QStringLiteral("请输入 MySQL 用户 '%1' 的密码：").arg(db.userName()),
            QLineEdit::Password, QString(), &accepted);
        if (!accepted)
            return 4;
    }
    db.setPassword(password);

    if (!db.open()) {
        showError(QStringLiteral("db.open() 失败，请把下面整段内容发给我："),
                  db.lastError().text()
                  + QStringLiteral("\n\n用户: ") + db.userName()
                  + QStringLiteral("\n库: ") + db.databaseName()
                  + QStringLiteral("\n地址: ") + db.hostName()
                  + QStringLiteral(":") + QString::number(db.port()));
        return 2;
    }

    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT VERSION(), @@datadir, DATABASE()")) || !q.next()) {
        showError(QStringLiteral("查询失败："), q.lastError().text());
        return 3;
    }

    QMessageBox::information(nullptr, QStringLiteral("db_smoke - 成功"),
        QStringLiteral("QMYSQL 已连通！\n\nVERSION(): ") + q.value(0).toString()
        + QStringLiteral("\n@@datadir: ") + q.value(1).toString()
        + QStringLiteral("\nDATABASE(): ") + q.value(2).toString());
    return 0;
}
