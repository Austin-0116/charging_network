#include "mainwindow.h"
#include "charging_data/in_memory_unit_of_work.h"
#include "charging_data/mysql_unit_of_work.h"
#include "charging_data/tariff_config.h"
#include "pages.h"

#include <QApplication>
#include <QFile>
#include <QIcon>
#include <QStyleFactory>
#include <QStyleHints>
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
#include <functional>

void MainWindow::configureApplication(QApplication &app)
{
    app.setStyle(QStyleFactory::create("Fusion"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Light);
#endif
    app.setWindowIcon(QIcon(":/logo.png"));
    QFile style(":/style.qss");
    if (style.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(style.readAll()));
}

MainWindow::MainWindow(bool inMemory, QWidget *parent, DemoClock clock)
    : QMainWindow(parent), m_inMemory(inMemory), m_clock(clock)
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
            refreshPages();
        else if (m_inMemory)
            initialize();
        else
            connectDatabase();
    });
    if (inMemory) {
        connect(m_map, &ChargerMapPage::demoChanged, this, [this](bool enabled) {
            m_demo = enabled;
            m_service.reset();
            m_store.swap(m_otherStore);
            initialize();
        });
    }
    setupOrders();
    m_tabs->addTab(new WorkOrderPage, "故障工单");
    root->addWidget(m_tabs, 1);

    statusBar()->setSizeGripEnabled(false);
    statusBar()->addPermanentWidget(new QLabel("时区   上海（UTC+8）", this));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 1)
            refreshPagesAt(updateClock(), m_billing->selectedId());
        else if (index == 0 || index == 2)
            refreshPages();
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
            if (delta)
                m_clock.advance(delta);
            else
                m_clock.reset();
            refreshPages();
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
    const auto now = m_clock.now();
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
        r.plate = "沪A" + std::to_string(12000 + id);
        r.createdAt = now - 30;
        if (status == ReservationStatus::CheckedIn || status == ReservationStatus::Charging)
            r.checkedInAt = now - (status == ReservationStatus::Charging ? 20 : 5);
        if (status == ReservationStatus::Charging)
            r.chargingStartedAt = now - 20;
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
    if (!m_inMemory)
        m_store.reset();
    const auto now = updateClock();

    QString path = "config/tariff.json";
    if (!QFileInfo::exists(path))
        path = QCoreApplication::applicationDirPath() + "/" + path;
    const auto tariff = loadTariffConfig(path);
    m_config->setToolTip(QFileInfo(path).absoluteFilePath());
    m_config->setText(tariff.ok() ? "配置   config/tariff.json" : "配置加载失败");
    if (!tariff.ok()) {
        if (!m_inMemory)
            m_mode->setText("MySQL  ·  未连接");
        return clearPages(now, DisplayText::failure(tariff));
    }

    if (m_inMemory) {
        if (!m_store)
            m_store = m_demo ? demoStore(now) : std::make_unique<InMemoryUnitOfWork>();
    } else {
        if (password.isNull()) {
            m_mode->setText("MySQL  ·  未连接");
            return clearPages(now, "请点击右上角“连接数据库”，输入密码后查看站点。");
        }
        auto connection = MySqlUnitOfWork::create(DatabaseConnectionConfig::fromEnvironment(), password);
        password.clear();
        if (!connection.ok()) {
            m_mode->setText("MySQL  ·  连接失败");
            return clearPages(now, "连接失败，请检查数据库服务、驱动和账号设置后重新连接。");
        }
        m_store = std::move(*connection);
    }
    m_service.emplace(*m_store, *tariff);
    clearPages(now, "正在读取站点与预约…");
    refreshPagesAt(now);
}

void MainWindow::setupOrders()
{
    m_reservations = new ReservationPage;
    m_billing = new BillingPage;
    m_tabs->addTab(m_reservations, "时段预约");
    m_tabs->addTab(m_billing, "计费明细");
    connect(m_reservations, &ReservationPage::validationFailed, this, &MainWindow::showStatus);
    connect(m_reservations, &ReservationPage::refreshRequested, this, &MainWindow::refreshPages);
    connect(m_billing, &BillingPage::refreshRequested, this, &MainWindow::refreshPages);
    connect(m_reservations, &ReservationPage::selectionChanged, m_billing, &BillingPage::selectOrder);
    connect(m_reservations, &ReservationPage::reserveRequested, this,
            [this](qint64 charger, const QString &plate, qint64 start, qint64 end) {
        if (!m_service)
            return;
        const auto now = updateClock();
        if (end <= now)
            return showStatus("预约结束时间必须晚于当前业务时间。");
        const auto result = m_service->reserve(charger, plate.toStdString(), start, end, now);
        if (!result.ok()) {
            refreshPagesAt(now);
            return showError("提交预约", result);
        }
        const bool loaded = refreshPagesAt(now, *result);
        showStatus(QString("预约 #%1 已提交。").arg(*result)
                   + (loaded ? "" : "列表刷新失败，请刷新记录，勿重复提交。"));
    });
    connect(m_reservations, &ReservationPage::cancelRequested, this, [this](qint64 id) {
        runAction("取消预约", &Service::cancel, id);
    });
    connect(m_reservations, &ReservationPage::checkInRequested, this, [this](qint64 id) {
        runAction("签到", &Service::checkIn, id);
    });
    connect(m_billing, &BillingPage::startRequested, this, [this](qint64 id) {
        runAction("开始充电", &Service::startCharging, id);
    });
    connect(m_billing, &BillingPage::settleRequested, this, [this](qint64 id) {
        if (!id || !m_service)
            return;
        const auto now = updateClock();
        const auto result = m_service->finishAndSettle(id, now);
        if (!result.ok()) {
            refreshPagesAt(now);
            return showError("结束并结算", result);
        }
        const bool loaded = refreshPagesAt(now, id, &*result);
        showStatus(QString("预约 #%1 已结算。").arg(id)
                   + (loaded ? "" : "列表刷新失败，请重新加载账单。"));
    });
    connect(m_billing, &BillingPage::billRequested, this, [this](qint64 id) {
        if (!id || !m_service)
            return;
        const auto result = m_service->getBill(id);
        if (result.ok())
            m_billing->showBill(*result);
        else
            m_billing->clearBill("读取账单失败：" + DisplayText::failure(result));
    });
}

void MainWindow::runAction(const QString &name, Action action, qint64 id)
{
    if (!id || !m_service)
        return;
    const auto now = updateClock();
    const auto result = std::invoke(action, *m_service, id, now);
    const bool loaded = refreshPagesAt(now, id);
    if (!result.ok())
        return showError(name, result);
    showStatus(QString("预约 #%1 %2成功。").arg(id).arg(name)
               + (loaded ? "" : "刷新失败，请重新加载。"));
}

void MainWindow::clearPages(std::int64_t now, const QString &message)
{
    m_map->showMap(MapResult::failure(t06::ErrorCode::InvalidInput, message.toStdString()), now);
    m_reservations->showOrders({}, {}, now, 0);
    m_billing->showOrders({}, {}, 0);
    m_billing->clearBill(message);
    showStatus(message);
}

void MainWindow::refreshPages()
{
    refreshPagesAt(updateClock());
}

bool MainWindow::refreshPagesAt(std::int64_t now, qint64 preferred, const t06::Bill *settled)
{
    if (!m_service)
        return false;
    auto failed = [this, now](const auto &result) {
        if (!m_inMemory && result.error == t06::ErrorCode::DatabaseFailure) {
            m_mode->setText("MySQL  ·  查询失败");
            clearPages(now, "读取站点或预约失败，请检查数据库连接和表结构后重新连接。");
        } else {
            clearPages(now, DisplayText::failure(result));
        }
        return false;
    };
    const auto chargers = m_service->listChargers();
    if (!chargers.ok())
        return failed(chargers);
    const auto orders = m_service->listReservations();
    if (!orders.ok())
        return failed(orders);
    const auto cards = buildMap(*chargers, *orders, now);
    if (!cards.ok())
        return failed(cards);
    if (!m_inMemory)
        m_mode->setText("MySQL  ·  已连接");

    m_map->showMap(cards, now);
    m_reservations->showOrders(*cards, *orders, now, preferred ? preferred : m_reservations->selectedId());
    m_billing->showOrders(*cards, *orders, preferred ? preferred : m_billing->selectedId(), settled);
    showStatus(QString("已加载 %1 个充电桩、%2 笔预约，更新于 %3。")
                   .arg(cards->size()).arg(orders->size()).arg(m_time->text()));
    return true;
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
