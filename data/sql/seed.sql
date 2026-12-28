-- T06 充电网项目：初始 8 个充电桩（D1 开发数据）
-- 运行：mysql -h 127.0.0.1 -P 3306 -u t06_app -p --default-character-set=utf8mb4 charging_network < data/sql/seed.sql
-- 覆盖：4 个快充 + 4 个慢充；高速服务区与城区各 4 个；初始状态全部为 Idle。
-- 可重复执行：按 uq_charger_code 判重，已存在则只做无操作更新，不产生重复桩，也不覆盖已有桩的状态/名称/功率。
-- 注意：本脚本只写 charger；reservation、fee_line、work_order 由业务操作产生。

SET NAMES utf8mb4;
USE `charging_network`;

START TRANSACTION;

INSERT INTO `charger` (`code`, `site_name`, `site_type`, `kind`, `rated_power_w`, `state`)
VALUES
    ('GF-F01', '沪宁高速阳澄湖服务区', 'Highway', 'Fast', 120000, 'Idle'),
    ('GF-F02', '沪宁高速阳澄湖服务区', 'Highway', 'Fast', 120000, 'Idle'),
    ('GF-S01', '沪宁高速阳澄湖服务区', 'Highway', 'Slow',   7000, 'Idle'),
    ('GF-S02', '沪宁高速阳澄湖服务区', 'Highway', 'Slow',  11000, 'Idle'),
    ('CU-F01', '城区科技园充电站',   'Urban',   'Fast', 180000, 'Idle'),
    ('CU-F02', '城区科技园充电站',   'Urban',   'Fast', 120000, 'Idle'),
    ('CU-S01', '城区科技园充电站',   'Urban',   'Slow',   7000, 'Idle'),
    ('CU-S02', '城区科技园充电站',   'Urban',   'Slow',  11000, 'Idle')
AS incoming
ON DUPLICATE KEY UPDATE `code` = incoming.`code`;

COMMIT;
