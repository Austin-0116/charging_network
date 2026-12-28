#include "mainwindow.h"
#include "charging_data/database_connection.h"
#include "pages.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QTimeZone>
#include <QVBoxLayout>

MainWindow::MainWindow(bool inMemory, QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle("充电网 · 智能预约与动态计费");
    resize(1152, 760);

    auto *root = new QVBoxLayout;
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *central = new QWidget(this);
    central->setLayout(root);
    setCentralWidget(central);
    setupHeader(inMemory);
    setupClock();

    m_tabs = new QTabWidget(central);
    m_tabs->addTab(new ChargerMapPage, "充电桩地图");
    m_tabs->addTab(new ReservationPage, "时段预约");
    m_tabs->addTab(new BillingPage, "计费明细");
    m_tabs->addTab(new WorkOrderPage, "故障工单");
    root->addWidget(m_tabs, 1);

    statusBar()->setSizeGripEnabled(false);
    statusBar()->addPermanentWidget(new QLabel("时区   上海（UTC+8）", this));
    showStatus("预约与计费服务尚未接入，可浏览页面和调整演示时间。");
}

// 参考 04-LayoutLab-02，控件由父窗口管理，顶部状态不随页面切换而丢失。
void MainWindow::setupHeader(bool inMemory)
{
    auto *header = new QWidget(centralWidget());
    header->setObjectName("header");
    auto *line = new QHBoxLayout(header);
    line->setContentsMargins(28, 15, 28, 15);
    line->setSpacing(12);
    auto *logo = new QLabel(header);
    logo->setPixmap(QPixmap(":/logo.png").scaled(36, 36, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    line->addWidget(logo);
    auto *title = new QLabel("充电网", header);
    title->setObjectName("brand");
    line->addWidget(title);
    line->addWidget(new QLabel("智能预约与动态计费", header));
    line->addStretch();
    line->addWidget(new QLabel("配置   config/tariff.json（未加载）", header));
    m_mode = new QLabel(inMemory ? "InMemory  ·  离线演示" : "MySQL  ·  未检测", header);
    m_mode->setObjectName("mode");
    m_mode->setTextFormat(Qt::PlainText);
    line->addWidget(m_mode);
    if (!inMemory) {
        auto *probe = new QPushButton("检测连接", header);
        line->addWidget(probe);
        connect(probe, &QPushButton::clicked, this, &MainWindow::probeDatabase);
    }
    centralWidget()->layout()->addWidget(header);
}

void MainWindow::setupClock()
{
    auto *bar = new QWidget(centralWidget());
    bar->setObjectName("clockBar");
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(28, 13, 28, 13);
    row->setSpacing(10);
    row->addWidget(new QLabel("业务时间", bar));
    m_time = new QLabel(bar);
    m_time->setObjectName("businessTime");
    row->addWidget(m_time);
    row->addStretch();

    for (int delta : {-1, 1, 30, 0}) {
        QString text = "回到现在";
        if (delta < 0)
            text = "−1 分钟";
        else if (delta > 0)
            text = QString("+%1 分钟").arg(delta);
        auto *button = new QPushButton(text, bar);
        row->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, delta]() {
            m_offsetMinutes = delta == 0 ? 0 : m_offsetMinutes + delta;
            updateClock();
        });
    }
    centralWidget()->layout()->addWidget(bar);
    // GUI 线程的定时器只刷新时间文字，不驱动业务状态。
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::updateClock);
    timer->start(1000);
    updateClock();
}

void MainWindow::updateClock()
{
    const QDateTime now = QDateTime::currentDateTimeUtc().toTimeZone(QTimeZone("Asia/Shanghai"));
    m_time->setText(now.addSecs(60LL * m_offsetMinutes).toString("yyyy-MM-dd HH:mm"));
}

void MainWindow::showStatus(const QString &message)
{
    statusBar()->showMessage(message);
}

void MainWindow::probeDatabase()
{
    // B 的只读探测结束后会关闭连接。密码只在本次操作中使用。
    const auto config = charging::data::DatabaseConnectionConfig::fromEnvironment();
    bool accepted = false;
    QString password = QInputDialog::getText(
        this, "检测 MySQL 连接",
        QString("请输入 %1@%2:%3 的数据库密码").arg(config.userName, config.host).arg(config.port),
        QLineEdit::Password, {}, &accepted);
    if (!accepted)
        return;

    const auto info = charging::data::probeMySqlConnection(config, password);
    password.clear();
    if (!info.ok) {
        m_mode->setText("MySQL  ·  检测失败");
        // 避免将驱动返回的原始连接信息显示在窗口或写入日志。
        showStatus(info.errorMessage.contains("未加载 QMYSQL")
                       ? "未加载 QMYSQL 驱动，请检查 Qt 插件和 MySQL 客户端运行库。"
                       : "MySQL 检测失败，请检查服务、连接参数和账号权限。");
        return;
    }
    m_mode->setText("MySQL  ·  检测通过");
    showStatus(QString("MySQL %1，数据库 %2。只读检测已完成，临时连接已关闭。")
                   .arg(info.serverVersion, info.currentDatabase));
}
