#include "displaytext.h"
#include <QHash>

namespace DisplayText {
QString charger(const QString &key)
{
    static const QHash<QString, QString> labels{
        {"Idle", "空闲"}, {"Reserved", "已预约"}, {"Charging", "充电中"},
        {"FaultMaintenance", "故障维修"}
    };
    return labels.value(key, "未知桩状态");
}

QString reservation(const QString &key)
{
    static const QHash<QString, QString> labels{
        {"Pending", "待签到"}, {"CheckedIn", "已签到待充"}, {"Charging", "充电中"},
        {"Completed", "已完成并结算"}, {"Cancelled", "已取消"}, {"Expired", "已过期"}
    };
    return labels.value(key, "未知预约状态");
}

QString fee(const QString &key)
{
    static const QHash<QString, QString> labels{
        {"EnergyBase", "基础能源费"}, {"HolidayPremium", "节假日加价"},
        {"OvertimePenalty", "超时罚款"}
    };
    return labels.value(key, "未知费用类型");
}

QString closeReason(const QString &key)
{
    static const QHash<QString, QString> labels{
        {"UserFinish", "正常结束"}, {"FaultFinish", "故障停充结算"},
        {"UserCancel", "用户取消"}, {"FaultCancel", "故障取消"}, {"Expired", "预约过期"}
    };
    return labels.value(key, "未知关闭原因");
}

QString workOrder(const QString &key)
{
    static const QHash<QString, QString> labels{{"Open", "待抢修"}, {"Done", "已完成"}};
    return labels.value(key, "未知工单状态");
}

// 对照 A 的 src/core/src/types.cpp 中 errorMessage，界面只补充冲突单号和操作上下文。
QString error(const QString &code, qint64 conflictId)
{
    static const QHash<QString, QString> messages{
        {"None", "成功"}, {"InvalidInput", "输入参数不合法"},
        {"ChargerNotFound", "充电桩不存在"}, {"ReservationNotFound", "预约单不存在"},
        {"WorkOrderNotFound", "抢修工单不存在"},
        {"Conflict", "与同桩已有预约时段冲突，请调整时间"},
        {"IllegalChargerState", "充电桩当前状态不允许此操作"},
        {"IllegalReservationState", "预约单当前状态不允许此操作"},
        {"IllegalWorkOrderState", "抢修工单当前状态不允许此操作"},
        {"OutsideCheckInWindow", "不在允许签到时间窗内"},
        {"OutsideChargingWindow", "不在允许开始充电的时间窗内"},
        {"NotTopOfHeap", "该工单不是当前最高优先级，不能完成抢修"},
        {"DuplicateFault", "该桩已有未完成工单，不能重复报障"},
        {"Overflow", "数值超出整数范围，已拒绝计算"},
        {"DatabaseFailure", "数据库操作失败"}
    };
    if (code == "Conflict" && conflictId > 0)
        return QString("与同桩预约单 %1 的时段冲突，请调整时间").arg(conflictId);
    return messages.value(code, "操作失败，请检查服务状态");
}
}
