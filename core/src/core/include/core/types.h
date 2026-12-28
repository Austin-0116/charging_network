#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/errors.h"

// ============================================================
// charging_core 公共值类型与领域记录
//
// 依据：
// - T06-充电网6天设计书.md §3 / §4.2 / §5.1 / §5.4
// - T06-充电网10天从零学习与实施方案.md §2.1 / §2.4 / §4.4 / §4.8 / §6.1
// - Learning/TestFilesQt/10-LayeredTaskLab/core/tasktypes.h（纯值类型 + 中文注释）
//
// 时间口径：全部为 int64_t epoch 分钟，区间左闭右开 [startAt, endAt)，startAt < endAt。
// 金额口径：Money 内部只有 int64_t cents（分），禁止用 double 表示金额。
// 本头文件不依赖 Qt，配置由 data 适配层从 JSON 解析后注入。
// ============================================================

namespace t06 {

// -------------------- 值对象 --------------------

// 金额值对象：单位分；非负，不提供 setter；运算做溢出检查。
// 写法参考 10 天方案 §4.4 的 Money（fen_ 私有 + explicit 构造 + const 访问器）。
class Money {
public:
    explicit Money(std::int64_t cents = 0) : cents_(cents) {
        if (cents_ < 0) {
            throw std::invalid_argument("Money must be non-negative");
        }
    }

    static Money fromCents(std::int64_t cents) { return Money(cents); }

    std::int64_t cents() const { return cents_; }

    Money operator+(const Money &other) const {
        std::int64_t out = 0;
        if (!checkedAdd(cents_, other.cents_, out)) {
            throw std::overflow_error("Money addition overflow");
        }
        return Money(out);
    }

    Money operator-(const Money &other) const {
        if (other.cents_ > cents_) {
            throw std::invalid_argument("Money subtraction would be negative");
        }
        return Money(cents_ - other.cents_);
    }

    bool operator==(const Money &other) const { return cents_ == other.cents_; }
    bool operator!=(const Money &other) const { return cents_ != other.cents_; }
    bool operator<(const Money &other) const { return cents_ < other.cents_; }
    bool operator<=(const Money &other) const { return cents_ <= other.cents_; }
    bool operator>(const Money &other) const { return cents_ > other.cents_; }
    bool operator>=(const Money &other) const { return cents_ >= other.cents_; }

private:
    std::int64_t cents_;
};

// 时间区间：左闭右开 [startAt, endAt)，跨天合法。
// 契约校验只保证时间递增；记录字段可直接聚合初始化，需要校验时用 create()。
struct TimeRange {
    std::int64_t startAt = 0;
    std::int64_t endAt = 0;

    static Result<TimeRange> create(std::int64_t startAt, std::int64_t endAt) {
        if (startAt < 0 || startAt >= endAt) {
            return Result<TimeRange>::failure(ErrorCode::InvalidInput,
                                              "时间区间必须满足 0 <= startAt < endAt");
        }
        return Result<TimeRange>::success(TimeRange{startAt, endAt});
    }

    bool valid() const { return startAt >= 0 && startAt < endAt; }
    std::int64_t minutes() const { return valid() ? (endAt - startAt) : 0; }
};

// -------------------- 枚举（两套状态分开，不混用） --------------------

enum class ChargerKind { Fast, Slow };
enum class SiteType { Highway, Urban };

// 充电桩四态：Idle / Reserved / Charging / FaultMaintenance
enum class ChargerState { Idle, Reserved, Charging, FaultMaintenance };

// 预约六态：Pending / CheckedIn / Charging / Completed / Cancelled / Expired
enum class ReservationStatus {
    Pending,
    CheckedIn,
    Charging,
    Completed,
    Cancelled,
    Expired
};

// 关闭原因：UserFinish / FaultFinish / UserCancel / FaultCancel / Expired
enum class CloseReason { UserFinish, FaultFinish, UserCancel, FaultCancel, Expired };

// 费用行固定三类：EnergyBase / HolidayPremium / OvertimePenalty
enum class FeeKind { EnergyBase, HolidayPremium, OvertimePenalty };

enum class WorkOrderStatus { Open, Done };

// -------------------- 配置值对象（对应 config/tariff.json） --------------------

// 峰谷时段：本地当天第几分钟，[startMinuteOfDay, endMinuteOfDay)，end=1440 表示当天 24:00。
struct TariffBand {
    int startMinuteOfDay = 0;
    int endMinuteOfDay = 1440;
    int rateCentsPerKwh = 0;
    std::string name;
};

// 节假日规则：日期 YYYY-MM-DD，倍率百分比 >= 100（普通日 100，示例 120）。
struct HolidayRule {
    std::string date;
    int percent = 100;
    std::string name;
};

// 所有可调参数只来自配置；默认值为设计书 §3.4 的假设，须由测试锁定。
struct TariffConfig {
    std::vector<TariffBand> bands;
    std::vector<HolidayRule> holidays;
    int checkInLeadMinutes = 15;
    int defaultBufferMinutes = 10;
    int graceMinutes = 10;
    int overtimeCentsPerMinute = 5;
    int highwayPriorityWeight = 10;
    int vipPriorityWeight = 20;
};

// -------------------- 业务记录（对应四张表，供 data 层映射） --------------------

// charger 表；ratedPowerW 来自桩记录，不按快/慢充写死瓦数。
struct ChargerRecord {
    std::int64_t id = 0;
    std::string code;
    std::string siteName;
    SiteType siteType = SiteType::Urban;
    ChargerKind kind = ChargerKind::Fast;
    int ratedPowerW = 0;
    ChargerState state = ChargerState::Idle;
};

// reservation 表（预约与充电单合一）。
struct ReservationRecord {
    std::int64_t id = 0;
    std::int64_t chargerId = 0;
    std::string plate;
    std::int64_t startAt = 0;
    std::int64_t endAt = 0;
    int bufferMinutes = 0;  // 创建时快照，不随后续配置变化
    ReservationStatus status = ReservationStatus::Pending;
    std::int64_t createdAt = 0;
    std::optional<std::int64_t> checkedInAt;
    std::optional<std::int64_t> chargingStartedAt;
    std::optional<std::int64_t> closedAt;
    std::optional<CloseReason> closeReason;
    std::optional<std::int64_t> energyWh;
    std::optional<Money> energyCents;
    std::optional<Money> penaltyCents;
    std::optional<Money> totalCents;
    std::string energySnapshotJson;
};

// work_order 表；priority 在报障时按配置计算并快照，配置变更不重写已入堆工单。
struct WorkOrder {
    std::int64_t id = 0;
    std::int64_t chargerId = 0;
    std::int64_t reportedAt = 0;
    int priority = 0;
    bool vipFlag = false;
    std::string reason;
    WorkOrderStatus status = WorkOrderStatus::Open;
    std::optional<std::int64_t> completedAt;
};

// -------------------- 冲突 / 切片 / 账单 --------------------

// 同桩活跃预约的占用区间：[startAt, endAt + bufferMinutes)
struct Interval {
    std::int64_t reservationId = 0;
    std::int64_t startAt = 0;
    std::int64_t endAt = 0;
    int bufferMinutes = 0;

    // 占用截止时刻；endAt + bufferMinutes 溢出时饱和到 INT64_MAX（不产生未定义行为）。
    // 正常预约记录由 validateReservationRecord 提前以 Overflow 拒绝，不走到饱和分支。
    std::int64_t occupiedUntil() const {
        std::int64_t out = 0;
        if (!checkedAdd(endAt, bufferMinutes, out)) {
            return std::numeric_limits<std::int64_t>::max();
        }
        return out;
    }
};

struct ConflictResult {
    bool conflict = false;
    std::optional<std::int64_t> conflictReservationId;
};

// 用电切片：起止、整数 Wh、单价快照、节假日倍率与名称快照。
struct EnergySlice {
    std::int64_t startAt = 0;
    std::int64_t endAt = 0;
    std::int64_t wh = 0;
    int rateCentsPerKwh = 0;
    int holidayPercent = 100;
    std::string holidayName;
    std::string bandName;
};

// 能源费计算结果（分）；整单只舍入一次。
struct EnergyCharge {
    std::int64_t totalWh = 0;
    Money energyBaseCents{0};      // 全部 percent=100 同式算得
    Money energyCents{0};          // 最终能源费
    Money holidayPremiumCents{0};  // 最终 - 基础，吸收整单一次舍入差额
};

// 超时罚款计算结果；故障中止时超时分钟和罚款均为 0。
struct PenaltyResult {
    std::int64_t overtimeMinutes = 0;
    Money penaltyCents{0};
};

// 固定三类费用行；line_no 为 1/2/3，不适用时金额写 0，不省略行。
struct FeeLine {
    int lineNo = 0;
    FeeKind kind = FeeKind::EnergyBase;
    std::string description;
    Money amountCents{0};
};

// 结算账单：三行 fee_line 之和必须等于 totalCents。
struct Bill {
    std::int64_t energyWh = 0;
    Money energyCents{0};
    Money penaltyCents{0};
    Money totalCents{0};
    std::vector<EnergySlice> slices;
    std::vector<FeeLine> feeLines;
};

// 最大堆比较器：priority DESC, reportedAt ASC, id ASC。
// priority_queue 的 Compare 语义是“a 比 b 更不优先时返回 true”，
// 写法参考 10 天方案 §4.9 的 LowerPriority。
struct WorkOrderHigherPriority {
    bool operator()(const WorkOrder &a, const WorkOrder &b) const {
        if (a.priority != b.priority) return a.priority < b.priority;
        if (a.reportedAt != b.reportedAt) return a.reportedAt > b.reportedAt;
        return a.id > b.id;
    }
};

using WorkOrderMaxHeap =
    std::priority_queue<WorkOrder, std::vector<WorkOrder>, WorkOrderHigherPriority>;

// -------------------- 中文显示映射（供 C 统一使用，颜色只作辅助） --------------------

const char *displayName(ChargerKind kind);
const char *displayName(SiteType siteType);
const char *displayName(ChargerState state);
const char *displayName(ReservationStatus status);
const char *displayName(CloseReason reason);
const char *displayName(FeeKind kind);
const char *displayName(WorkOrderStatus status);

}  // namespace t06
