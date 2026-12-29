#include "mainwindow.h"
#include "charging_data/in_memory_unit_of_work.h"
#include "charging_data/mysql_unit_of_work.h"
#include "charging_data/tariff_config.h"
#include "pages.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

MainWindow::MainWindow(bool inMemory, QWidget *parent)
    : QMainWindow(parent), m_inMemory(inMemory)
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
    m_map = new ChargerMapPage(inMemory);
    m_tabs->addTab(m_map, "充电桩地图");
    connect(m_map, &ChargerMapPage::refreshRequested, this, [this] {
        if (m_service)
            refreshMap();
        else if (m_inMemory)
            initialize();
        else
            connectDatabase();
    });
    if (inMemory) {
        connect(m_map, &ChargerMapPage::demoChanged, this, [this](bool enabled) {
            m_demo = enabled;
            initialize();
        });
    }
    m_tabs->addTab(new ReservationPage, "时段预约");
    m_tabs->addTab(new BillingPage, "计费明细");
    m_tabs->addTab(new WorkOrderPage, "故障工单");
    root->addWidget(m_tabs, 1);

    statusBar()->setSizeGripEnabled(false);
    statusBar()->addPermanentWidget(new QLabel("时区   上海（UTC+8）", this));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 0)
            refreshMap();
    });
    initialize(inMemory ? QString{} : qEnvironmentVariable("T06_DB_PASSWORD"));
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
    m_config = new QLabel(header);
    line->addWidget(m_config);
    m_mode = new QLabel(inMemory ? "InMemory  ·  离线演示" : "MySQL  ·  未连接", header);
    m_mode->setObjectName("mode");
    m_mode->setTextFormat(Qt::PlainText);
    line->addWidget(m_mode);
    if (!inMemory) {
        auto *probe = new QPushButton("连接数据库", header);
        line->addWidget(probe);
        connect(probe, &QPushButton::clicked, this, &MainWindow::connectDatabase);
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
            refreshMap();
        });
    }
    centralWidget()->layout()->addWidget(bar);
    // GUI 线程的定时器只刷新时间文字，不驱动业务状态。
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::updateClock);
    timer->start(1000);
    updateClock();
}

std::int64_t MainWindow::updateClock()
{
    const auto now = QDateTime::currentSecsSinceEpoch() / 60 + m_offsetMinutes;
    m_time->setText(DisplayText::businessTime(now).toString("yyyy-MM-dd HH:mm"));
    return now;
}

namespace {
// 只有离线演示勾选后才装入样例。仍由数据层完成列表查询及排序。
std::unique_ptr<charging::data::InMemoryUnitOfWork> demoStore(std::int64_t now)
{
    using namespace t06;
    auto chargers = charging::data::makeSeedChargerRecords();
    for (auto &charger : chargers) {
        if (charger.id == 1)
            charger.state = ChargerState::Charging;
        else if (charger.id == 6)
            charger.state = ChargerState::Reserved;
        else if (charger.id == 8)
            charger.state = ChargerState::FaultMaintenance;
    }
    auto sample = [now](int id, int charger, int start, int end, ReservationStatus status) {
        ReservationRecord r;
        r.id = id;
        r.chargerId = charger;
        r.startAt = now + start;
        r.endAt = now + end;
        r.status = status;
        return r;
    };
    std::vector<ReservationRecord> rows{
        sample(101, 1, -20, 20, ReservationStatus::Charging),
        sample(102, 6, 5, 65, ReservationStatus::CheckedIn),
        sample(103, 3, 15, 45, ReservationStatus::Pending),
        sample(104, 1, 35, 75, ReservationStatus::Pending)
    };
    return std::make_unique<charging::data::InMemoryUnitOfWork>(std::move(chargers), std::move(rows));
}
}

void MainWindow::initialize(QString password)
{
    using namespace charging::data;
    m_service.reset(); // 服务引用仓储，须先释放。
    m_store.reset();
    const auto now = updateClock();
    auto unavailable = [this, now](const QString &message) {
        m_map->showMap(MapResult::failure(t06::ErrorCode::InvalidInput, message.toStdString()), now);
        showStatus(message);
    };

    QString path = "config/tariff.json";
    if (!QFileInfo::exists(path))
        path = QCoreApplication::applicationDirPath() + "/" + path;
    const auto tariff = loadTariffConfig(path);
    m_config->setToolTip(QFileInfo(path).absoluteFilePath());
    m_config->setText(tariff.ok() ? "配置   config/tariff.json" : "配置加载失败");
    if (!tariff.ok()) {
        if (!m_inMemory)
            m_mode->setText("MySQL  ·  未连接");
        return unavailable(DisplayText::failure(tariff));
    }

    if (m_inMemory) {
        m_store = m_demo ? demoStore(now) : std::make_unique<InMemoryUnitOfWork>();
    } else {
        if (password.isNull()) {
            m_mode->setText("MySQL  ·  未连接");
            return unavailable("请点击右上角“连接数据库”，输入密码后查看站点。");
        }
        auto connection = MySqlUnitOfWork::create(DatabaseConnectionConfig::fromEnvironment(), password);
        password.clear();
        if (!connection.ok()) {
            m_mode->setText("MySQL  ·  连接失败");
            return unavailable("连接失败，请检查数据库服务、驱动和账号设置后重新连接。");
        }
        m_store = std::move(*connection);
    }
    m_service.emplace(*m_store, *tariff);
    refreshMap();
}

void MainWindow::refreshMap()
{
    const auto now = updateClock();
    if (!m_service)
        return;
    auto result = loadMap(*m_service, now);
    if (!m_inMemory) {
        const bool failed = result.error == t06::ErrorCode::DatabaseFailure;
        m_mode->setText(failed ? "MySQL  ·  查询失败" : "MySQL  ·  已连接");
        if (failed)
            result.message = "读取站点或预约失败，请检查数据库连接和表结构后重新连接。";
    }
    m_map->showMap(result, now);
    if (result.ok())
        showStatus(QString("已加载 %1 个充电桩，预约信息更新于 %2。")
                       .arg(result->size()).arg(m_time->text()));
    else
        showError("加载地图", result);
}

void MainWindow::showStatus(const QString &message)
{
    statusBar()->showMessage(message);
}

void MainWindow::connectDatabase()
{
    const auto config = charging::data::DatabaseConnectionConfig::fromEnvironment();
    bool accepted = false;
    QString password = QInputDialog::getText(
        this, "连接 MySQL",
        QString("请输入 %1@%2:%3 的数据库密码").arg(config.userName, config.host).arg(config.port),
        QLineEdit::Password, {}, &accepted);
    if (accepted)
        initialize(std::move(password));
}
