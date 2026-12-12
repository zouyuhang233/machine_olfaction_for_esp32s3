import { Router } from 'express';
import { q, q1 } from '../db.js';
import { requireToken } from '../auth.js';
import { badRequest, csvCell, notFound, toInt, wrap } from '../util.js';

const router = Router();

/** 整个 /api/db/* 入口统一要求管理员令牌：进入即鉴权，防止未授权读取或维护库表 */
router.use('/db', requireToken);

/** 表中文元信息映射（未列出的新表也会自动回退显示） */
const TABLE_META = {
  sensor_readings: { label: '实时传感遥测', group: 'realtime', timeCol: 'recorded_at' },
  detect_sessions: { label: '快捷检测会话', group: 'realtime', timeCol: 'started_at' },
  device_events: { label: '设备运行事件', group: 'realtime', timeCol: 'created_at' },
  ds_batches: { label: '物理样品批次', group: 'dataset', timeCol: 'created_at' },
  ds_samples: { label: '科研标注样本', group: 'dataset', timeCol: 'started_at' },
  ds_sample_frames: { label: '样本原始时序帧', group: 'dataset', timeCol: null },
  ds_dataset_versions: { label: '数据集冻结版本', group: 'dataset', timeCol: 'created_at' },
  ds_model_runs: { label: '算法评估记录', group: 'dataset', timeCol: 'created_at' },
};

const VALID_IDENT = /^[A-Za-z0-9_]+$/;
const quoteId = (name) => {
  if (!VALID_IDENT.test(name)) throw badRequest(`非法标识符：${name}`);
  return `\`${name}\``;
};

/** 校验表是否存在于当前数据库，并返回列结构 */
async function resolveTable(rawName) {
  const name = String(rawName || '').trim();
  if (!VALID_IDENT.test(name)) throw badRequest('表名格式非法');
  const tbl = await q1(
    `SELECT TABLE_NAME, ENGINE, TABLE_ROWS,
            ROUND((DATA_LENGTH + INDEX_LENGTH) / 1024, 1) AS size_kb,
            DATA_LENGTH, INDEX_LENGTH, AUTO_INCREMENT, TABLE_COMMENT
     FROM information_schema.TABLES
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = ?`,
    [name],
  );
  if (!tbl) throw notFound(`数据表不存在：${name}`);

  const columns = await q(
    `SELECT COLUMN_NAME AS name,
            COLUMN_TYPE AS colType,
            DATA_TYPE AS dataType,
            IS_NULLABLE AS nullable,
            COLUMN_KEY AS colKey,
            COLUMN_DEFAULT AS defaultVal,
            EXTRA AS extra,
            COLUMN_COMMENT AS comment
     FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = ?
     ORDER BY ORDINAL_POSITION ASC`,
    [name],
  );
  const pk = columns.find((c) => c.colKey === 'PRI')?.name || null;
  return { tbl, columns, pk };
}

/** GET /api/db/overview —— 数据库概览与全部数据表列表 */
router.get('/db/overview', wrap(async (req, res) => {
  const [meta, tables] = await Promise.all([
    q1('SELECT DATABASE() AS dbName, VERSION() AS version'),
    q(
      `SELECT TABLE_NAME AS name,
              ENGINE AS engine,
              TABLE_ROWS AS approxRows,
              ROUND((DATA_LENGTH + INDEX_LENGTH) / 1024, 1) AS sizeKb,
              ROUND(DATA_LENGTH / 1024, 1) AS dataKb,
              ROUND(INDEX_LENGTH / 1024, 1) AS indexKb,
              AUTO_INCREMENT AS autoIncrement,
              TABLE_COMMENT AS comment
       FROM information_schema.TABLES
       WHERE TABLE_SCHEMA = DATABASE()
       ORDER BY TABLE_NAME ASC`,
    ),
  ]);

  // 实时精准计数（表数量仅 8 张且均走主键索引，极快）
  const enriched = await Promise.all(
    tables.map(async (t) => {
      const cnt = await q1(`SELECT COUNT(*) AS n FROM ${quoteId(t.name)}`).catch(() => null);
      const info = TABLE_META[t.name] || {
        label: t.comment || t.name,
        group: t.name.startsWith('ds_') ? 'dataset' : 'realtime',
        timeCol: null,
      };
      return {
        name: t.name,
        label: info.label,
        group: info.group,
        timeCol: info.timeCol,
        engine: t.engine,
        rows: Number(cnt?.n ?? t.approxRows ?? 0),
        sizeKb: Number(t.sizeKb ?? 0),
        dataKb: Number(t.dataKb ?? 0),
        indexKb: Number(t.indexKb ?? 0),
        autoIncrement: t.autoIncrement ? Number(t.autoIncrement) : null,
        comment: t.comment || '',
      };
    }),
  );

  // 按分组与常用顺序排序
  const order = Object.keys(TABLE_META);
  enriched.sort((a, b) => {
    const ia = order.indexOf(a.name);
    const ib = order.indexOf(b.name);
    if (ia !== -1 && ib !== -1) return ia - ib;
    if (ia !== -1) return -1;
    if (ib !== -1) return 1;
    return a.name.localeCompare(b.name);
  });

  const totalRows = enriched.reduce((acc, t) => acc + t.rows, 0);
  const totalSizeKb = Math.round(enriched.reduce((acc, t) => acc + t.sizeKb, 0) * 10) / 10;

  res.json({
    ok: true,
    database: meta?.dbName ?? null,
    version: meta?.version ?? null,
    tableCount: enriched.length,
    totalRows,
    totalSizeKb,
    tables: enriched,
  });
}));

/** GET /api/db/tables/:table/rows —— 分页浏览数据与表结构 */
router.get('/db/tables/:table/rows', wrap(async (req, res) => {
  const { tbl, columns, pk } = await resolveTable(req.params.table);
  const colNames = new Set(columns.map((c) => c.name));

  const page = toInt(req.query.page, 1, { min: 1 });
  const pageSize = toInt(req.query.pageSize, 25, { min: 1, max: 100 });
  const sortByRaw = String(req.query.sortBy || pk || columns[0]?.name || '');
  const sortBy = colNames.has(sortByRaw) ? sortByRaw : (pk || columns[0]?.name);
  const sortDir = String(req.query.sortDir || 'desc').toLowerCase() === 'asc' ? 'ASC' : 'DESC';
  const kw = String(req.query.q || '').trim().slice(0, 64);

  const whereParts = [];
  const params = [];
  if (kw) {
    // 仅在字符 / 枚举 / 整数列做模糊搜索，避免大 JSON 扫描拖慢
    const searchable = columns
      .filter((c) => ['varchar', 'char', 'text', 'enum', 'bigint', 'int', 'tinyint'].includes(c.dataType))
      .slice(0, 12);
    if (searchable.length) {
      const like = `%${kw}%`;
      whereParts.push(`(${searchable.map((c) => `CAST(${quoteId(c.name)} AS CHAR) LIKE ?`).join(' OR ')})`);
      for (let i = 0; i < searchable.length; i += 1) params.push(like);
    }
  }

  const whereSql = whereParts.length ? `WHERE ${whereParts.join(' AND ')}` : '';
  const tableSql = quoteId(tbl.TABLE_NAME);
  const orderSql = sortBy ? `ORDER BY ${quoteId(sortBy)} ${sortDir}` : '';

  const totalRow = await q1(`SELECT COUNT(*) AS n FROM ${tableSql} ${whereSql}`, params);
  const total = Number(totalRow?.n ?? 0);
  const rows = await q(
    `SELECT * FROM ${tableSql} ${whereSql} ${orderSql} LIMIT ? OFFSET ?`,
    [...params, pageSize, (page - 1) * pageSize],
  );

  const info = TABLE_META[tbl.TABLE_NAME] || { label: tbl.TABLE_COMMENT || tbl.TABLE_NAME, group: 'realtime', timeCol: null };

  res.json({
    ok: true,
    table: tbl.TABLE_NAME,
    label: info.label,
    timeCol: info.timeCol,
    pk,
    columns,
    page,
    pageSize,
    total,
    totalPages: Math.max(1, Math.ceil(total / pageSize)),
    sortBy,
    sortDir: sortDir.toLowerCase(),
    rows,
  });
}));

/** PATCH /api/db/tables/:table/rows/:id —— 安全更新单行字段（需 Token） */
router.patch('/db/tables/:table/rows/:id', wrap(async (req, res) => {
  const { tbl, columns, pk } = await resolveTable(req.params.table);
  if (!pk) throw badRequest('该表缺少主键，禁止单行更新');
  const rowId = String(req.params.id || '').trim();
  if (!rowId) throw badRequest('缺少主键 id');

  const body = req.body || {};
  const colMap = new Map(columns.map((c) => [c.name, c]));
  const sets = [];
  const params = [];

  for (const [k, rawVal] of Object.entries(body)) {
    if (k === pk || !colMap.has(k)) continue;
    const col = colMap.get(k);
    let val = rawVal;
    if (val === '' && col.nullable === 'YES') {
      val = null;
    } else if (col.dataType === 'json' && val !== null && typeof val === 'object') {
      val = JSON.stringify(val);
    }
    sets.push(`${quoteId(k)} = ?`);
    params.push(val);
  }
  if (!sets.length) throw badRequest('没有可更新的列');

  params.push(rowId);
  const tableSql = quoteId(tbl.TABLE_NAME);
  const r = await q(`UPDATE ${tableSql} SET ${sets.join(', ')} WHERE ${quoteId(pk)} = ? LIMIT 1`, params);
  if (!r.affectedRows) throw notFound('未找到目标记录或数据未发生变化');
  const updated = await q1(`SELECT * FROM ${tableSql} WHERE ${quoteId(pk)} = ?`, [rowId]);
  res.json({ ok: true, row: updated });
}));

/** DELETE /api/db/tables/:table/rows/:id —— 按主键删除单行（需 Token） */
router.delete('/db/tables/:table/rows/:id', wrap(async (req, res) => {
  const { tbl, pk } = await resolveTable(req.params.table);
  if (!pk) throw badRequest('该表缺少主键，禁止单行删除');
  const rowId = String(req.params.id || '').trim();
  if (!rowId) throw badRequest('缺少主键 id');

  const tableSql = quoteId(tbl.TABLE_NAME);
  const r = await q(`DELETE FROM ${tableSql} WHERE ${quoteId(pk)} = ? LIMIT 1`, [rowId]);
  if (!r.affectedRows) throw notFound('目标记录不存在');
  res.json({ ok: true, deletedId: rowId, affectedRows: r.affectedRows });
}));

/** POST /api/db/tables/:table/prune —— 按保留天数清理历史数据，或二次确认清空表（需 Token） */
router.post('/db/tables/:table/prune', wrap(async (req, res) => {
  const { tbl, columns } = await resolveTable(req.params.table);
  const body = req.body || {};
  const mode = String(body.mode || 'older_than');
  const tableSql = quoteId(tbl.TABLE_NAME);

  if (mode === 'clear_all') {
    if (String(body.confirmTable || '').trim() !== tbl.TABLE_NAME) {
      throw badRequest(`清空表必须准确输入表名确认：${tbl.TABLE_NAME}`);
    }
    const r = await q(`DELETE FROM ${tableSql}`);
    return res.json({ ok: true, mode, affectedRows: r.affectedRows });
  }

  const days = toInt(body.days, null, { min: 1, max: 3650 });
  if (!days) throw badRequest('days 必须为 1–3650 之间的整数');
  const info = TABLE_META[tbl.TABLE_NAME];
  const timeCol = info?.timeCol;
  if (!timeCol || !columns.some((c) => c.name === timeCol)) {
    throw badRequest(`数据表 ${tbl.TABLE_NAME} 不支持按时间列清理`);
  }
  const cutoffMs = Date.now() - days * 86400 * 1000;
  const r = await q(`DELETE FROM ${tableSql} WHERE ${quoteId(timeCol)} < ?`, [cutoffMs]);
  return res.json({ ok: true, mode, days, cutoffMs, affectedRows: r.affectedRows });
}));

/**
 * POST /api/db/query —— 安全只读 SQL 查询台（需 Token）
 * 严格限定单条 SELECT / SHOW / DESCRIBE / EXPLAIN，禁止任何写操作与多语句。
 */
const FORBIDDEN_SQL = /\b(INSERT|UPDATE|DELETE|DROP|ALTER|TRUNCATE|CREATE|REPLACE|GRANT|REVOKE|RENAME|CALL|LOAD|OUTFILE|DUMPFILE|INTO\s+OUTFILE|HANDLER|LOCK|UNLOCK|SET)\b/i;

router.post('/db/query', wrap(async (req, res) => {
  const rawSql = String(req.body?.sql || '').trim();
  if (!rawSql) throw badRequest('请输入 SQL 语句');
  if (rawSql.length > 4000) throw badRequest('SQL 长度上限 4000 字符');

  // 去掉末尾单个分号后，不允许再出现分号或注释绕过
  const cleaned = rawSql.replace(/;\s*$/, '').trim();
  if (cleaned.includes(';') || /--|\/\*|\*\//.test(cleaned)) {
    throw badRequest('只读查询台仅允许单条 SQL，不支持分号拼接或注释');
  }
  if (!/^(SELECT|SHOW|DESCRIBE|DESC|EXPLAIN)\b/i.test(cleaned)) {
    throw badRequest('仅允许执行只读查询（SELECT / SHOW / DESCRIBE / EXPLAIN）');
  }
  if (FORBIDDEN_SQL.test(cleaned)) {
    throw badRequest('检测到禁止关键字，只读查询台不允许写或导出操作');
  }

  // 对无 LIMIT 的 SELECT 自动追加安全上限 200 行
  let execSql = cleaned;
  if (/^SELECT\b/i.test(cleaned) && !/\bLIMIT\b/i.test(cleaned)) {
    execSql = `${cleaned} LIMIT 200`;
  }

  const started = Date.now();
  const rows = await q(execSql);
  const elapsedMs = Date.now() - started;
  const list = Array.isArray(rows) ? rows.slice(0, 200) : [];
  const columns = list.length ? Object.keys(list[0]) : [];

  res.json({
    ok: true,
    elapsedMs,
    rowCount: list.length,
    truncated: Array.isArray(rows) && rows.length > 200,
    columns,
    rows: list,
  });
}));

/** GET /api/db/tables/:table/export.csv —— 导出单表 CSV（上限 50000 行） */
router.get('/db/tables/:table/export.csv', wrap(async (req, res) => {
  const { tbl, columns, pk } = await resolveTable(req.params.table);
  const colList = columns.map((c) => c.name);
  const orderSql = pk ? `ORDER BY ${quoteId(pk)} DESC` : '';
  const rows = await q(`SELECT * FROM ${quoteId(tbl.TABLE_NAME)} ${orderSql} LIMIT 50000`);

  res.setHeader('Content-Type', 'text/csv; charset=utf-8');
  res.setHeader('Content-Disposition', `attachment; filename="${tbl.TABLE_NAME}.csv"`);
  res.setHeader('Cache-Control', 'no-store');
  res.write('\uFEFF');
  res.write(`${colList.join(',')}\n`);
  let buf = '';
  for (const row of rows) {
    buf += `${colList.map((c) => csvCell(row[c])).join(',')}\n`;
    if (buf.length > 256 * 1024) {
      res.write(buf);
      buf = '';
    }
  }
  if (buf) res.write(buf);
  res.end();
}));

export default router;
