-- 食物新鲜度 Web 控制台 MySQL 8 建表脚本
-- 独立库：olfaction_h5（不与同机其它项目共享表）

CREATE TABLE IF NOT EXISTS sensor_readings (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  device_id VARCHAR(64) NOT NULL,
  recorded_at BIGINT UNSIGNED NOT NULL COMMENT '服务端接收时间（Unix ms）',
  device_ms BIGINT UNSIGNED NULL COMMENT '设备开机毫秒计数',
  sample_seq INT UNSIGNED NULL COMMENT '设备采样序号',
  temp_c DOUBLE NULL COMMENT 'BME690 温度 (°C)',
  humidity_pct DOUBLE NULL COMMENT 'BME690 湿度 (%RH)',
  pressure_hpa DOUBLE NULL COMMENT 'BME690 气压 (hPa)',
  gas_kohm DOUBLE NULL COMMENT 'BME690 气体电阻 Rs (kOhm)',
  co2_ppm INT NULL COMMENT 'SCD41 CO2 浓度 (ppm)',
  scd41_temp_c DOUBLE NULL COMMENT 'SCD41 温度 (°C)',
  scd41_humi_pct DOUBLE NULL COMMENT 'SCD41 湿度 (%RH)',
  valid TINYINT(1) NOT NULL DEFAULT 0,
  gas_valid TINYINT(1) NOT NULL DEFAULT 0,
  heat_stable TINYINT(1) NOT NULL DEFAULT 0,
  scd41_present TINYINT(1) NOT NULL DEFAULT 0,
  scd41_valid TINYINT(1) NOT NULL DEFAULT 0,
  chip_id SMALLINT UNSIGNED NULL,
  variant_id SMALLINT UNSIGNED NULL,
  KEY idx_device_time (device_id, recorded_at),
  KEY idx_recorded_at (recorded_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS detect_sessions (
  id VARCHAR(64) NOT NULL PRIMARY KEY,
  device_id VARCHAR(64) NOT NULL,
  started_at BIGINT UNSIGNED NOT NULL,
  finished_at BIGINT UNSIGNED NOT NULL,
  duration_ms INT UNSIGNED NOT NULL DEFAULT 3200,
  source VARCHAR(16) NOT NULL DEFAULT 'live',
  temp_c DOUBLE NULL,
  humidity_pct DOUBLE NULL,
  pressure_hpa DOUBLE NULL,
  gas_kohm DOUBLE NULL,
  co2_ppm INT NULL,
  sample_count INT UNSIGNED NOT NULL DEFAULT 0,
  heat_stable TINYINT(1) NOT NULL DEFAULT 0,
  food_class VARCHAR(32) NULL,
  freshness VARCHAR(32) NULL,
  confidence DOUBLE NULL,
  score DOUBLE NULL,
  model VARCHAR(64) NULL,
  note VARCHAR(255) NULL,
  created_at TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
  KEY idx_finished_at (finished_at),
  KEY idx_device_finished (device_id, finished_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;

CREATE TABLE IF NOT EXISTS device_events (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  device_id VARCHAR(64) NOT NULL,
  event_type VARCHAR(32) NOT NULL,
  fw VARCHAR(64) NULL,
  remote_ip VARCHAR(64) NULL,
  detail VARCHAR(255) NULL,
  created_at BIGINT UNSIGNED NOT NULL,
  KEY idx_events_time (created_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci;
