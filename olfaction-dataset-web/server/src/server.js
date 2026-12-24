import 'dotenv/config';
import express from 'express';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { tokenOk, tokenConfigured } from './auth.js';
import { dbInfo, dbReady, pool, q1 } from './db.js';
import overviewRouter from './routes/overview.js';
import batchesRouter from './routes/batches.js';
import samplesRouter from './routes/samples.js';
import analyticsRouter from './routes/analytics.js';
import versionsRouter from './routes/versions.js';
import exportsRouter from './routes/exports.js';
import databaseRouter from './routes/database.js';
import { HttpError, nowMs, wrap } from './util.js';

const app = express();
const PORT = Number(process.env.PORT || 3016);
const HOST = process.env.HOST || '127.0.0.1';

app.disable('x-powered-by');
app.set('trust proxy', true);

/** 请求体：上传帧可能较大，JSON 上限 32MB；导入同理 */
app.use(express.json({ limit: '32mb' }));
app.use(express.urlencoded({ extended: false, limit: '2mb' }));

/** 极简访问日志（走 systemd journal 即可追溯） */
app.use((req, res, next) => {
  const started = Date.now();
  res.on('finish', () => {
    const ms = Date.now() - started;
    if (process.env.NODE_ENV !== 'test') {
      // eslint-disable-next-line no-console
      console.log(`${nowMs()} ${req.method} ${req.originalUrl} ${res.statusCode} ${ms}ms`);
    }
  });
  next();
});

app.get('/api/health', wrap(async (req, res) => {
  res.json({ ok: true, dbReady: await dbReady(), serverTime: Date.now() });
}));

/**
 * GET /api/ping —— 上位机连通性 + Token 校验探针
 * 不携带 Token 时 authOk=false，但接口仍返回 200，便于上位机区分「网络通」与「Token 对」。
 */
app.get('/api/ping', wrap(async (req, res) => {
  const ready = await dbReady();
  let counts = { totalBatches: null, totalSamples: null };
  if (ready) {
    const [b, s] = await Promise.all([
      q1('SELECT COUNT(*) AS n FROM ds_batches').catch(() => null),
      q1('SELECT COUNT(*) AS n FROM ds_samples').catch(() => null),
    ]);
    counts = { totalBatches: Number(b?.n ?? 0), totalSamples: Number(s?.n ?? 0) };
  }
  res.json({
    ok: true,
    service: 'olfaction-dataset-portal',
    version: '1.0.0',
    serverTime: Date.now(),
    dbReady: ready,
    authRequired: tokenConfigured(),
    authOk: tokenOk(req),
    ...counts,
  });
}));

const __dirname = path.dirname(fileURLToPath(import.meta.url));
export const UPLOADS_DIR = path.resolve(__dirname, '..', 'uploads');
fs.mkdirSync(path.join(UPLOADS_DIR, 'samples'), { recursive: true });
fs.mkdirSync(path.join(UPLOADS_DIR, 'csv'), { recursive: true });

app.use('/api/uploads', express.static(UPLOADS_DIR, { maxAge: '7d', fallthrough: true }));

app.use('/api', overviewRouter);
app.use('/api', batchesRouter);
app.use('/api', samplesRouter);
app.use('/api', analyticsRouter);
app.use('/api', versionsRouter);
app.use('/api', exportsRouter);
app.use('/api', databaseRouter);

/** 404 */
app.use('/api', (req, res) => {
  res.status(404).json({ ok: false, error: `未实现的接口：${req.method} ${req.originalUrl}` });
});

/** 统一错误处理：HttpError 用自带状态码；body-parser 等中间件的 4xx 原样透出，其余按 500 */
// eslint-disable-next-line no-unused-vars
app.use((err, req, res, next) => {
  const declared = Number.isInteger(err?.status ?? err?.statusCode) ? (err.status ?? err.statusCode) : null;
  const status = err instanceof HttpError
    ? err.status
    : (declared !== null && declared >= 400 && declared < 600 ? declared : 500);

  if (status >= 500) {
    // eslint-disable-next-line no-console
    console.error('[error]', req.method, req.originalUrl, err);
  }

  // 请求体解析类错误给一句人话，避免把解析器内部报错抛给上位机
  let message = err?.message || '服务内部错误';
  if (err?.type === 'entity.parse.failed') message = '请求体不是合法 JSON';
  else if (err?.type === 'entity.too.large') message = '请求体过大';
  else if (status >= 500) message = '服务内部错误';

  res.status(status).json({
    ok: false,
    error: message,
    details: err?.details ?? undefined,
  });
});

const server = app.listen(PORT, HOST, async () => {
  const info = await dbInfo();
  // eslint-disable-next-line no-console
  console.log(
    `[olfaction-dataset-portal] listening on http://${HOST}:${PORT} | db=${info.database} ` +
    `(${info.ok ? `MySQL ${info.version}` : `不可用: ${info.error}`}) | token=${tokenConfigured() ? '已配置' : '未配置（写接口禁用）'}`,
  );
});

function shutdown(sig) {
  // eslint-disable-next-line no-console
  console.log(`[olfaction-dataset-portal] ${sig} 收到，正在关闭…`);
  server.close(async () => {
    try {
      await pool.end();
    } catch (err) {
      // eslint-disable-next-line no-console
      console.error('[shutdown] pool.end failed', err);
    }
    process.exit(0);
  });
  setTimeout(() => process.exit(0), 8000).unref();
}
process.on('SIGTERM', () => shutdown('SIGTERM'));
process.on('SIGINT', () => shutdown('SIGINT'));

export default app;
