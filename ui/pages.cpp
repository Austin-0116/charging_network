#include "pages.h"
#include "displaytext.h"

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
    // D1 只给出列头。D2/D3 接到查询后改用 06-ModelViewLab 的 QTableView。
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

ReservationPage::ReservationPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "时段预约", "选定充电桩和时段后提交预约");
    auto *form = panel(layout);
    form->addWidget(label("新建预约", "subtitle"));
    auto *row = formRow(form);
    row->addWidget(selector("选择充电桩"));
    row->addWidget(field("车牌号码"), 1);
    row->addWidget(field("开始日期与时间"), 1);
    row->addWidget(field("结束日期与时间"), 1);
    row->addWidget(new QPushButton("提交预约"));
    auto *list = panel(layout, 1);
    list->addWidget(label("预约记录", "subtitle"));
    emptyTable(list, {"预约号", "桩号", "车牌", "预约时段", "缓冲时间", "状态", "操作"},
               "等待接入预约数据");
    auto *actions = formRow(list);
    actions->addWidget(new QLabel("选中待签到的预约后可操作"));
    actions->addStretch();
    actions->addWidget(new QPushButton("签到"));
    actions->addWidget(new QPushButton("取消预约"));
}

BillingPage::BillingPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "计费明细", "查看分段用电量与结算费用");
    auto *row = formRow(panel(layout));
    row->addWidget(selector("选择预约单"), 1);
    row->addWidget(new QPushButton("开始充电"));
    row->addWidget(new QPushButton("结束并结算"));
    auto *list = panel(layout, 1);
    list->addWidget(label("分段用电", "subtitle"));
    emptyTable(list, {"充电时段", "电量 (Wh)", "单价 (分/kWh)", "节假日倍率"},
               "尚未载入计费明细");
    auto *fees = panel(layout);
    auto *amounts = new QHBoxLayout;
    const QStringList names{DisplayText::name(t06::FeeKind::EnergyBase), DisplayText::name(t06::FeeKind::HolidayPremium),
                            DisplayText::name(t06::FeeKind::OvertimePenalty), "合计"};
    for (const QString &name : names)
        amounts->addWidget(label(name + "    —", "amount"), 1);
    fees->addLayout(amounts);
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
