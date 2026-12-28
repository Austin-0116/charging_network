#include "core/types.h"

#include <cstdint>
#include <limits>

namespace t06 {

const char *errorMessage(ErrorCode code) {
    switch (code) {
        case ErrorCode::None: return "成功";
        case ErrorCode::InvalidInput: return "输入参数不合法";
        case ErrorCode::ChargerNotFound: return "充电桩不存在";
        case ErrorCode::ReservationNotFound: return "预约单不存在";
        case ErrorCode::WorkOrderNotFound: return "抢修工单不存在";
        case ErrorCode::Conflict: return "与同桩已有预约时段冲突，请调整时间";
        case ErrorCode::IllegalChargerState: return "充电桩当前状态不允许此操作";
        case ErrorCode::IllegalReservationState: return "预约单当前状态不允许此操作";
        case ErrorCode::IllegalWorkOrderState: return "抢修工单当前状态不允许此操作";
        case ErrorCode::OutsideCheckInWindow: return "不在允许签到时间窗内";
        case ErrorCode::OutsideChargingWindow: return "不在允许开始充电的时间窗内";
        case ErrorCode::NotTopOfHeap: return "该工单不是当前最高优先级，不能完成抢修";
        case ErrorCode::DuplicateFault: return "该桩已有未完成工单，不能重复报障";
        case ErrorCode::Overflow: return "数值超出整数范围，已拒绝计算";
        case ErrorCode::DatabaseFailure: return "数据库操作失败";
    }
    return "未知错误";
}

bool checkedAdd(std::int64_t a, std::int64_t b, std::int64_t &out) {
    const std::int64_t maxVal = std::numeric_limits<std::int64_t>::max();
    const std::int64_t minVal = std::numeric_limits<std::int64_t>::min();
    if ((b > 0 && a > maxVal - b) || (b < 0 && a < minVal - b)) {
        return false;
    }
    out = a + b;
    return true;
}

bool checkedMul(std::int64_t a, std::int64_t b, std::int64_t &out) {
    if (a == 0 || b == 0) {
        out = 0;
        return true;
    }
    // 用无符号幅值判断，避开 INT64_MIN 取负溢出。
    const std::uint64_t maxPos = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    const bool negative = (a < 0) != (b < 0);
    const std::uint64_t limit = negative ? (maxPos + 1) : maxPos;
    const std::uint64_t ua = a < 0 ? static_cast<std::uint64_t>(-(a + 1)) + 1
                                   : static_cast<std::uint64_t>(a);
    const std::uint64_t ub = b < 0 ? static_cast<std::uint64_t>(-(b + 1)) + 1
                                   : static_cast<std::uint64_t>(b);
    if (ua > limit / ub) {
        return false;
    }
    const std::uint64_t product = ua * ub;
    if (negative) {
        if (product == maxPos + 1) {
            out = std::numeric_limits<std::int64_t>::min();
        } else {
            out = -static_cast<std::int64_t>(product);
        }
    } else {
        if (product > maxPos) return false;
        out = static_cast<std::int64_t>(product);
    }
    return true;
}

const char *displayName(ChargerKind kind) {
    switch (kind) {
        case ChargerKind::Fast: return "快充";
        case ChargerKind::Slow: return "慢充";
    }
    return "未知";
}

const char *displayName(SiteType siteType) {
    switch (siteType) {
        case SiteType::Highway: return "高速服务区";
        case SiteType::Urban: return "城区";
    }
    return "未知";
}

const char *displayName(ChargerState state) {
    switch (state) {
        case ChargerState::Idle: return "空闲";
        case ChargerState::Reserved: return "已预约";
        case ChargerState::Charging: return "充电中";
        case ChargerState::FaultMaintenance: return "故障维修";
    }
    return "未知状态";
}

const char *displayName(ReservationStatus status) {
    switch (status) {
        case ReservationStatus::Pending: return "待签到";
        case ReservationStatus::CheckedIn: return "已签到待充";
        case ReservationStatus::Charging: return "充电中";
        case ReservationStatus::Completed: return "已完成并结算";
        case ReservationStatus::Cancelled: return "已取消";
        case ReservationStatus::Expired: return "已过期";
    }
    return "未知状态";
}

const char *displayName(CloseReason reason) {
    switch (reason) {
        case CloseReason::UserFinish: return "正常结束";
        case CloseReason::FaultFinish: return "故障停充结算";
        case CloseReason::UserCancel: return "用户取消";
        case CloseReason::FaultCancel: return "报障取消";
        case CloseReason::Expired: return "过期回收";
    }
    return "未知原因";
}

const char *displayName(FeeKind kind) {
    switch (kind) {
        case FeeKind::EnergyBase: return "基础能源费";
        case FeeKind::HolidayPremium: return "节假日加价";
        case FeeKind::OvertimePenalty: return "超时罚款";
    }
    return "未知费用";
}

const char *displayName(WorkOrderStatus status) {
    switch (status) {
        case WorkOrderStatus::Open: return "待抢修";
        case WorkOrderStatus::Done: return "已完成";
    }
    return "未知状态";
}

}  // namespace t06
