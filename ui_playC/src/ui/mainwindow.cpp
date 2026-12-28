#include "mainwindow.h"
#include "displaytext.h"
#include "pages.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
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
    showStatus("数据服务尚未接入，当前仅可浏览页面和调整演示时间。");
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
    auto *mode = new QLabel(inMemory ? "InMemory  ·  离线演示" : "MySQL  ·  未连接", header);
    mode->setObjectName("mode");
    line->addWidget(mode);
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

void MainWindow::showError(const QString &action, const QString &code, qint64 conflictId)
{
    showStatus(QString("%1失败：%2").arg(action, DisplayText::error(code, conflictId)));
}
