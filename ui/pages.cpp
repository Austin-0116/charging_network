#include "pages.h"
#include "displaytext.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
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

void stationPanel(QHBoxLayout *row, const QString &name, const QString &picture)
{
    auto *area = panel(row, 1);
    area->addWidget(label(name, "subtitle"));
    area->addStretch();
    auto *art = new QLabel;
    art->setPixmap(QPixmap(picture).scaledToWidth(326, Qt::SmoothTransformation));
    area->addWidget(art, 0, Qt::AlignCenter);
    area->addWidget(label("等待接入充电桩数据", "empty"), 0, Qt::AlignCenter);
    area->addStretch();
    area->addWidget(label("接入后显示桩号、功率、状态及当前与下一次预约", "hint"),
                    0, Qt::AlignCenter);
}
} // namespace

ChargerMapPage::ChargerMapPage(QWidget *parent) : QWidget(parent)
{
    auto *layout = pageLayout(this, "站点概览", "按站场类型查看充电桩");
    auto *legend = new QHBoxLayout;
    legend->setSpacing(16);
    legend->addWidget(label("桩状态", "hint"));
    // 样式名只负责着色，文字跟随 core 枚举。
    auto addState = [legend](t06::ChargerState state, const QString &style) {
        legend->addWidget(label("●  " + DisplayText::name(state), style));
    };
    addState(t06::ChargerState::Idle, "Idle");
    addState(t06::ChargerState::Reserved, "Reserved");
    addState(t06::ChargerState::Charging, "Charging");
    addState(t06::ChargerState::FaultMaintenance, "FaultMaintenance");
    legend->addStretch();
    layout->addLayout(legend);
    auto *stations = new QHBoxLayout;
    stations->setSpacing(18);
    stationPanel(stations, DisplayText::name(t06::SiteType::Highway), ":/highway.png");
    stationPanel(stations, DisplayText::name(t06::SiteType::Urban), ":/city.png");
    layout->addLayout(stations, 1);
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
