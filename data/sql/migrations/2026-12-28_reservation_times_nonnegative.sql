-- 已有 charging_network 库的 reservation 表升级脚本（只对旧库执行一次）。
-- 新库直接执行 data/sql/schema.sql 已包含同名 CHECK，无需再运行本文件。
-- 目标：与 core validateReservationRecord 对齐，拒绝 start_at / created_at 为负的预约记录。
USE charging_network;

ALTER TABLE `reservation`
    ADD CONSTRAINT `chk_reservation_times_nonnegative`
    CHECK (`start_at` >= 0 AND `created_at` >= 0);
