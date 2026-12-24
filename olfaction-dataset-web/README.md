# olfaction-dataset-web

食物新鲜度科研官网首页 + 算法数据集管理平台。

- 线上地址：<https://zouyuhang.online/olfaction/>
- API 前缀：`https://zouyuhang.online/olfaction/api/`
- 运行方式：Node.js 18.20+（Express，监听 `127.0.0.1:3016`）+ MySQL 8 库 `olfaction_h5`
- 部署位置：后端 `/opt/olfaction-portal`（systemd `olfaction-portal.service`），前端 `/var/www/olfaction`

本工程**只读取**既有 `sensor_readings` / `detect_sessions` / `device_events`，新增 5 张 `ds_*` 表；
不改动 `machine_olfaction_system/`、`olfaction-ble-debug/`、`食物新鲜度网页端/` 的任何业务逻辑。

---

## 1. 目录结构

```
olfaction-dataset-web/
├── server/                  Node.js + Express + mysql2/promise（ESM）
│   ├── src/
│   │   ├── server.js        入口：路由挂载、鉴权、日志、错误处理
│   │   ├── db.js            MySQL 连接池与事务封装
│   │   ├── auth.js          X-Dataset-Token 校验（timing-safe）
│   │   ├── features.js      统计特征计算（服务端唯一实现）
│   │   ├── util.js          编码生成 / 参数校验 / CSV 解析
│   │   └── routes/          overview · batches · samples · analytics · versions · exports
│   ├── .env.example         本地开发变量样例（真实值永不入库）
│   └── package.json
├── web/                     Vite + React 18 + TypeScript + Tailwind + ECharts
│   ├── src/app/             Theme / Toast / Token / Overview 四个 Context
│   ├── src/components/      Layout · SampleDrawer · EChart · ui
│   ├── src/lib/             api 客户端 · 类型 · 展示格式化 · ECharts 调色板
│   ├── src/pages/           Home · Dataset · Analytics · Export
│   └── vite.config.ts       base=/olfaction/，dev 代理到 127.0.0.1:3016
├── sql/dataset_schema.sql   幂等建表（5 张 ds_* 表 + 索引 + 外键）
├── deploy/
│   ├── olfaction-portal.service   systemd 单元
│   ├── nginx-olfaction-block.conf 仅新增的 Nginx location 块
│   ├── remote-bootstrap.sh        DATASET_TOKEN 生成与目录准备
│   ├── e2e.mjs                    端到端验收（54 条断言）
│   ├── fixtures.mjs               截图用临时样例（create / clean）
│   └── shots.mjs                  视觉验收截图（puppeteer-core + 本机 Chrome）
└── docs/screenshots/        深浅色 / 移动端验收截图
```

## 2. 数据库设计（olfaction_h5）

| 表 | 作用 | 关键约束 |
| --- | --- | --- |
| `ds_batches` | 独立样品批次，**数据切分最小单元** | `batch_code` 唯一；`food_category` / `env_domain` / `dataset_split` |
| `ds_samples` | 标注样本主表（含预计算特征） | `sample_code` 唯一；`batch_id` 外键；`qc_status` / `freshness_level` |
| `ds_sample_frames` | 原始时序帧（1D-CNN / LSTM 输入） | `KEY idx_sample_seq (sample_id, seq_idx)`；`ON DELETE CASCADE` |
| `ds_dataset_versions` | 数据集冻结快照（论文可复现） | `version_tag` 唯一；`sha256_manifest` |
| `ds_model_runs` | 算法评估记录 | `version_id` 外键 `ON DELETE SET NULL` |

建表：`mysql ... olfaction_h5 < sql/dataset_schema.sql`（`CREATE TABLE IF NOT EXISTS`，可重复执行）。

### 特征口径

| 特征 | 计算方式 |
| --- | --- |
| `r0_gas_kohm` | `baseline` 相位内加热稳定帧的 Rs 均值；无基线帧则为 `null` |
| `gas_ratio_min` | `min(Rs) / R0`，无 R0 时为 `null` |
| `gas_slope` / `co2_slope` | `exposure` 相位对时间（秒）的最小二乘斜率 |
| `gas_kohm_std` | 样本标准差（n−1） |
| `abs_humidity_gm3` | Magnus-Tetens：`2.1674 · RH · es / (273.15 + T)`，`es = 6.112·exp(17.67T/(T+243.5))` |
| `heat_stable_ratio` | `heat_stable = 1` 的帧占比 |
| 缺失数据 | 一律 `null` / 前端 `--`，绝不填 0 或模拟值 |

## 3. API

鉴权：所有 `GET` 开放只读；`POST / PATCH / DELETE` 必须携带请求头 `X-Dataset-Token`（缺失 401，服务端未配置则 503）。

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/api/ping` | 连通性 + Token 自检：`ok, dbReady, authRequired, authOk, serverTime, totalBatches, totalSamples` |
| GET | `/api/overview` | 首页统计：批次/样本/帧数、三大类 30 批次进度、3×3 矩阵、最新快照、设备在线态（转发 `127.0.0.1:3015/api/presence`） |
| GET | `/api/batches` | 批次列表，支持 `category / env_domain / split / q` |
| POST | `/api/batches` | 新建批次（`batch_code` 省略自动生成） |
| PATCH | `/api/batches/:id` | 更新批次 |
| DELETE | `/api/batches/:id` | 删除批次（有样本时需 `?force=true` 级联） |
| POST | `/api/batches/auto-split` | 按物理批次分层切分 70/15/15，支持 `seed` 复现 |
| GET | `/api/samples` | 多维筛选 + 分页：`category / split / env_domain / qc_status / freshness_level / batch_id / q / page / sort` |
| GET | `/api/samples/:id` | 样本详情 + 完整 `frames` 时序 |
| PATCH | `/api/samples/:id` | 改标签 / `qc_status`（verified / rejected） |
| DELETE | `/api/samples/:id` | 删除样本（帧级联） |
| POST | `/api/samples/upload` | **上位机直传**：帧数组 → 事务写样本 + 帧 + 特征 |
| POST | `/api/samples/import` | CSV / JSONL 离线导入（自动识别列名别名） |
| GET | `/api/analytics` | 类别分布、环境域偏移散点、Rs/CO₂ 分位数、split 占比、来源与质检 |
| GET/POST | `/api/versions` | 冻结 / 列出数据集版本 |
| GET | `/api/versions/:id` | 版本详情 + 评估记录 |
| GET/POST | `/api/model-runs` | 算法评估记录 |
| GET | `/api/export/features.csv` | 扁平特征表（UTF-8 BOM，35 列） |
| GET | `/api/export/timeseries.jsonl` | 逐行样本（meta + features + frames） |
| GET | `/api/export/dataset-manifest.json` | 清单 JSON（论文附录） |

### 上位机上传示例

```bash
curl -X POST https://zouyuhang.online/olfaction/api/samples/upload \
  -H "Content-Type: application/json" \
  -H "X-Dataset-Token: $DATASET_TOKEN" \
  -d '{
    "source_client": "qt-host",
    "device_id": "Olfaction-ESP32",
    "fw_version": "caa8a22",
    "batch_id": 1,
    "freshness_level": "fresh",
    "edibility": "edible",
    "storage_hours": 12.5,
    "sensory_score": 5,
    "started_at": 1797000000000,
    "ended_at": 1797000040000,
    "frames": [
      {"rel_ms": 0, "phase": "baseline", "temp_c": 4.2, "humidity_pct": 78.1,
       "pressure_hpa": 1013.2, "gas_kohm": 48.5, "co2_ppm": 620,
       "heat_stable": true}
    ]
  }'
```

- 也可传 `"batch": {"food_category": "meat", "food_sub_code": "beef"}` 自动建批次。
- 未显式给 `phase` 时，按 `started_at + rel_ms` 与 `baseline_end_at / exposure_end_at` 推断。
- 帧数上限 200000/次，请求体上限 64MB（Nginx）。

CSV 列名支持别名：`rel_ms|t_ms|ms`、`gas_kohm|rs|rs_kohm`、`humidity_pct|rh|humidity`、`co2_ppm|co2`、`heat_stable|stable`、`phase` 等。

## 4. 前端

四个页面：

1. `/` 首页 —— 毛玻璃悬浮导航（真实设备在线胶囊 + 直达 `/host-h5/`）、Hero 首屏 + Bento 实时感知卡、三路感知与端云架构、肉/果/蔬 30 批次进度与 3×3 覆盖矩阵。
2. `/dataset` 数据集工作台 —— 多维筛选、批次与样本列表、右侧抽屉 ECharts 四通道同步波形（Rs / CO₂ / 温湿度 + 基线/暴露/恢复底色）、特征面板、一键审核。
3. `/analytics` 分布分析 —— 类别均衡、新鲜度堆叠、冰箱存储 vs 常温存储双域偏移散点、Rs/CO₂ 分位箱线、split 环图、来源与质检。
4. `/export` 版本与算法导出 —— 分层切分、冻结版本、下载 `features.csv` / `timeseries.jsonl`、CSV/JSONL 拖拽导入、上位机接入速查与 Python 片段。

设计系统：`#090B0E` 石墨底 / `#11151C` 卡片 / 1px `rgba(255,255,255,.08)` 描边 / `#10B981` 翠绿 + `#06B6D4` 冰青光晕；右上角切换「精密瓷白」浅色主题（记忆在 localStorage，支持 `?theme=light|dark` 深链）；所有数字使用 `tabular-nums` 等宽对齐。

## 5. 部署

```powershell
# 1) 本地构建
cd olfaction-dataset-web/web
npm install
npm run build            # tsc --noEmit && vite build → web/dist

# 2) 后端打包上传（排除 node_modules）
tar -czf ../deploy/_pkg-server.tar.gz server/package.json server/package-lock.json server/src sql deploy/olfaction-portal.service
scp ../deploy/_pkg-server.tar.gz root@8.134.127.141:/tmp/olf-pkg-server.tar.gz
ssh root@8.134.127.141 "tar -xzf /tmp/olf-pkg-server.tar.gz -C /opt/olfaction-portal --strip-components=0"

# 3) 依赖 + 建表 + 服务
ssh root@8.134.127.141 "cd /opt/olfaction-portal && npm install --omit=dev"
ssh root@8.134.127.141 "set -a; . /opt/host-h5-relay/relay.env; set +a; mysql -u\$MYSQL_USER -p\$MYSQL_PASSWORD olfaction_h5 < /opt/olfaction-portal/sql/dataset_schema.sql"
# 单元文件见 deploy/olfaction-portal.service（EnvironmentFile=/opt/host-h5-relay/relay.env, PORT=3016）
ssh root@8.134.127.141 "systemctl daemon-reload && systemctl enable --now olfaction-portal"

# 4) 前端静态产物
tar -czf ../deploy/_pkg-web.tar.gz dist
scp ../deploy/_pkg-web.tar.gz root@8.134.127.141:/tmp/olf-pkg-web.tar.gz
ssh root@8.134.127.141 "rm -rf /var/www/olfaction/* && tar -xzf /tmp/olf-pkg-web.tar.gz -C /var/www/olfaction --strip-components=1 && chmod 755 /var/www/olfaction /var/www/olfaction/assets && chmod 644 /var/www/olfaction/index.html /var/www/olfaction/assets/*"

# 5) Nginx（先备份再校验）
ssh root@8.134.127.141 "cp -a /etc/nginx/conf.d/ridge-guardian.conf /etc/nginx/conf.d/ridge-guardian.conf.bak-\$(date +%Y%m%d%H%M%S)"
#   把 deploy/nginx-olfaction-block.conf 插入到最后一个 location / { 之前，然后：
ssh root@8.134.127.141 "nginx -t && systemctl reload nginx"
```

`DATASET_TOKEN` 由 `deploy/remote-bootstrap.sh` 在缺失时随机生成并追加到 `/opt/host-h5-relay/relay.env`（权限 600），
仓库内**没有任何密码或令牌**。轮换方式：改 relay.env 中的 `DATASET_TOKEN` → `systemctl restart olfaction-portal` → 前端重新输入令牌。

## 6. 验收记录（2026-12-12）

- 建表：`ds_batches / ds_samples / ds_sample_frames / ds_dataset_versions / ds_model_runs` 均存在；原有 3 张表行数未受影响。
- 端到端：`node deploy/e2e.mjs` → **54 / 54 通过**，覆盖 ping 鉴权、建批次、上传 40 帧、特征数值断言（R0=50、Rs/R0=0.6、Rs 斜率 −0.9 kΩ/s、CO₂ 斜率 40 ppm/s、绝对湿度 5.1172 g/m³、相位 10/20/10）、波形接口、审核、分层切分、冻结版本 + SHA-256、CSV BOM 与 35 列一致性、JSONL 可解析、CSV 导入（R0=54.6、稳定帧 0.8）、级联删除。
- 清理：所有 `TEST-*` / `SHOT-*` 数据已删除，`ds_*` 五表行数归零。
- 视觉：`node deploy/shots.mjs` 输出深/浅色首页、数据集页、抽屉波形、分析页、导出页与 390px 移动端截图；控制台 **0 error、0 404**，1440/390 两种宽度**无横向溢出**。
- 浏览器写链路：`node deploy/ui-write-test.mjs` → **10 / 10 通过**，验证「审核 → 令牌弹窗 → 错误令牌被拒（令牌校验失败）→ 正确令牌解锁 → PATCH 生效 → 标签变为已剔除 → 成功提示」。截图见 `docs/screenshots/dataset-write-test.png`。

### 截图

| | 深色 | 浅色 |
| --- | --- | --- |
| 首页 | `docs/screenshots/home-dark.png` | `docs/screenshots/home-light.png` |
| 数据集 | `docs/screenshots/dataset-dark.png` | `docs/screenshots/dataset-light.png` |
| 分析 | `docs/screenshots/analytics-dark.png` | `docs/screenshots/analytics-light.png` |

另见 `dataset-drawer-dark.png`（多通道波形抽屉）、`export-dark.png`、`home-mobile-dark.png`。

## 7. 运维

```bash
systemctl status olfaction-portal        # 服务状态
journalctl -u olfaction-portal -n 100    # 访问日志（含每次请求状态码与耗时）
curl -s https://zouyuhang.online/olfaction/api/ping
```

- 端口：后端 3016（仅 127.0.0.1），Nginx 反代 `/olfaction/api/`；`host-h5-relay` 仍独占 3015，两者只共享 `relay.env` 中的 `MYSQL_*`。
- 备份：Nginx 配置改动前均有 `ridge-guardian.conf.bak-*` 副本；`relay.env` 修改前有 `.bak-*` 副本。
- 日志中不会出现令牌与数据库口令。
