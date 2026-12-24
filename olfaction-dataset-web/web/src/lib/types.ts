/** 后端返回结构类型定义（与 server/src/routes 一一对应） */

export type FoodCategory = 'meat' | 'fruit' | 'vegetable' | 'blank' | 'mixed';
export type EnvDomain = 'fridge_4c' | 'room_25c';
export type Split = 'train' | 'val' | 'test' | 'unassigned';
export type Freshness = 'fresh' | 'sub_fresh' | 'spoiled' | 'na';
export type QcStatus = 'pending' | 'verified' | 'rejected';

export type Batch = {
  id: number;
  batch_code: string;
  food_category: FoodCategory;
  food_sub_code: string | null;
  food_sub_name: string | null;
  env_domain: EnvDomain | null;
  storage_temp_target_c: number | null;
  weight_g: number | null;
  container_type: string | null;
  dataset_split: Split;
  origin_note: string | null;
  created_at: number;
  sample_count: number;
  verified_count: number;
  frame_count: number;
  fresh_count: number;
  sub_fresh_count: number;
  spoiled_count: number;
};

export type Sample = {
  id: number;
  sample_code: string;
  batch_id: number;
  source_client: string;
  device_id: string | null;
  fw_version: string | null;
  freshness_level: Freshness;
  edibility: string;
  storage_hours: number | null;
  sensory_score: number | null;
  qc_status: QcStatus;
  qc_reason: string | null;
  heater_profile: string;
  fan_pwm: number | null;
  started_at: number;
  ended_at: number;
  frame_count: number;
  r0_gas_kohm: number | null;
  gas_kohm_mean: number | null;
  gas_kohm_min: number | null;
  gas_kohm_max: number | null;
  gas_kohm_std: number | null;
  gas_ratio_min: number | null;
  gas_slope: number | null;
  co2_ppm_mean: number | null;
  co2_ppm_max: number | null;
  co2_slope: number | null;
  temp_c_mean: number | null;
  humidity_pct_mean: number | null;
  pressure_hpa_mean: number | null;
  abs_humidity_gm3: number | null;
  heat_stable_ratio: number | null;
  note: string | null;
  created_at: number;
  extra_features_json: unknown;
  tags_json: unknown;
  batch_code: string;
  food_category: FoodCategory;
  food_sub_code: string | null;
  food_sub_name: string | null;
  env_domain: EnvDomain | null;
  storage_temp_target_c?: number | null;
  batch_origin_note?: string | null;
  dataset_split: Split;
};

export type RecordStageMeta = {
  index?: number;
  name: string;
  phase: 'baseline' | 'exposure' | 'recovery';
  planned_sec?: number;
  start_ms: number;
  end_ms: number;
  frames?: number;
};

export type SamplePhoto = {
  id: string;
  filename: string;
  orig_name?: string;
  url: string;
  mime: string;
  size: number;
  caption?: string | null;
  uploaded_at: number;
};

export type SampleCsvFile = {
  id: string;
  filename: string;
  orig_name?: string;
  url: string;
  download_url?: string;
  size: number;
  rows?: number;
  uploaded_at: number;
};

export type TmStep = {
  t: number;
  d: number;
  rs: number | null;
  ok?: number | boolean;
};

export type TmStepSummary = {
  step_idx: number;
  temp_c: number | null;
  dur_ms: number | null;
  valid_frames: number;
  stable_ratio: number | null;
  r0: number | null;
  mean: number | null;
  min: number | null;
  max: number | null;
  std: number | null;
  exp_mean: number | null;
  exp_min: number | null;
  rec_end: number | null;
  ratio_min: number | null;
  exp_ratio: number | null;
  slope: number | null;
};

export type TmSummary = {
  step_count: number;
  tm_frames: number;
  temps: (number | null)[];
  ratio_low_high_base: number | null;
  ratio_low_high_exp: number | null;
  ratio_low_high_min: number | null;
  ratio_shift: number | null;
  steps: TmStepSummary[];
};

export type Frame = {
  seq_idx: number;
  rel_ms: number;
  phase: 'baseline' | 'exposure' | 'recovery';
  temp_c: number | null;
  humidity_pct: number | null;
  pressure_hpa: number | null;
  gas_kohm: number | null;
  co2_ppm: number | null;
  scd41_temp_c: number | null;
  scd41_humi_pct: number | null;
  nh3_kohm: number | null;
  heat_stable: number;
  tm_steps?: TmStep[] | null;
};

export type SampleDetail = {
  ok: boolean;
  item: Sample;
  frames: Frame[];
  frameCount: number;
};

export type OverviewCategory = {
  category: FoodCategory;
  label: string;
  batches: number;
  target: number;
  pct: number;
  samples: number;
  fresh: number;
  sub_fresh: number;
  spoiled: number;
};

export type Overview = {
  ok: boolean;
  serverTime: number;
  stats: {
    totalBatches: number;
    totalSamples: number;
    verifiedSamples: number;
    pendingSamples: number;
    rejectedSamples: number;
    totalFrames: number;
    categories: OverviewCategory[];
    extras: { category: FoodCategory; label: string; batches: number; samples: number }[];
    matrix: { category: FoodCategory; label: string; counts: Record<Freshness, number>; total: number }[];
    levels: Freshness[];
    splitCounts: Record<Split, number>;
    batchTargetTotal: number;
    batchTotalForTarget: number;
  };
  device: {
    online: boolean;
    id?: string | null;
    fw?: string | null;
    since?: number | null;
    lastSeen?: number | null;
    remote?: string | null;
    viewers?: number | null;
    error?: string;
  };
  snapshot: {
    id: number;
    device_id: string;
    recorded_at: number;
    temp_c: number | null;
    humidity_pct: number | null;
    pressure_hpa: number | null;
    gas_kohm: number | null;
    co2_ppm: number | null;
    scd41_temp_c: number | null;
    scd41_humi_pct: number | null;
    heat_stable: number;
    gas_valid: number;
    scd41_valid: number;
  } | null;
};

export type BatchList = { ok: boolean; total: number; count: number; items: Batch[] };

export type SampleList = {
  ok: boolean;
  page: number;
  pageSize: number;
  total: number;
  totalPages: number;
  items: Sample[];
};

export type Box = { n: number; min: number; q1: number; median: number; q3: number; max: number; mean: number } | null;

export type Analytics = {
  ok: boolean;
  categories: { category: FoodCategory; batches: number; samples: number }[];
  freshness: Record<Freshness, number>;
  levels: Freshness[];
  matrix: { category: FoodCategory; counts: Record<Freshness, number> }[];
  domain: {
    env_domain: EnvDomain;
    samples: number;
    gas_mean: number | null;
    co2_mean: number | null;
    temp_mean: number | null;
    humidity_mean: number | null;
    ratio_mean: number | null;
  }[];
  split: Record<Split, number>;
  sources: { source_client: string; n: number }[];
  qc: Record<QcStatus, number>;
  scatter: {
    id: number;
    sample_code: string;
    sub_name?: string | null;
    temp: number | null;
    gas: number | null;
    ratio_min?: number | null;
    co2: number | null;
    co2_max?: number | null;
    hum: number | null;
    ah: number | null;
    level: Freshness;
    category: FoodCategory;
    domain: EnvDomain | null;
  }[];
  rsByLevel: Record<Freshness, Box>;
  ratioByLevel?: Record<Freshness, Box>;
  co2ByLevel: Record<Freshness, Box>;
};

export type DatasetVersion = {
  id: number;
  version_tag: string;
  description: string | null;
  filter_json: unknown;
  total_batches: number;
  total_samples: number;
  train_count: number;
  val_count: number;
  test_count: number;
  class_dist_json: unknown;
  sha256_manifest: string | null;
  created_at: number;
  model_run_count?: number;
};

export type AutoSplitResult = {
  ok: boolean;
  seed: number;
  updated: number;
  ratios: { train: number; val: number; test: number };
  split: { train: number; val: number; test: number };
  perCategory: Record<string, { total: number; train: number; val: number; test: number }>;
  note: string;
};

export type UploadResult = {
  ok: boolean;
  sample_id: number;
  sample_code: string;
  batch_id: number;
  batch_code: string;
  batch_created: boolean;
  frame_count: number;
  features: {
    frame_count: number;
    r0_gas_kohm: number | null;
    gas_kohm_mean: number | null;
    gas_ratio_min: number | null;
    gas_slope: number | null;
    co2_ppm_mean: number | null;
    co2_slope: number | null;
    abs_humidity_gm3: number | null;
    heat_stable_ratio: number | null;
    quality: {
      frames: number;
      phases: Record<string, number>;
      gas_valid_frames: number;
      gas_stable_frames: number;
      baseline_frames: number;
      exposure_gas_frames: number;
      co2_frames: number;
      heat_stable_ratio: number | null;
    };
  };
};
