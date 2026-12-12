-- =============================================================================
-- 食物新鲜度科研数据集平台 · 数据库结构（MySQL 8）
-- 库：olfaction_h5（与 host-h5-relay 共用）
-- 说明：本脚本幂等，可重复执行；只新增 ds_* 表，绝不修改既有
--       sensor_readings / detect_sessions / device_events 三张业务表。
-- 约定：所有时间戳为 Unix 毫秒（BIGINT UNSIGNED），与上位机/固件协议一致。
-- =============================================================================

-- 1) 独立样品批次：数据切分的最小物理单元（防数据泄露）
CREATE TABLE IF NOT EXISTS ds_batches (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  batch_code VARCHAR(64) NOT NULL COMMENT '批次唯一编码，如 MEAT-BEEF-20261201-A',
  food_category ENUM('meat','fruit','vegetable','blank','mixed') NOT NULL COMMENT '食物大类',
  food_sub_code VARCHAR(32) NULL COMMENT '食物子类编码，如 beef / apple',
  food_sub_name VARCHAR(64) NULL COMMENT '食物子类中文名',
  env_domain ENUM('fridge_4c','room_25c','chamber','mixed_odor') NULL DEFAULT 'fridge_4c'
    COMMENT '储存环境域：冰箱4℃/室温25℃/恒温腔/混合气味',
  storage_temp_target_c DOUBLE NULL COMMENT '目标储存温度（℃）',
  weight_g DOUBLE NULL COMMENT '样品重量（g）',
  container_type VARCHAR(32) NULL COMMENT '容器类型',
  dataset_split ENUM('train','val','test','unassigned') NOT NULL DEFAULT 'unassigned'
    COMMENT '数据集划分；同批次样本必须同属一个 split',
  origin_note VARCHAR(255) NULL COMMENT '来源备注',
  created_at BIGINT UNSIGNED NOT NULL COMMENT '创建时间（Unix ms）',
  UNIQUE KEY uk_batch_code (batch_code),
  KEY idx_batch_category (food_category),
  KEY idx_batch_split (dataset_split)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='科研数据集：独立样品批次';

-- 2) 标注样本主表：算法训练的基本单元（一条 = 一次采集的统计特征 + 标签）
CREATE TABLE IF NOT EXISTS ds_samples (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  sample_code VARCHAR(64) NOT NULL COMMENT '样本唯一编码',
  batch_id BIGINT UNSIGNED NOT NULL COMMENT '所属批次',
  source_client VARCHAR(32) NOT NULL DEFAULT 'qt-host'
    COMMENT '来源上位机：qt-host / h5-web / csv-import / modbus-host',
  device_id VARCHAR(64) NULL COMMENT '设备标识',
  fw_version VARCHAR(64) NULL COMMENT '固件版本',
  freshness_level ENUM('fresh','sub_fresh','spoiled','na') NOT NULL DEFAULT 'na' COMMENT '新鲜度标签',
  edibility ENUM('edible','eat_soon','inedible','na') NOT NULL DEFAULT 'na' COMMENT '可食用性标签',
  storage_hours DOUBLE NULL COMMENT '已存放小时数',
  sensory_score TINYINT NULL COMMENT '感官评分 1-5',
  qc_status ENUM('pending','verified','rejected') NOT NULL DEFAULT 'pending' COMMENT '质检状态',
  qc_reason VARCHAR(255) NULL COMMENT '质检原因',
  heater_profile VARCHAR(64) NOT NULL DEFAULT 'fixed_300c_100ms' COMMENT '加热策略',
  fan_pwm TINYINT UNSIGNED NULL DEFAULT 50 COMMENT '风扇 PWM',
  started_at BIGINT UNSIGNED NOT NULL COMMENT '采集开始（Unix ms）',
  ended_at BIGINT UNSIGNED NOT NULL COMMENT '采集结束（Unix ms）',
  frame_count INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '时序帧数',

  -- 预计算特征（导出 features.csv 直接用，训练脚本无需再算）
  r0_gas_kohm DOUBLE NULL COMMENT '基线平均电阻 R0（kΩ）',
  gas_kohm_mean DOUBLE NULL,
  gas_kohm_min DOUBLE NULL,
  gas_kohm_max DOUBLE NULL,
  gas_kohm_std DOUBLE NULL,
  gas_ratio_min DOUBLE NULL COMMENT 'min(Rs)/R0',
  gas_slope DOUBLE NULL COMMENT '暴露段 Rs 斜率（kΩ/s）',
  co2_ppm_mean DOUBLE NULL,
  co2_ppm_max INT NULL,
  co2_slope DOUBLE NULL COMMENT '暴露段 CO2 斜率（ppm/s）',
  temp_c_mean DOUBLE NULL,
  humidity_pct_mean DOUBLE NULL,
  pressure_hpa_mean DOUBLE NULL,
  abs_humidity_gm3 DOUBLE NULL COMMENT '绝对湿度（g/m³）',
  heat_stable_ratio DOUBLE NULL COMMENT '加热稳定帧占比 0-1',
  extra_features_json JSON NULL COMMENT '扩展特征（温度调制等）',
  tags_json JSON NULL COMMENT '自定义标签',
  note TEXT NULL,
  created_at BIGINT UNSIGNED NOT NULL COMMENT '创建时间（Unix ms）',

  UNIQUE KEY uk_sample_code (sample_code),
  KEY idx_sample_batch (batch_id),
  KEY idx_sample_qc (qc_status),
  KEY idx_sample_freshness (freshness_level),
  KEY idx_sample_started (started_at),
  CONSTRAINT fk_sample_batch FOREIGN KEY (batch_id) REFERENCES ds_batches (id)
    ON DELETE RESTRICT ON UPDATE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='科研数据集：标注样本（含预计算特征）';

-- 3) 原始时序帧：支撑 1D-CNN / LSTM 与未来多步温度调制
CREATE TABLE IF NOT EXISTS ds_sample_frames (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  sample_id BIGINT UNSIGNED NOT NULL,
  seq_idx INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '样本内顺序号（0 起）',
  rel_ms INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '相对 started_at 的毫秒偏移',
  phase ENUM('baseline','exposure','recovery') NOT NULL DEFAULT 'exposure' COMMENT '采集阶段',
  temp_c DOUBLE NULL,
  humidity_pct DOUBLE NULL,
  pressure_hpa DOUBLE NULL,
  gas_kohm DOUBLE NULL COMMENT 'BME690 Rs（kΩ）',
  co2_ppm INT NULL,
  scd41_temp_c DOUBLE NULL,
  scd41_humi_pct DOUBLE NULL,
  nh3_kohm DOUBLE NULL COMMENT '预留：NH3 通道',
  heat_stable TINYINT(1) NOT NULL DEFAULT 0,
  tm_steps_json JSON NULL COMMENT '温度调制多步序列',
  KEY idx_sample_seq (sample_id, seq_idx),
  CONSTRAINT fk_frame_sample FOREIGN KEY (sample_id) REFERENCES ds_samples (id)
    ON DELETE CASCADE ON UPDATE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='科研数据集：样本原始时序帧';

-- 4) 数据集冻结版本：论文可复现快照
CREATE TABLE IF NOT EXISTS ds_dataset_versions (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  version_tag VARCHAR(64) NOT NULL COMMENT '版本号，如 v1.0-20261212',
  description VARCHAR(255) NULL,
  filter_json JSON NULL COMMENT '冻结时使用的筛选条件',
  total_batches INT UNSIGNED NOT NULL DEFAULT 0,
  total_samples INT UNSIGNED NOT NULL DEFAULT 0,
  train_count INT UNSIGNED NOT NULL DEFAULT 0,
  val_count INT UNSIGNED NOT NULL DEFAULT 0,
  test_count INT UNSIGNED NOT NULL DEFAULT 0,
  class_dist_json JSON NULL COMMENT '类别分布快照',
  sha256_manifest VARCHAR(64) NULL COMMENT '样本清单 SHA-256，用于校验可复现性',
  created_at BIGINT UNSIGNED NOT NULL,
  UNIQUE KEY uk_version_tag (version_tag)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='科研数据集：冻结版本快照';

-- 5) 算法评估记录
CREATE TABLE IF NOT EXISTS ds_model_runs (
  id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
  version_id BIGINT UNSIGNED NULL COMMENT '关联数据集版本',
  model_name VARCHAR(64) NOT NULL COMMENT '模型名，如 1D-CNN / LSTM / SVM',
  accuracy DOUBLE NULL,
  macro_f1 DOUBLE NULL,
  confusion_matrix_json JSON NULL,
  flash_kb DOUBLE NULL COMMENT '端侧 Flash 占用（KB）',
  latency_ms DOUBLE NULL COMMENT '端侧单次推理延迟（ms）',
  note VARCHAR(255) NULL,
  created_at BIGINT UNSIGNED NOT NULL,
  KEY idx_run_version (version_id),
  CONSTRAINT fk_run_version FOREIGN KEY (version_id) REFERENCES ds_dataset_versions (id)
    ON DELETE SET NULL ON UPDATE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci
  COMMENT='科研数据集：算法评估记录';
