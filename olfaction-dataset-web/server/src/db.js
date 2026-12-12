import mysql from 'mysql2/promise';

/**
 * MySQL 连接池。
 * 生产：由 systemd 的 EnvironmentFile=/opt/host-h5-relay/relay.env 注入 MYSQL_*。
 * 本地：server/.env（已被 .gitignore 忽略）。
 * 任何密码都不得出现在源码里。
 */
const DB = {
  host: process.env.MYSQL_HOST || '127.0.0.1',
  port: Number(process.env.MYSQL_PORT || 3306),
  user: process.env.MYSQL_USER || '',
  password: process.env.MYSQL_PASSWORD || '',
  database: process.env.MYSQL_DATABASE || 'olfaction_h5',
};

export const pool = mysql.createPool({
  ...DB,
  waitForConnections: true,
  connectionLimit: 8,
  queueLimit: 0,
  charset: 'utf8mb4_unicode_ci',
  connectTimeout: 8000,
  // 时间戳全部使用 BIGINT(ms)，按数值返回，避免时区/字符串歧义
  supportBigNumbers: true,
  bigNumberStrings: false,
  dateStrings: false,
  namedPlaceholders: false,
});

export const DB_META = { ...DB, password: undefined };

/** 查询多行 */
export async function q(sql, params = []) {
  const [rows] = await pool.query(sql, params);
  return rows;
}

/** 查询单行 */
export async function q1(sql, params = []) {
  const rows = await q(sql, params);
  return rows && rows.length ? rows[0] : null;
}

/** 写操作（返回 ResultSetHeader） */
export async function exec(sql, params = []) {
  const [r] = await pool.execute(sql, params);
  return r;
}

/** 事务包装：自动 commit / rollback / release */
export async function withTx(fn) {
  const conn = await pool.getConnection();
  try {
    await conn.beginTransaction();
    const out = await fn(conn);
    await conn.commit();
    return out;
  } catch (err) {
    try {
      await conn.rollback();
    } catch {
      /* ignore rollback failure */
    }
    throw err;
  } finally {
    conn.release();
  }
}

/** 健康检查：库可读即视为 ready */
export async function dbReady() {
  try {
    await q('SELECT 1');
    return true;
  } catch {
    return false;
  }
}

export async function dbInfo() {
  try {
    const row = await q1('SELECT DATABASE() AS db, VERSION() AS version');
    return { ok: true, database: row?.db ?? null, version: row?.version ?? null };
  } catch (err) {
    return { ok: false, database: DB.database, error: err.message };
  }
}
