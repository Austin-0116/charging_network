#pragma once

#include <optional>
#include <string>

// ============================================================
// 错误契约与 Result<T>
//
// 依据：
// - T06-充电网6天设计书.md §4.2 / §4.3（Result<T>/错误码、纯规则函数放 core）
// - T06-充电网10天从零学习与实施方案.md §6.1（ActionError / Result<T> 示意）
// - Learning/TestFilesQt/10-LayeredTaskLab/core/tasktypes.h（#pragma once + 中文契约注释风格）
//
// 约定：
// 1. core 只返回业务错误码与中文说明，不抛 SQL 或 Qt 异常给上层；
//    唯一会抛异常的是值对象不变量被破坏（如 Money 负数、溢出），调用方应先校验。
// 2. 失败时 Result<T>::value 为空，error != None，message 可直接用于 C 的中文提示；
//    冲突错误携带 conflictReservationId，便于预约页提示“与第 N 单冲突”。
// 3. 本头文件不依赖 Qt，纯 C++17 标准库。
// ============================================================

namespace t06 {

enum class ErrorCode {
    None = 0,
    InvalidInput,              // 参数非法（负时间、start>=end、负金额、配置错误等）
    ChargerNotFound,           // 桩不存在
    ReservationNotFound,       // 预约不存在
    WorkOrderNotFound,         // 工单不存在
    Conflict,                  // 同桩时间区间冲突（带冲突预约 id）
    IllegalChargerState,       // 充电桩状态机拒绝
    IllegalReservationState,   // 预约状态机拒绝
    IllegalWorkOrderState,     // 工单已完成，不能重复抢修
    OutsideCheckInWindow,      // 不在签到窗内
    OutsideChargingWindow,     // 不在允许开始充电的时间窗内
    NotTopOfHeap,              // 不是当前最大堆堆顶，不能完成抢修
    DuplicateFault,            // 同桩已有未完成工单，拒绝重复报障
    Overflow,                  // 整数运算溢出，不静默吞掉
    DatabaseFailure            // 由 data 层映射数据库错误，core 不产生
};

// 面向 C 的中文错误文案；不直接暴露英文枚举。
const char *errorMessage(ErrorCode code);

// 无返回值的校验结果（用于纯规则判定）。
struct Error {
    ErrorCode error = ErrorCode::None;
    std::string message;

    bool ok() const { return error == ErrorCode::None; }
    static Error success() { return Error{}; }
    static Error fail(ErrorCode c, std::string msg = {}) {
        return Error{c, msg.empty() ? std::string(errorMessage(c)) : std::move(msg)};
    }
};

// 带值的结果；语义对齐 10 天方案 §6.1 的 Result<T>。
template <typename T>
struct Result {
    std::optional<T> value;
    ErrorCode error = ErrorCode::None;
    std::string message;
    std::optional<std::int64_t> conflictReservationId;  // 仅 Conflict 时填充

    bool ok() const { return error == ErrorCode::None && value.has_value(); }

    const T &operator*() const & { return *value; }
    T &operator*() & { return *value; }
    const T *operator->() const { return &(*value); }

    static Result<T> success(T v) {
        Result<T> r;
        r.value = std::move(v);
        return r;
    }

    static Result<T> failure(ErrorCode c, std::string msg = {}) {
        Result<T> r;
        r.error = c;
        r.message = msg.empty() ? std::string(errorMessage(c)) : std::move(msg);
        return r;
    }

    static Result<T> conflict(std::int64_t reservationId, std::string msg = {}) {
        Result<T> r = failure(ErrorCode::Conflict,
                              msg.empty() ? std::string(errorMessage(ErrorCode::Conflict)) : std::move(msg));
        r.conflictReservationId = reservationId;
        return r;
    }
};

// void 特化：适合状态迁移、配置校验等只返回“成功/失败”的纯函数。
template <>
struct Result<void> {
    ErrorCode error = ErrorCode::None;
    std::string message;
    std::optional<std::int64_t> conflictReservationId;

    bool ok() const { return error == ErrorCode::None; }

    static Result<void> success() { return Result<void>{}; }
    static Result<void> failure(ErrorCode c, std::string msg = {}) {
        Result<void> r;
        r.error = c;
        r.message = msg.empty() ? std::string(errorMessage(c)) : std::move(msg);
        return r;
    }
    static Result<void> conflict(std::int64_t reservationId, std::string msg = {}) {
        Result<void> r = failure(ErrorCode::Conflict,
                                 msg.empty() ? std::string(errorMessage(ErrorCode::Conflict)) : std::move(msg));
        r.conflictReservationId = reservationId;
        return r;
    }
};

// 整数安全运算：用于金额分子、电量与时间的溢出保护，失败交由调用方返回 Overflow。
bool checkedAdd(std::int64_t a, std::int64_t b, std::int64_t &out);
bool checkedMul(std::int64_t a, std::int64_t b, std::int64_t &out);

}  // namespace t06
