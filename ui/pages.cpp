#include "pages.h"
#include "displaytext.h"

#include <QDateEdit>
#include <QIntValidator>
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

DateTimePicker::DateTimePicker(QWidget *parent) : QWidget(parent)
{
    auto *row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    m_date = new QDateEdit(this);
    m_date->setObjectName("date");
    m_date->setCalendarPopup(true);
    m_date->setDisplayFormat("yyyy-MM-dd");
    m_date->setMinimumWidth(132);
    m_hour = new QComboBox(this);
    m_hour->setObjectName("hour");
    m_hour->setEditable(true);
    m_hour->setInsertPolicy(QComboBox::NoInsert);
    m_hour->lineEdit()->setValidator(new QIntValidator(0, 23, this));
    m_hour->lineEdit()->setAlignment(Qt::AlignCenter);
    m_hour->setFixedWidth(60);
    m_hour->setToolTip("小时：下拉选择或输入 0–23");
    for (int hour = 0; hour < 24; ++hour)
        m_hour->addItem(QString("%1").arg(hour, 2, 10, QChar('0')));
    m_minute = new QComboBox(this);
    m_minute->setObjectName("minute");
    m_minute->setEditable(true);
    m_minute->setInsertPolicy(QComboBox::NoInsert);
    m_minute->lineEdit()->setValidator(new QIntValidator(0, 59, this));
    m_minute->lineEdit()->setAlignment(Qt::AlignCenter);
    m_minute->setFixedWidth(60);
    m_minute->setToolTip("分钟：下拉选择或输入 0–59");
    for (int minute = 0; minute < 60; ++minute)
        m_minute->addItem(QString("%1").arg(minute, 2, 10, QChar('0')));
    row->addWidget(m_date, 1);
    row->addWidget(m_hour);
    row->addWidget(new QLabel(":", this));
    row->addWidget(m_minute);

    connect(m_date, &QDateEdit::dateChanged, this, [this](const QDate &) { emit dateTimeChanged(); });
    connect(m_hour, &QComboBox::currentTextChanged, this, [this](const QString &) { emit dateTimeChanged(); });
    connect(m_minute, &QComboBox::currentTextChanged, this, [this](const QString &) { emit dateTimeChanged(); });
    setDateTime(QDateTime::currentDateTime());
}

QDateTime DateTimePicker::dateTime() const
{
    bool hourOk = false;
    bool minuteOk = false;
    const int hour = m_hour->currentText().trimmed().toInt(&hourOk);
    const int minute = m_minute->currentText().trimmed().toInt(&minuteOk);
    if (!m_date->date().isValid() || !hourOk || !minuteOk || hour < 0 || hour > 23
        || minute < 0 || minute > 59) {
        return {};
    }
    return QDateTime(m_date->date(), QTime(hour, minute), QTimeZone("Asia/Shanghai"));
}

void DateTimePicker::setDateTime(const QDateTime &value)
{
    const QDateTime local = value.toTimeZone(QTimeZone("Asia/Shanghai"));
    if (!local.isValid()) return;
    const QDateTime before = dateTime();
    {
        const QSignalBlocker dateBlock(m_date), hourBlock(m_hour), minuteBlock(m_minute);
        m_date->setDate(local.date());
        m_hour->setCurrentText(QString("%1").arg(local.time().hour(), 2, 10, QChar('0')));
        m_minute->setCurrentText(QString("%1").arg(local.time().minute(), 2, 10, QChar('0')));
    }
    if (before != dateTime()) emit dateTimeChanged();
}

void DateTimePicker::setTime(const QTime &value)
{
    if (!value.isValid()) return;
    const QDate date = m_date->date().isValid() ? m_date->date() : QDate::currentDate();
    setDateTime(QDateTime(date, QTime(value.hour(), value.minute()), QTimeZone("Asia/Shanghai")));
}

void DateTimePicker::setDate(const QDate &value)
{
    if (!value.isValid()) return;
    const QDateTime current = dateTime();
    const QTime time = current.isValid() ? current.time() : QTime();
    setDateTime(QDateTime(value, QTime(time.hour(), time.minute()), QTimeZone("Asia/Shanghai")));
}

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
    m_plate = field("后 5–6 位");
    m_plate->setObjectName("plate");
    m_plate->setMinimumWidth(86);
    m_plate->setToolTip("车牌号码后 5–6 位，例如 12345");
    m_plateProvince = new QComboBox;
    m_plateProvince->setObjectName("plateProvince");
    m_plateProvince->setToolTip("选择省份简称，例如 京、沪、粤");
    const QStringList provinces{
        QStringLiteral("京"), QStringLiteral("津"), QStringLiteral("沪"), QStringLiteral("渝"),
        QStringLiteral("冀"), QStringLiteral("豫"), QStringLiteral("云"), QStringLiteral("辽"),
        QStringLiteral("黑"), QStringLiteral("湘"), QStringLiteral("皖"), QStringLiteral("鲁"),
        QStringLiteral("新"), QStringLiteral("苏"), QStringLiteral("浙"), QStringLiteral("赣"),
        QStringLiteral("鄂"), QStringLiteral("桂"), QStringLiteral("甘"), QStringLiteral("晋"),
        QStringLiteral("蒙"), QStringLiteral("陕"), QStringLiteral("吉"), QStringLiteral("闽"),
        QStringLiteral("贵"), QStringLiteral("粤"), QStringLiteral("青"), QStringLiteral("藏"),
        QStringLiteral("川"), QStringLiteral("宁"), QStringLiteral("琼")};
    for (const QString &province : provinces) m_plateProvince->addItem(province);
    m_plateProvince->setFixedWidth(60);
    m_plateCity = new QComboBox;
    m_plateCity->setObjectName("plateCity");
    m_plateCity->setEditable(true);
    m_plateCity->setInsertPolicy(QComboBox::NoInsert);
    m_plateCity->lineEdit()->setMaxLength(1);
    m_plateCity->setToolTip("发牌机关字母（如 A），也可直接输入");
    for (const QChar letter : QStringLiteral("ABCDEFGHJKLMNPQRSTUVWXYZ"))
        m_plateCity->addItem(QString(letter));
    m_plateCity->setFixedWidth(54);
    auto *plateEditor = new QWidget;
    auto *plateRow = new QHBoxLayout(plateEditor);
    plateRow->setContentsMargins(0, 0, 0, 0);
    plateRow->setSpacing(4);
    plateRow->addWidget(m_plateProvince);
    plateRow->addWidget(m_plateCity);
    plateRow->addWidget(m_plate, 1);
    m_start = new DateTimePicker;
    m_end = new DateTimePicker;
    m_start->setObjectName("startAt");
    m_end->setObjectName("endAt");
    m_start->setToolTip("选择日期，再从下拉框选择小时和分钟；也可直接输入");
    m_end->setToolTip("选择日期，再从下拉框选择小时和分钟；也可直接输入");
    for (auto *edit : {m_start, m_end}) {
        connect(edit, &DateTimePicker::dateTimeChanged, this, [this] { m_edited = true; });
    }
    const QStringList fields{"充电桩", "车牌号码", "开始时间", "结束时间"};
    for (int i = 0; i < fields.size(); ++i) {
        row->addWidget(label(fields[i], "hint"), 0, i);
        row->setColumnStretch(i, i == 0 ? 5 : 4);
    }
    row->addWidget(m_charger, 1, 0);
    row->addWidget(plateEditor, 1, 1);
    row->addWidget(m_start, 1, 2);
    row->addWidget(m_end, 1, 3);
    m_submit = primary("提交预约");
    row->addWidget(m_submit, 1, 4);
    connect(m_submit, &QPushButton::clicked, this, [this] {
        if (m_charger->currentIndex() < 0)
            return emit validationFailed("请先选择充电桩。");
        const QString suffix = m_plate->text().trimmed().toUpper();
        const QString province = m_plateProvince->currentText().trimmed();
        const QString city = m_plateCity->currentText().trimmed().toUpper();
        if (province.isEmpty() || city.isEmpty())
            return emit validationFailed("请选择省份简称并填写发牌机关字母（如 京A）。");
        if (suffix.isEmpty())
            return emit validationFailed("请输入车牌号码后几位。");
        const QString plate = province + city + suffix;
        if (plate.toUcs4().size() > 16)
            return emit validationFailed("车牌号码不能超过 16 个字符。");
        const QDateTime startDateTime = m_start->dateTime();
        const QDateTime endDateTime = m_end->dateTime();
        if (!startDateTime.isValid() || !endDateTime.isValid())
            return emit validationFailed("请选择有效的开始和结束时间（小时 0–23，分钟 0–59）。");
        const qint64 start = startDateTime.toSecsSinceEpoch() / 60;
        const qint64 end = endDateTime.toSecsSinceEpoch() / 60;
        if (start < 0 || start >= end)
            return emit validationFailed("预约时段无效，请确保结束时间晚于开始时间。");
        emit reserveRequested(m_charger->currentData().toLongLong(), plate, start, end);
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
                                 std::int64_t now, qint64 preferred)
{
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
        m_start->setDateTime(DisplayText::businessTime(now));
        m_end->setDateTime(DisplayText::businessTime(now + 60));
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
    std::optional<Status> status;
    if (!rows.isEmpty())
        status = Status(rows.first().data(Qt::UserRole + 1).toInt());
    const bool pending = status == Status::Pending;
    m_checkIn->setEnabled(pending);
    m_cancel->setEnabled(pending);
    QString tip = m_table->rowCount() ? "选择待签到的预约后可操作。" : "暂无预约记录";
    if (!m_submit->isEnabled())
        tip = "暂无站点数据，请先检查连接。";
    else if (pending)
        tip = "签到后不可取消，请确认车牌和预约时段。";
    else if (status == Status::CheckedIn)
        tip = "已签到，无法取消。请到“计费明细”开始充电。";
    else if (status == Status::Charging)
        tip = "正在充电，请到“计费明细”结束并结算。";
    else if (status == Status::Completed)
        tip = "已结算，请到“计费明细”查看账单。";
    else if (!rows.isEmpty())
        tip = "该预约已关闭。";
    m_hint->setText(tip);
}

BillingPage::BillingPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "计费明细", "选择预约单查看充电状态与分段费用");
    auto *form = panel(layout);
    auto *row = new QHBoxLayout;
    m_orders = selector("选择预约单");
    m_orders->setObjectName("billingOrder");
    m_orders->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    row->addWidget(m_orders, 1);
    auto *refresh = new QPushButton("刷新账单");
    row->addWidget(refresh);
    m_start = primary("开始充电");
    m_settle = primary("结束并结算");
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
                             qint64 preferred, const t06::Bill *settled)
{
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
    m_start->setEnabled(selectedId() && status == Status::CheckedIn);
    m_settle->setEnabled(selectedId() && status == Status::Charging);
    clearBill("尚无费用");
    if (!selectedId())
        m_hint->setText(m_orders->count() ? "请选择预约单查看费用" : "尚无费用，请先提交预约");
    else if (status == Status::Completed && settled)
        showBill(*settled);
    else if (status == Status::Completed)
        emit billRequested(selectedId());
    else if (status == Status::Pending)
        m_hint->setText("尚无费用，请先到“时段预约”签到。");
    else if (status == Status::CheckedIn)
        m_hint->setText("尚无费用，请在预约时段内开始充电。");
    else if (status == Status::Charging)
        m_hint->setText("充电中，尚无费用。结束并结算后可查看明细。");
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
