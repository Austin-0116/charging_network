#include "pages.h"
#include "displaytext.h"

#include <QDateTimeEdit>
#include <QHash>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimeZone>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QScrollArea>
#include <QScrollBar>
#include <QPixmap>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
// 四页共用相同的标题、内容区和空状态。没有接入服务时不展示虚构订单或金额。
QLabel *label(const QString &text, const QString &name)
{
    auto *item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    item->setObjectName(name);
    return item;
}

QVBoxLayout *pageLayout(QWidget *page, const QString &title, const QString &hint)
{
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(30, 24, 30, 26);
    layout->setSpacing(16);
    auto *heading = new QHBoxLayout;
    heading->setSpacing(15);
    heading->addWidget(label(title, "title"));
    heading->addWidget(label(hint, "hint"));
    heading->addStretch();
    layout->addLayout(heading);
    return layout;
}

QVBoxLayout *panel(QBoxLayout *parent, int stretch = 0)
{
    auto *frame = new QFrame;
    frame->setObjectName("panel");
    auto *inside = new QVBoxLayout(frame);
    inside->setContentsMargins(22, 20, 22, 20);
    inside->setSpacing(14);
    parent->addWidget(frame, stretch);
    return inside;
}

QHBoxLayout *formRow(QVBoxLayout *layout)
{
    auto *container = new QWidget;
    container->setEnabled(false);
    auto *row = new QHBoxLayout(container);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);
    layout->addWidget(container);
    return row;
}

QComboBox *selector(const QString &hint)
{
    auto *combo = new QComboBox;
    combo->setPlaceholderText(hint);
    combo->setMinimumWidth(155);
    return combo;
}

QLineEdit *field(const QString &hint)
{
    auto *edit = new QLineEdit;
    edit->setPlaceholderText(hint);
    edit->setMinimumWidth(110);
    return edit;
}

void emptyTable(QVBoxLayout *area, const QStringList &columns, const QString &message)
{
    auto *header = new QWidget;
    header->setObjectName("columns");
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(16, 10, 16, 10);
    for (const QString &name : columns)
        row->addWidget(label(name, "column"), 1);
    area->addWidget(header);
    area->addStretch();
    area->addWidget(label(message, "hint"), 0, Qt::AlignCenter);
    area->addStretch();
}

QString stateStyle(t06::ChargerState state)
{
    using t06::ChargerState;
    switch (state) {
    case ChargerState::Idle: return "Idle";
    case ChargerState::Reserved: return "Reserved";
    case ChargerState::Charging: return "Charging";
    case ChargerState::FaultMaintenance: return "FaultMaintenance";
    }
    return {};
}

QWidget *chargerCard(const ChargerCard &card, std::int64_t now)
{
    const auto &c = card.charger;
    auto *frame = new QFrame;
    frame->setObjectName("chargerCard");
    auto *box = new QVBoxLayout(frame);
    box->setContentsMargins(15, 12, 15, 13);
    box->setSpacing(6);
    auto *head = new QHBoxLayout;
    head->addWidget(label(QString::fromStdString(c.code), "chargerCode"));
    head->addStretch();
    const auto state = card.displayState();
    head->addWidget(label("●  " + DisplayText::name(state), stateStyle(state)));
    box->addLayout(head);
    box->addWidget(label(QString::fromStdString(c.siteName), "hint"));
    const auto power = QString::number(c.ratedPowerW / 1000.0, 'g', 10);
    box->addWidget(label(DisplayText::name(c.kind) + "   ·   " + power + " kW", "power"));
    auto *line = new QFrame;
    line->setObjectName("separator");
    line->setFixedHeight(1);
    box->addWidget(line);
    auto addSlot = [box, now](const QString &caption, const auto &reservation) {
        auto *row = new QHBoxLayout;
        row->addWidget(label(caption, "hint"));
        row->addStretch();
        if (reservation) {
            auto *time = label(DisplayText::reservationTime(*reservation, now), "slotTime");
            time->setAccessibleName(caption + " " + time->text());
            time->setToolTip(DisplayText::name(reservation->status));
            row->addWidget(time);
        } else {
            row->addWidget(label("暂无", "hint"));
        }
        box->addLayout(row);
    };
    addSlot("当前预约", card.current);
    addSlot("下一预约", card.next);
    return frame;
}

void addZone(QVBoxLayout *layout, t06::SiteType site, const std::vector<ChargerCard> &cards,
             std::int64_t now)
{
    auto *heading = new QHBoxLayout;
    auto *icon = new QLabel;
    const bool highway = site == t06::SiteType::Highway;
    icon->setPixmap(QPixmap(highway ? ":/highway.png" : ":/city.png")
                        .scaledToHeight(32, Qt::SmoothTransformation));
    heading->addWidget(icon);
    heading->addWidget(label(DisplayText::name(site), "subtitle"));
    layout->addLayout(heading);

    auto *grid = new QGridLayout;
    grid->setSpacing(12);
    int count = 0;
    int idle = 0;
    for (const auto &card : cards) {
        if (card.charger.siteType != site)
            continue;
        if (card.displayState() == t06::ChargerState::Idle)
            ++idle;
        grid->addWidget(chargerCard(card, now), count / 4, count % 4);
        ++count;
    }
    heading->addWidget(label(QString("空闲 %1 / %2").arg(idle).arg(count), "hint"));
    heading->addStretch();
    if (!count) {
        layout->addWidget(label("该分区暂无充电桩", "hint"));
        delete grid;
        return;
    }
    for (int column = 0; column < 4; ++column)
        grid->setColumnStretch(column, 1);
    layout->addLayout(grid);
}
} // namespace

ChargerMapPage::ChargerMapPage(bool offline, QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 14, 28, 12);
    layout->setSpacing(10);
    auto *heading = new QHBoxLayout;
    heading->setSpacing(16);
    heading->addWidget(label("站点概览", "title"));
    m_summary = label({}, "hint");
    heading->addWidget(m_summary);
    heading->addStretch();
    if (offline) {
        auto *demo = new QCheckBox("显示演示预约");
        heading->addWidget(demo);
        connect(demo, &QCheckBox::toggled, this, &ChargerMapPage::demoChanged);
    }
    auto *refresh = new QPushButton("刷新地图");
    refresh->setObjectName("refreshMap");
    heading->addWidget(refresh);
    connect(refresh, &QPushButton::clicked, this, &ChargerMapPage::refreshRequested);
    layout->addLayout(heading);
    m_scroll = new QScrollArea;
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    layout->addWidget(m_scroll, 1);
}

void ChargerMapPage::showMap(const MapResult &result, std::int64_t now)
{
    const int scroll = m_scroll->verticalScrollBar()->value();
    auto *content = new QWidget;
    content->setObjectName("mapContent");
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 8, 4);
    layout->setSpacing(10);
    if (!result.ok()) {
        m_summary->clear();
        auto *message = label(DisplayText::failure(result), "mapMessage");
        message->setWordWrap(true);
        message->setAlignment(Qt::AlignCenter);
        layout->addWidget(message);
    } else {
        m_summary->setText(QString("共 %1 个充电桩").arg(result->size()));
        addZone(layout, t06::SiteType::Highway, *result, now);
        layout->addSpacing(4);
        addZone(layout, t06::SiteType::Urban, *result, now);
        layout->addStretch();
    }
    m_scroll->setWidget(content);
    m_scroll->verticalScrollBar()->setValue(scroll);
}

namespace {
QTableWidget *orderTable(const QStringList &names, const QString &objectName)
{
    auto *table = new QTableWidget(0, names.size());
    table->setObjectName(objectName);
    table->setHorizontalHeaderLabels(names);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(38);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setMinimumSectionSize(80);
    table->horizontalHeader()->setHighlightSections(false);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->setWordWrap(false);
    return table;
}

void appendRow(QTableWidget *table, const QStringList &values)
{
    const int row = table->rowCount();
    table->insertRow(row);
    for (int col = 0; col < values.size(); ++col) {
        auto *item = new QTableWidgetItem(values[col]);
        item->setTextAlignment(Qt::AlignCenter);
        item->setToolTip(values[col]);
        table->setItem(row, col, item);
    }
}

QString period(qint64 start, qint64 end)
{
    const auto from = DisplayText::businessTime(start);
    const auto to = DisplayText::businessTime(end);
    return from.toString("yyyy-MM-dd HH:mm") + " – "
        + to.toString(from.date() == to.date() ? "HH:mm" : "yyyy-MM-dd HH:mm");
}

QHash<qint64, QString> chargerCodes(const std::vector<ChargerCard> &cards)
{
    QHash<qint64, QString> codes;
    for (const auto &card : cards)
        codes.insert(card.charger.id, QString::fromStdString(card.charger.code));
    return codes;
}

QPushButton *primary(const QString &text)
{
    auto *button = new QPushButton(text);
    button->setObjectName("primary");
    return button;
}
}

ReservationPage::ReservationPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "时段预约", "按上海时间填写，可跨日预约");
    auto *form = panel(layout);
    auto *row = new QGridLayout;
    row->setHorizontalSpacing(12);
    row->setVerticalSpacing(7);
    form->addLayout(row);
    m_charger = selector("选择充电桩");
    m_charger->setObjectName("charger");
    m_charger->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_plate = field("请输入车牌号");
    m_plate->setObjectName("plate");
    m_start = new QDateTimeEdit;
    m_end = new QDateTimeEdit;
    m_start->setObjectName("startAt");
    m_end->setObjectName("endAt");
    for (auto *edit : {m_start, m_end}) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        edit->setTimeZone(QTimeZone("Asia/Shanghai"));
#else
        edit->setTimeSpec(Qt::UTC);
#endif
        edit->setCalendarPopup(true);
        edit->setDisplayFormat("yyyy-MM-dd HH:mm");
        connect(edit, &QDateTimeEdit::dateTimeChanged, this, [this] { m_edited = true; });
    }
    const QStringList fields{"充电桩", "车牌号码", "开始时间", "结束时间"};
    for (int i = 0; i < fields.size(); ++i) {
        row->addWidget(label(fields[i], "hint"), 0, i);
        row->setColumnStretch(i, i == 0 ? 5 : 4);
    }
    row->addWidget(m_charger, 1, 0);
    row->addWidget(m_plate, 1, 1);
    row->addWidget(m_start, 1, 2);
    row->addWidget(m_end, 1, 3);
    m_submit = primary("提交预约");
    row->addWidget(m_submit, 1, 4);
    connect(m_submit, &QPushButton::clicked, this, [this] {
        const auto minute = [](QDateTimeEdit *edit) {
            return QDateTime(edit->date(), edit->time(), QTimeZone("Asia/Shanghai")).toSecsSinceEpoch() / 60;
        };
        const auto start = minute(m_start), end = minute(m_end);
        if (m_charger->currentIndex() < 0)
            return emit validationFailed("请先选择充电桩。");
        if (m_plate->text().trimmed().isEmpty())
            return emit validationFailed("请输入车牌号码。");
        if (!m_start->dateTime().isValid() || !m_end->dateTime().isValid() || start < 0 || start >= end)
            return emit validationFailed("预约时段无效，请确保结束时间晚于开始时间。");
        emit reserveRequested(m_charger->currentData().toLongLong(), m_plate->text().trimmed(), start, end);
    });

    auto *list = panel(layout, 1);
    auto *heading = new QHBoxLayout;
    heading->addWidget(label("预约记录", "subtitle"));
    heading->addStretch();
    auto *refresh = new QPushButton("刷新记录");
    heading->addWidget(refresh);
    connect(refresh, &QPushButton::clicked, this, &ReservationPage::refreshRequested);
    list->addLayout(heading);
    m_table = orderTable({"预约号", "桩号", "车牌", "预约时段", "缓冲时间", "状态"}, "reservations");
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    list->addWidget(m_table, 1);
    auto *actions = new QHBoxLayout;
    m_hint = label({}, "hint");
    actions->addWidget(m_hint, 1);
    m_cancel = new QPushButton("取消预约");
    m_checkIn = primary("签到");
    actions->addWidget(m_cancel);
    actions->addWidget(m_checkIn);
    list->addLayout(actions);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        updateActions();
        emit selectionChanged(selectedId());
    });
    connect(m_cancel, &QPushButton::clicked, this, [this] { emit cancelRequested(selectedId()); });
    connect(m_checkIn, &QPushButton::clicked, this, [this] { emit checkInRequested(selectedId()); });
}

qint64 ReservationPage::selectedId() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    return rows.isEmpty() ? 0 : rows.first().data(Qt::UserRole).toLongLong();
}

void ReservationPage::showOrders(const std::vector<ChargerCard> &cards,
                                 const std::vector<t06::ReservationRecord> &orders,
                                 std::int64_t now, qint64 preferred, bool canCheckIn, bool canCancel)
{
    m_hasCheckIn = canCheckIn;
    m_hasCancel = canCancel;
    const auto charger = m_charger->currentData();
    m_charger->clear();
    const auto codes = chargerCodes(cards);
    for (const auto &card : cards) {
        const auto &c = card.charger;
        m_charger->addItem(codes.value(c.id) + "  ·  " + DisplayText::name(c.kind)
                           + "  ·  " + DisplayText::name(card.displayState()), qint64(c.id));
        m_charger->setItemData(m_charger->count() - 1, QString::fromStdString(c.siteName), Qt::ToolTipRole);
    }
    m_charger->setCurrentIndex(m_charger->findData(charger));
    m_submit->setEnabled(!cards.empty());
    if (!m_edited) {
        const QSignalBlocker blockStart(m_start), blockEnd(m_end);
        const auto setTime = [](QDateTimeEdit *edit, QDateTime time) {
            edit->setDate(time.date());
            edit->setTime(time.time());
        };
        setTime(m_start, DisplayText::businessTime(now));
        setTime(m_end, DisplayText::businessTime(now + 60));
    }
    const QSignalBlocker block(m_table);
    m_table->setRowCount(0);
    int selected = -1;
    for (const auto &r : orders) {
        appendRow(m_table, {QString("#%1").arg(r.id), codes.value(r.chargerId),
                  QString::fromStdString(r.plate), period(r.startAt, r.endAt),
                  QString("%1 分钟").arg(r.bufferMinutes), DisplayText::name(r.status)});
        const int row = m_table->rowCount() - 1;
        auto *key = m_table->item(row, 0);
        key->setData(Qt::UserRole, qint64(r.id));
        key->setData(Qt::UserRole + 1, int(r.status));
        if (r.id == preferred)
            selected = row;
    }
    if (selected >= 0)
        m_table->selectRow(selected);
    updateActions();
}

void ReservationPage::updateActions()
{
    using Status = t06::ReservationStatus;
    const auto rows = m_table->selectionModel()->selectedRows();
    const bool pending = !rows.isEmpty() && rows.first().data(Qt::UserRole + 1).toInt() == int(Status::Pending);
    m_checkIn->setEnabled(pending && m_hasCheckIn);
    m_cancel->setEnabled(pending && m_hasCancel);
    QString tip = m_table->rowCount() ? "选择待签到的预约后可操作。" : "暂无预约记录";
    if (!m_submit->isEnabled())
        tip = "暂无站点数据，请先检查连接。";
    else if (pending) {
        tip = "签到后请前往“计费明细”开始充电。";
        if (!m_hasCheckIn || !m_hasCancel) {
            QStringList missing;
            if (!m_hasCheckIn) missing << "签到";
            if (!m_hasCancel) missing << "取消";
            tip = "当前数据服务暂不支持" + missing.join("和") + "。";
        }
    } else if (!rows.isEmpty())
        tip = "仅待签到的预约可以签到或取消。";
    m_hint->setText(tip);
}

BillingPage::BillingPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "计费明细", "请先在时段预约页签到，再按预约时间开始充电");
    auto *form = panel(layout);
    auto *row = new QHBoxLayout;
    m_orders = selector("选择预约单");
    m_orders->setObjectName("billingOrder");
    m_orders->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    row->addWidget(m_orders, 1);
    auto *refresh = new QPushButton("刷新账单");
    row->addWidget(refresh);
    m_start = primary("开始充电");
    m_settle = new QPushButton("结束并结算");
    row->addWidget(m_start);
    row->addWidget(m_settle);
    form->addLayout(row);
    connect(refresh, &QPushButton::clicked, this, &BillingPage::refreshRequested);
    connect(m_orders, &QComboBox::currentIndexChanged, this, [this] { updateActions(); });
    connect(m_start, &QPushButton::clicked, this, [this] { emit startRequested(selectedId()); });
    connect(m_settle, &QPushButton::clicked, this, [this] { emit settleRequested(selectedId()); });

    auto *list = panel(layout, 1);
    auto *heading = new QHBoxLayout;
    heading->addWidget(label("分段用电", "subtitle"));
    heading->addStretch();
    m_energy = label({}, "energy");
    heading->addWidget(m_energy);
    list->addLayout(heading);
    m_slices = orderTable({"充电时段", "峰谷类型", "电量 (Wh)", "单价 (分/kWh)", "节假日倍率"}, "slices");
    m_slices->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_slices->setSelectionMode(QAbstractItemView::NoSelection);
    m_slices->setMinimumHeight(108);
    list->addWidget(m_slices, 1);
    m_hint = label({}, "billMessage");
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setWordWrap(true);
    list->addWidget(m_hint, 1);

    auto *amounts = new QHBoxLayout;
    const QStringList names{DisplayText::name(t06::FeeKind::EnergyBase),
                            DisplayText::name(t06::FeeKind::HolidayPremium),
                            DisplayText::name(t06::FeeKind::OvertimePenalty), "合计"};
    for (int i = 0; i < names.size(); ++i) {
        auto *column = new QVBoxLayout;
        column->addWidget(label(names[i], "hint"));
        m_amounts[i] = label("—", i == 3 ? "total" : "amount");
        column->addWidget(m_amounts[i]);
        amounts->addLayout(column, 1);
    }
    panel(layout)->addLayout(amounts);
}

void BillingPage::showOrders(const std::vector<ChargerCard> &cards,
                             const std::vector<t06::ReservationRecord> &orders,
                             qint64 preferred, bool canStart, bool canFinish, const t06::Bill *settled)
{
    m_hasStart = canStart;
    m_hasFinish = canFinish;
    const auto codes = chargerCodes(cards);
    const QSignalBlocker block(m_orders);
    m_orders->clear();
    for (const auto &r : orders) {
        const auto title = QString("#%1   %2   %3   ·   %4   ·   %5")
            .arg(r.id).arg(codes.value(r.chargerId), QString::fromStdString(r.plate),
                            period(r.startAt, r.endAt), DisplayText::name(r.status));
        m_orders->addItem(title, qint64(r.id));
        m_orders->setItemData(m_orders->count() - 1, int(r.status), Qt::UserRole + 1);
        m_orders->setItemData(m_orders->count() - 1, title, Qt::ToolTipRole);
    }
    m_orders->setCurrentIndex(m_orders->findData(preferred));
    updateActions(settled);
}

void BillingPage::selectOrder(qint64 id)
{
    m_orders->setCurrentIndex(m_orders->findData(id));
}

qint64 BillingPage::selectedId() const
{
    return m_orders->currentData().toLongLong();
}

void BillingPage::updateActions(const t06::Bill *settled)
{
    using Status = t06::ReservationStatus;
    const auto status = Status(m_orders->currentData(Qt::UserRole + 1).toInt());
    m_orders->setToolTip(m_orders->currentData(Qt::ToolTipRole).toString());
    m_start->setEnabled(selectedId() && status == Status::CheckedIn && m_hasStart);
    m_settle->setEnabled(selectedId() && status == Status::Charging && m_hasFinish);
    clearBill("尚无费用");
    if (!selectedId())
        m_hint->setText(m_orders->count() ? "请选择预约单查看费用" : "尚无费用，请先提交预约");
    else if (status == Status::Completed && settled)
        showBill(*settled);
    else if (status == Status::Completed)
        emit billRequested(selectedId());
    else if (status == Status::CheckedIn && !m_hasStart)
        m_hint->setText("尚无费用，当前数据服务暂不支持开始充电。");
    else if (status == Status::Charging && !m_hasFinish)
        m_hint->setText("尚无费用，当前数据服务暂不支持结算。");
}

void BillingPage::clearBill(const QString &message)
{
    m_slices->setRowCount(0);
    m_slices->hide();
    m_energy->clear();
    for (auto *amount : m_amounts)
        amount->setText("—");
    m_hint->setText(message);
    m_hint->show();
}

void BillingPage::showBill(const t06::Bill &bill)
{
    clearBill("账单费用行不完整或重复，请核对数据后刷新。");
    const t06::FeeLine *lines[3] = {};
    for (const auto &line : bill.feeLines) {
        const int index = int(line.kind);
        if (index < 0 || index >= 3 || lines[index])
            return;
        lines[index] = &line;
    }
    if (bill.feeLines.size() != 3)
        return;
    m_energy->setText(QString("总电量   %1 Wh").arg(bill.energyWh));
    for (const auto &s : bill.slices) {
        auto percent = QString("%1%").arg(s.holidayPercent);
        if (!s.holidayName.empty())
            percent += "  " + QString::fromStdString(s.holidayName);
        appendRow(m_slices, {period(s.startAt, s.endAt), QString::fromStdString(s.bandName),
                            QString::number(s.wh), QString::number(s.rateCentsPerKwh), percent});
    }
    m_hint->hide();
    m_slices->show();
    for (int i = 0; i < 3; ++i)
        m_amounts[i]->setText(DisplayText::yuan(lines[i]->amountCents));
    m_amounts[3]->setText(DisplayText::yuan(bill.totalCents));
}

WorkOrderPage::WorkOrderPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "故障工单", "优先处理队列中排名第一的工单");
    auto *form = panel(layout);
    form->addWidget(label("充电桩报障", "subtitle"));
    auto *row = formRow(form);
    row->addWidget(selector("选择充电桩"));
    row->addWidget(field("输入故障描述"), 1);
    row->addWidget(new QCheckBox("VIP"));
    row->addWidget(new QPushButton("提交报障"));
    auto *list = panel(layout, 1);
    list->addWidget(label("抢修队列", "subtitle"));
    emptyTable(list, {"工单号", "桩号", "报障时间", "故障描述", "优先级", "状态"},
               "等待接入工单数据");
    auto *actions = formRow(list);
    actions->addStretch();
    actions->addWidget(new QPushButton("完成首单抢修"));
}
