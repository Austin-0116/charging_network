#include "test_support.h"

#include <vector>

#include "core/core.h"

namespace t06 {
namespace test {

namespace {

WorkOrder makeOrder(std::int64_t id, int priority, std::int64_t reportedAt,
                    WorkOrderStatus status = WorkOrderStatus::Open) {
    WorkOrder o;
    o.id = id;
    o.chargerId = id;
    o.reportedAt = reportedAt;
    o.priority = priority;
    o.status = status;
    o.reason = "设备异常";
    return o;
}

}  // namespace

void runWorkOrderTests() {
    runner().section("工单优先级计算（报障时快照）");
    TariffConfig config;
    config.highwayPriorityWeight = 10;
    config.vipPriorityWeight = 20;
    CHECK_EQ(computeWorkOrderPriority(SiteType::Urban, false, config), 0);
    CHECK_EQ(computeWorkOrderPriority(SiteType::Urban, true, config), 20);
    CHECK_EQ(computeWorkOrderPriority(SiteType::Highway, false, config), 10);
    CHECK_EQ(computeWorkOrderPriority(SiteType::Highway, true, config), 30);

    runner().section("最大堆完整排序：priority DESC, reportedAt ASC, id ASC");
    WorkOrderMaxHeap heap;
    heap.push(makeOrder(1, 10, 200));
    heap.push(makeOrder(2, 50, 300));
    heap.push(makeOrder(3, 50, 100));
    heap.push(makeOrder(4, 50, 100));  // 同分同刻，id 小者先
    heap.push(makeOrder(5, 0, 50));

    CHECK_EQ(heap.top().id, 3);
    heap.pop();
    CHECK_EQ(heap.top().id, 4);
    heap.pop();
    CHECK_EQ(heap.top().id, 2);
    heap.pop();
    CHECK_EQ(heap.top().id, 1);
    heap.pop();
    CHECK_EQ(heap.top().id, 5);
    heap.pop();
    CHECK(heap.empty());

    runner().section("只允许完成堆顶、重建顺序一致");
    const std::vector<WorkOrder> openOrders{
        makeOrder(1, 10, 200),
        makeOrder(2, 50, 300),
        makeOrder(3, 50, 100),
        makeOrder(4, 50, 100, WorkOrderStatus::Done)  // Done 不入堆
    };
    const std::vector<std::int64_t> ids = orderedWorkOrderIds(openOrders);
    CHECK_EQ(ids.size(), std::size_t(3));
    if (ids.size() == 3) {
        CHECK_EQ(ids[0], 3);
        CHECK_EQ(ids[1], 2);
        CHECK_EQ(ids[2], 1);
    }
    CHECK(validateTopOfRepair(openOrders[2], true).ok());
    CHECK(validateTopOfRepair(openOrders[1], false).error == ErrorCode::NotTopOfHeap);
    CHECK(validateTopOfRepair(openOrders[3], true).error == ErrorCode::IllegalWorkOrderState);

    runner().section("活跃预约哈希索引：同车牌多条活跃单与清理");
    ActiveReservationIndex index;
    auto makeReservation = [](std::int64_t id, std::int64_t chargerId,
                              const std::string &plate, ReservationStatus status) {
        ReservationRecord r;
        r.id = id;
        r.chargerId = chargerId;
        r.plate = plate;
        r.startAt = 1000;
        r.endAt = 1060;
        r.bufferMinutes = 10;
        r.status = status;
        r.createdAt = 900;
        return r;
    };
    std::vector<ReservationRecord> records{
        makeReservation(1, 1, "京A12345", ReservationStatus::Pending),
        makeReservation(2, 2, "京A12345", ReservationStatus::Charging),
        makeReservation(3, 1, "京B00001", ReservationStatus::CheckedIn),
        makeReservation(4, 1, "京C00001", ReservationStatus::Completed),
        makeReservation(5, 1, "京D00001", ReservationStatus::Cancelled),
        makeReservation(6, 1, "京E00001", ReservationStatus::Expired)
    };
    index.rebuild(records);
    CHECK_EQ(index.size(), std::size_t(3));
    CHECK_EQ(index.byPlate("京A12345").size(), std::size_t(2));  // 同车牌多条活跃单
    CHECK_EQ(index.byCharger(1).size(), std::size_t(2));
    CHECK_EQ(index.byCharger(2).size(), std::size_t(1));
    CHECK(index.byPlate("京C00001").empty());
    CHECK(index.byCharger(99).empty());

    index.remove(1);  // 取消/完成/过期时清理，不丢同车牌另一条
    CHECK_EQ(index.size(), std::size_t(2));
    CHECK_EQ(index.byPlate("京A12345").size(), std::size_t(1));
    CHECK_EQ(index.byPlate("京A12345")[0], 2);
    CHECK_EQ(index.byCharger(1).size(), std::size_t(1));

    records[0].status = ReservationStatus::Cancelled;
    index.rebuild(records);  // 从数据库重建以数据库为准
    CHECK_EQ(index.size(), std::size_t(2));
    CHECK(index.byPlate("京A12345").size() == 1 && index.byPlate("京A12345")[0] == 2);
}

}  // namespace test
}  // namespace t06
