-- T06 充电网项目：MySQL 8.4 表结构（D1 冻结基线）
-- 运行：mysql -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network < data/sql/schema.sql
-- 口径：时间为 BIGINT epoch 分钟；金额为 BIGINT 分；表使用 InnoDB / utf8mb4。
-- 本脚本只定义结构，不写入业务数据；初始 8 个桩由 data/sql/seed.sql 写入。
-- 使用 CREATE TABLE IF NOT EXISTS 保护已有表：本脚本不会删除或改结构。

SET NAMES utf8mb4;
USE `charging_network`;

-- 1) 充电桩：四态 Idle / Reserved / Charging / FaultMaintenance。
CREATE TABLE IF NOT EXISTS `charger` (
    `id` BIGINT NOT NULL AUTO_INCREMENT COMMENT '桩号（内部主键）',
    `code` VARCHAR(32) NOT NULL COMMENT '对用户可见的桩号',
    `site_name` VARCHAR(64) NOT NULL COMMENT '站场名称',
    `site_type` VARCHAR(16) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'Highway 高速服务区 / Urban 城区',
    `kind` VARCHAR(8) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'Fast 快充 / Slow 慢充',
    `rated_power_w` INT NOT NULL COMMENT '额定功率（瓦）',
    `state` VARCHAR(24) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT 'Idle' COMMENT 'Idle / Reserved / Charging / FaultMaintenance',
    PRIMARY KEY (`id`),
    UNIQUE KEY `uq_charger_code` (`code`),
    KEY `idx_charger_site_kind` (`site_type`, `kind`),
    CONSTRAINT `chk_charger_site_type` CHECK (`site_type` IN ('Highway', 'Urban')),
    CONSTRAINT `chk_charger_kind` CHECK (`kind` IN ('Fast', 'Slow')),
    CONSTRAINT `chk_charger_power` CHECK (`rated_power_w` > 0),
    CONSTRAINT `chk_charger_state` CHECK (`state` IN ('Idle', 'Reserved', 'Charging', 'FaultMaintenance'))
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci COMMENT='充电桩';

-- 2) 预约与充电单合一条记录；预约区间左闭右开 [start_at, end_at)。
CREATE TABLE IF NOT EXISTS `reservation` (
    `id` BIGINT NOT NULL AUTO_INCREMENT COMMENT '预约号（内部主键）',
    `charger_id` BIGINT NOT NULL COMMENT '所属桩',
    `plate` VARCHAR(16) NOT NULL COMMENT '车牌',
    `start_at` BIGINT NOT NULL COMMENT '预约开始（epoch 分钟）',
    `end_at` BIGINT NOT NULL COMMENT '预约结束（epoch 分钟，不含）',
    `buffer_minutes` INT NOT NULL COMMENT '创建预约时的缓冲分钟快照',
    `status` VARCHAR(16) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'Pending / CheckedIn / Charging / Completed / Cancelled / Expired',
    `created_at` BIGINT NOT NULL COMMENT '创建时刻（epoch 分钟）',
    `checked_in_at` BIGINT NULL COMMENT '签到时刻',
    `charging_started_at` BIGINT NULL COMMENT '开始充电时刻',
    `closed_at` BIGINT NULL COMMENT '关闭/完成时刻',
    `close_reason` VARCHAR(32) CHARACTER SET ascii COLLATE ascii_bin NULL COMMENT 'UserFinish / FaultFinish / UserCancel / FaultCancel / Expired',
    `energy_wh` BIGINT NULL COMMENT '结算总电量（Wh）',
    `energy_cents` BIGINT NULL COMMENT '能源费合计（分）',
    `penalty_cents` BIGINT NULL COMMENT '超时罚款（分）',
    `total_cents` BIGINT NULL COMMENT '应付合计（分）= energy_cents + penalty_cents',
    `energy_snapshot_json` JSON NULL COMMENT '结算时逐片用量、费率、倍率与能源费快照',
    PRIMARY KEY (`id`),
    KEY `idx_reservation_charger_status_start` (`charger_id`, `status`, `start_at`),
    KEY `idx_reservation_plate_status` (`plate`, `status`),
    KEY `idx_reservation_status_end` (`status`, `end_at`),
    CONSTRAINT `fk_reservation_charger` FOREIGN KEY (`charger_id`) REFERENCES `charger` (`id`) ON DELETE RESTRICT ON UPDATE RESTRICT,
    CONSTRAINT `chk_reservation_range` CHECK (`end_at` > `start_at`),
    CONSTRAINT `chk_reservation_times_nonnegative` CHECK (`start_at` >= 0 AND `created_at` >= 0),
    CONSTRAINT `chk_reservation_buffer` CHECK (`buffer_minutes` >= 0),
    CONSTRAINT `chk_reservation_plate` CHECK (CHAR_LENGTH(TRIM(`plate`)) > 0),
    CONSTRAINT `chk_reservation_status` CHECK (`status` IN ('Pending', 'CheckedIn', 'Charging', 'Completed', 'Cancelled', 'Expired')),
    CONSTRAINT `chk_reservation_close_reason` CHECK (`close_reason` IS NULL OR `close_reason` IN ('UserFinish', 'FaultFinish', 'UserCancel', 'FaultCancel', 'Expired')),
    CONSTRAINT `chk_reservation_nonnegative` CHECK (
        (`energy_wh` IS NULL OR `energy_wh` >= 0)
        AND (`energy_cents` IS NULL OR `energy_cents` >= 0)
        AND (`penalty_cents` IS NULL OR `penalty_cents` >= 0)
        AND (`total_cents` IS NULL OR `total_cents` >= 0)
    ),
    CONSTRAINT `chk_reservation_total` CHECK (
        `total_cents` IS NULL OR (
            `energy_cents` IS NOT NULL AND `penalty_cents` IS NOT NULL
            AND `total_cents` = `energy_cents` + `penalty_cents`
        )
    )
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci COMMENT='预约与充电单';

-- 3) 账单明细：每张已结算账单固定写三行（line_no 1/2/3），零金额行也保留。
CREATE TABLE IF NOT EXISTS `fee_line` (
    `id` BIGINT NOT NULL AUTO_INCREMENT COMMENT '明细号（内部主键）',
    `reservation_id` BIGINT NOT NULL COMMENT '所属预约/充电单',
    `line_no` INT NOT NULL COMMENT '行号：1 EnergyBase / 2 HolidayPremium / 3 OvertimePenalty',
    `kind` VARCHAR(24) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT '费用类别',
    `description` VARCHAR(128) NOT NULL COMMENT '展示用描述',
    `amount_cents` BIGINT NOT NULL COMMENT '金额（分），可以是 0',
    PRIMARY KEY (`id`),
    UNIQUE KEY `uq_fee_line_reservation_line` (`reservation_id`, `line_no`),
    CONSTRAINT `fk_fee_line_reservation` FOREIGN KEY (`reservation_id`) REFERENCES `reservation` (`id`) ON DELETE RESTRICT ON UPDATE RESTRICT,
    CONSTRAINT `chk_fee_line_no` CHECK (`line_no` IN (1, 2, 3)),
    CONSTRAINT `chk_fee_line_kind` CHECK (`kind` IN ('EnergyBase', 'HolidayPremium', 'OvertimePenalty')),
    CONSTRAINT `chk_fee_line_kind_no` CHECK (
        (`line_no` = 1 AND `kind` = 'EnergyBase')
        OR (`line_no` = 2 AND `kind` = 'HolidayPremium')
        OR (`line_no` = 3 AND `kind` = 'OvertimePenalty')
    ),
    CONSTRAINT `chk_fee_line_amount` CHECK (`amount_cents` >= 0)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci COMMENT='账单费用明细';

-- 4) 故障工单：只存在 Open / Done。open_charger_id 为生成列，借助 UNIQUE 对 NULL 的容忍实现“同桩最多一张 Open 工单”。
CREATE TABLE IF NOT EXISTS `work_order` (
    `id` BIGINT NOT NULL AUTO_INCREMENT COMMENT '工单号（内部主键）',
    `charger_id` BIGINT NOT NULL COMMENT '报障桩',
    `reported_at` BIGINT NOT NULL COMMENT '报障时刻（epoch 分钟）',
    `priority` INT NOT NULL COMMENT '报障时计算的优先级分值，高者先',
    `vip_flag` BOOLEAN NOT NULL DEFAULT FALSE COMMENT '报障时手工勾选的 VIP 标记',
    `reason` VARCHAR(255) NOT NULL COMMENT '故障描述',
    `status` VARCHAR(16) CHARACTER SET ascii COLLATE ascii_bin NOT NULL COMMENT 'Open 待抢修 / Done 已完成',
    `completed_at` BIGINT NULL COMMENT '抢修完成时刻',
    `open_charger_id` BIGINT GENERATED ALWAYS AS (CASE WHEN `status` = 'Open' THEN `charger_id` ELSE NULL END) STORED COMMENT 'Open 工单占用桩号；Done 时为 NULL，用于部分唯一约束',
    PRIMARY KEY (`id`),
    UNIQUE KEY `uq_work_order_open_charger` (`open_charger_id`),
    KEY `idx_work_order_heap` (`status`, `priority` DESC, `reported_at` ASC, `id` ASC),
    KEY `idx_work_order_charger_status` (`charger_id`, `status`),
    CONSTRAINT `fk_work_order_charger` FOREIGN KEY (`charger_id`) REFERENCES `charger` (`id`) ON DELETE RESTRICT ON UPDATE RESTRICT,
    CONSTRAINT `chk_work_order_priority` CHECK (`priority` >= 0),
    CONSTRAINT `chk_work_order_vip` CHECK (`vip_flag` IN (0, 1)),
    CONSTRAINT `chk_work_order_status` CHECK (`status` IN ('Open', 'Done')),
    CONSTRAINT `chk_work_order_completion` CHECK (
        (`status` = 'Open' AND `completed_at` IS NULL)
        OR (`status` = 'Done' AND `completed_at` IS NOT NULL)
    )
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_0900_ai_ci COMMENT='故障抢修工单';
