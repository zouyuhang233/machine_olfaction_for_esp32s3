import crypto from 'node:crypto';

/** 生产环境由 relay.env 提供；缺失时进程仍可启动，但写接口返回 503。 */
export const DATASET_TOKEN = String(process.env.DATASET_TOKEN || '').trim();

export const tokenConfigured = () => DATASET_TOKEN.length > 0;

function readToken(req) {
  const header = req.get?.('x-dataset-token');
  if (header) return String(header).trim();
  const auth = req.get?.('authorization');
  if (auth && /^bearer\s+/i.test(auth)) return auth.replace(/^bearer\s+/i, '').trim();
  return '';
}

function safeEqual(a, b) {
  const ab = Buffer.from(String(a), 'utf8');
  const bb = Buffer.from(String(b), 'utf8');
  if (ab.length !== bb.length || ab.length === 0) return false;
  return crypto.timingSafeEqual(ab, bb);
}

export function tokenOk(req) {
  if (!tokenConfigured()) return false;
  return safeEqual(readToken(req), DATASET_TOKEN);
}

/** 写接口守卫：POST / PATCH / DELETE 必须携带有效 X-Dataset-Token */
export function requireToken(req, res, next) {
  if (!tokenConfigured()) {
    return res.status(503).json({
      ok: false,
      error: 'DATASET_TOKEN 未配置，写接口已禁用',
      hint: '在 /opt/host-h5-relay/relay.env 中设置 DATASET_TOKEN 后重启 olfaction-portal.service',
    });
  }
  if (!tokenOk(req)) {
    return res.status(401).json({
      ok: false,
      error: 'X-Dataset-Token 无效或缺失',
      hint: '上位机上传时请携带请求头 X-Dataset-Token: <令牌>',
    });
  }
  return next();
}
