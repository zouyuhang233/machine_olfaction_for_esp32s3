import { useCallback, useEffect, useMemo, useState } from 'react';
import {
  ArrowDown, ArrowUp, ChevronLeft, ChevronRight, Database as DbIcon, Download, Eraser,
  HardDrive, KeyRound, Layers, Loader2, Lock, LogOut, Pencil, Play, RefreshCw, Search,
  ShieldCheck, Table2, Terminal, Trash2, X,
} from 'lucide-react';
import { ApiError, apiGet, apiSend, downloadWithToken } from '../lib/api';
import { useToken } from '../app/TokenContext';
import { useToast } from '../app/ToastContext';
import { SpotlightCard } from '../components/SpotlightCard';
import { fmtInt, fmtTime } from '../lib/format';

type DbTableSummary = {
  name: string;
  label: string;
  group: 'dataset' | 'realtime';
  timeCol: string | null;
  engine: string;
  rows: number;
  sizeKb: number;
  dataKb: number;
  indexKb: number;
  autoIncrement: number | null;
  comment: string;
};

type DbOverview = {
  ok: boolean;
  database: string | null;
  version: string | null;
  tableCount: number;
  totalRows: number;
  totalSizeKb: number;
  tables: DbTableSummary[];
};

type DbColumn = {
  name: string;
  colType: string;
  dataType: string;
  nullable: 'YES' | 'NO';
  colKey: string;
  defaultVal: string | null;
  extra: string;
  comment: string;
};

type TableRowsResp = {
  ok: boolean;
  table: string;
  label: string;
  timeCol: string | null;
  pk: string | null;
  columns: DbColumn[];
  page: number;
  pageSize: number;
  total: number;
  totalPages: number;
  sortBy: string;
  sortDir: 'asc' | 'desc';
  rows: Record<string, unknown>[];
};

type SqlResp = {
  ok: boolean;
  elapsedMs: number;
  rowCount: number;
  truncated: boolean;
  columns: string[];
  rows: Record<string, unknown>[];
};

const SQL_TEMPLATES = [
  {
    label: '最新 20 条遥测',
    sql: 'SELECT id, device_id, temp_c, humidity_pct, gas_kohm, co2_ppm, heat_stable, recorded_at FROM sensor_readings ORDER BY id DESC LIMIT 20',
  },
  {
    label: '科研批次统计',
    sql: 'SELECT b.id, b.batch_code, b.food_category, b.dataset_split, COUNT(s.id) AS samples FROM ds_batches b LEFT JOIN ds_samples s ON s.batch_id = b.id GROUP BY b.id ORDER BY b.id DESC LIMIT 50',
  },
  {
    label: '设备运行事件',
    sql: 'SELECT * FROM device_events ORDER BY id DESC LIMIT 30',
  },
  {
    label: '表空间分布',
    sql: 'SELECT TABLE_NAME, TABLE_ROWS, ROUND((DATA_LENGTH+INDEX_LENGTH)/1024, 1) AS size_kb FROM information_schema.TABLES WHERE TABLE_SCHEMA = DATABASE() ORDER BY size_kb DESC',
  },
] as const;

function fmtSize(kb: number): string {
  if (!Number.isFinite(kb)) return '--';
  if (kb >= 1024) return `${(kb / 1024).toFixed(2)} MB`;
  return `${kb.toFixed(1)} KB`;
}

function isTimestampCol(name: string, value: unknown): boolean {
  if (typeof value !== 'number') return false;
  if (value < 1_500_000_000_000 || value > 2_500_000_000_000) return false;
  return /(_at|time|since|seen|ms)$/i.test(name);
}

function formatCell(colName: string, value: unknown): { text: string; title?: string; muted?: boolean } {
  if (value === null || value === undefined) return { text: 'NULL', muted: true };
  if (typeof value === 'object') {
    const s = JSON.stringify(value);
    return { text: s.length > 48 ? `${s.slice(0, 48)}…` : s, title: s };
  }
  if (isTimestampCol(colName, value)) {
    return { text: fmtTime(value as number), title: String(value) };
  }
  const s = String(value);
  return { text: s.length > 56 ? `${s.slice(0, 56)}…` : s, title: s.length > 56 ? s : undefined };
}

export function DatabasePage() {
  const { hasToken, save, clear } = useToken();
  const toast = useToast();

  // 入口令牌门禁状态
  const [gateInput, setGateInput] = useState('');
  const [gateBusy, setGateBusy] = useState(false);
  const [gateError, setGateError] = useState<string | null>(null);
  const [verified, setVerified] = useState(false);

  const [overview, setOverview] = useState<DbOverview | null>(null);
  const [selectedTable, setSelectedTable] = useState<string>('sensor_readings');
  const [activeTab, setActiveTab] = useState<'rows' | 'schema' | 'sql'>('rows');

  const [tableData, setTableData] = useState<TableRowsResp | null>(null);
  const [loadingOverview, setLoadingOverview] = useState(true);
  const [loadingRows, setLoadingRows] = useState(false);

  const [page, setPage] = useState(1);
  const [pageSize, setPageSize] = useState(10);
  const [sortBy, setSortBy] = useState<string>('');
  const [sortDir, setSortDir] = useState<'asc' | 'desc'>('desc');
  const [search, setSearch] = useState('');
  const [debouncedSearch, setDebouncedSearch] = useState('');

  // 行编辑弹窗
  const [editingRow, setEditingRow] = useState<Record<string, unknown> | null>(null);
  const [editDraft, setEditDraft] = useState<Record<string, string>>({});
  const [savingRow, setSavingRow] = useState(false);

  // 清理维护弹窗
  const [pruneOpen, setPruneOpen] = useState(false);
  const [pruneDays, setPruneDays] = useState(30);
  const [clearConfirm, setClearConfirm] = useState('');
  const [pruning, setPruning] = useState(false);

  // SQL 查询台
  const [sqlText, setSqlText] = useState<string>(SQL_TEMPLATES[0].sql);
  const [sqlResult, setSqlResult] = useState<SqlResp | null>(null);
  const [sqlError, setSqlError] = useState<string | null>(null);
  const [runningSql, setRunningSql] = useState(false);

  useEffect(() => {
    const t = window.setTimeout(() => setDebouncedSearch(search.trim()), 260);
    return () => window.clearTimeout(t);
  }, [search]);

  const loadOverview = useCallback(async () => {
    if (!hasToken) return;
    setLoadingOverview(true);
    try {
      const res = await apiGet<DbOverview>('/db/overview');
      setVerified(true);
      setOverview(res);
      setSelectedTable((cur) => {
        if (res.tables.some((t) => t.name === cur)) return cur;
        return res.tables[0]?.name || '';
      });
    } catch (err) {
      if (err instanceof ApiError && (err.status === 401 || err.status === 503)) {
        setVerified(false);
        setOverview(null);
        if (err.status === 401) clear();
        setGateError(err.message);
      } else {
        toast.error('数据库概览加载失败', (err as Error).message);
      }
    } finally {
      setLoadingOverview(false);
    }
  }, [hasToken, clear, toast]);

  const loadRows = useCallback(async () => {
    if (!hasToken || !verified || !selectedTable) return;
    setLoadingRows(true);
    try {
      const res = await apiGet<TableRowsResp>(`/db/tables/${selectedTable}/rows`, {
        page,
        pageSize,
        sortBy: sortBy || undefined,
        sortDir,
        q: debouncedSearch || undefined,
      });
      setTableData(res);
    } catch (err) {
      if (err instanceof ApiError && err.status === 401) {
        setVerified(false);
        clear();
      } else {
        toast.error('读取数据表失败', (err as Error).message);
      }
    } finally {
      setLoadingRows(false);
    }
  }, [hasToken, verified, selectedTable, page, pageSize, sortBy, sortDir, debouncedSearch, clear, toast]);

  useEffect(() => {
    if (hasToken) {
      void loadOverview();
    } else {
      setVerified(false);
      setOverview(null);
      setTableData(null);
    }
  }, [hasToken, loadOverview]);

  useEffect(() => {
    if (verified) void loadRows();
  }, [verified, loadRows]);

  const submitGate = async (e: React.FormEvent) => {
    e.preventDefault();
    const val = gateInput.trim();
    if (!val) {
      setGateError('请输入访问令牌');
      return;
    }
    setGateBusy(true);
    setGateError(null);
    try {
      const ok = await save(val);
      if (ok) {
        setGateInput('');
        setVerified(true);
      } else {
        setGateError('令牌校验失败，请确认 X-Dataset-Token');
      }
    } finally {
      setGateBusy(false);
    }
  };

  const switchTable = (name: string) => {
    setSelectedTable(name);
    setPage(1);
    setSortBy('');
    setSortDir('desc');
    setSearch('');
    setDebouncedSearch('');
    if (activeTab === 'sql') setActiveTab('rows');
  };

  const toggleSort = (col: string) => {
    if (sortBy === col) {
      setSortDir((d) => (d === 'desc' ? 'asc' : 'desc'));
    } else {
      setSortBy(col);
      setSortDir('desc');
    }
    setPage(1);
  };

  const openEditor = (row: Record<string, unknown>) => {
    const draft: Record<string, string> = {};
    for (const col of tableData?.columns ?? []) {
      const v = row[col.name];
      if (v === null || v === undefined) draft[col.name] = '';
      else if (typeof v === 'object') draft[col.name] = JSON.stringify(v);
      else draft[col.name] = String(v);
    }
    setEditDraft(draft);
    setEditingRow(row);
  };

  const saveEdit = async () => {
    if (!editingRow || !tableData?.pk) return;

    const pkVal = editingRow[tableData.pk];
    const patch: Record<string, unknown> = {};
    for (const col of tableData.columns) {
      if (col.name === tableData.pk) continue;
      const orig = editingRow[col.name];
      const origStr = orig === null || orig === undefined ? '' : typeof orig === 'object' ? JSON.stringify(orig) : String(orig);
      const nextStr = editDraft[col.name] ?? '';
      if (nextStr !== origStr) {
        patch[col.name] = nextStr === '' && col.nullable === 'YES' ? null : nextStr;
      }
    }
    if (!Object.keys(patch).length) {
      setEditingRow(null);
      return;
    }

    setSavingRow(true);
    try {
      await apiSend('PATCH', `/db/tables/${tableData.table}/rows/${encodeURIComponent(String(pkVal))}`, patch);
      toast.success('记录已更新');
      setEditingRow(null);
      void loadRows();
    } catch (err) {
      toast.error('更新失败', (err as Error).message);
    } finally {
      setSavingRow(false);
    }
  };

  const deleteRow = async (row: Record<string, unknown>) => {
    if (!tableData?.pk) return;
    const pkVal = row[tableData.pk];
    if (!window.confirm(`确定删除 ${tableData.table} 中 ${tableData.pk} = ${pkVal} 的记录？`)) return;

    try {
      await apiSend('DELETE', `/db/tables/${tableData.table}/rows/${encodeURIComponent(String(pkVal))}`);
      toast.success(`已删除 #${pkVal}`);
      void loadRows();
      void loadOverview();
    } catch (err) {
      toast.error('删除失败', (err as Error).message);
    }
  };

  const runPrune = async (mode: 'older_than' | 'clear_all') => {
    if (!tableData) return;

    setPruning(true);
    try {
      const res = await apiSend<{ ok: boolean; affectedRows: number }>(
        'POST',
        `/db/tables/${tableData.table}/prune`,
        mode === 'clear_all'
          ? { mode: 'clear_all', confirmTable: clearConfirm.trim() }
          : { mode: 'older_than', days: pruneDays },
      );
      toast.success('清理完成', `已删除 ${fmtInt(res.affectedRows)} 条记录`);
      setPruneOpen(false);
      setClearConfirm('');
      void loadRows();
      void loadOverview();
    } catch (err) {
      toast.error('清理失败', (err as Error).message);
    } finally {
      setPruning(false);
    }
  };

  const runSql = async () => {
    setRunningSql(true);
    setSqlError(null);
    try {
      const res = await apiSend<SqlResp>('POST', '/db/query', { sql: sqlText });
      setSqlResult(res);
    } catch (err) {
      setSqlError((err as Error).message);
      setSqlResult(null);
    } finally {
      setRunningSql(false);
    }
  };

  const exportCsv = async (tableName: string) => {
    try {
      await downloadWithToken(`/db/tables/${tableName}/export.csv`, `${tableName}.csv`);
    } catch (err) {
      toast.error('导出失败', (err as Error).message);
    }
  };

  const datasetTables = useMemo(
    () => (overview?.tables ?? []).filter((t) => t.group === 'dataset'),
    [overview],
  );
  const realtimeTables = useMemo(
    () => (overview?.tables ?? []).filter((t) => t.group === 'realtime'),
    [overview],
  );
  const activeMeta = useMemo(
    () => overview?.tables.find((t) => t.name === selectedTable) ?? null,
    [overview, selectedTable],
  );

  // 未授权入口门禁：进入前需验证一次令牌，验证通过后页内所有操作畅行无阻
  if (!hasToken || (!verified && !loadingOverview)) {
    return (
      <div className="mx-auto flex min-h-[70vh] max-w-[1160px] items-center justify-center px-5 py-16 sm:px-6">
        <SpotlightCard accent="emerald" maxTilt={3} className="w-full max-w-[440px]" innerClassName="p-8">
          <div className="flex flex-col items-center text-center">
            <span className="flex h-12 w-12 items-center justify-center rounded-2xl border border-emerald/35 bg-emerald/12 text-emerald shadow-[0_0_24px_-6px_rgba(16,185,129,0.75)]">
              <Lock size={21} />
            </span>
            <h1 className="mt-5 text-[24px] font-semibold tracking-[-0.02em] text-ink">
              数据库管理验证
            </h1>
            <p className="mt-2 text-[13.5px] leading-6 text-muted">
              输入管理员访问令牌解锁数据库，进入后全部操作无需再次验证
            </p>
          </div>

          <form onSubmit={(e) => void submitGate(e)} className="mt-7 space-y-4">
            <div>
              <label htmlFor="db-gate-token" className="mb-1.5 flex items-center gap-1.5 text-[12px] text-faint">
                <KeyRound size={12} /> 访问令牌
              </label>
              <input
                id="db-gate-token"
                type="password"
                autoFocus
                autoComplete="off"
                value={gateInput}
                onChange={(e) => setGateInput(e.target.value)}
                placeholder="输入 X-Dataset-Token"
                className="field font-mono h-11 rounded-xl px-3.5 text-[13px]"
              />
            </div>

            {gateError ? (
              <div className="rounded-xl border border-rose/30 bg-rose/10 px-3.5 py-2 text-[12px] text-rose">
                {gateError}
              </div>
            ) : null}

            <button
              type="submit"
              disabled={gateBusy}
              className="btn btn-primary btn-sheen h-11 w-full rounded-full text-[14px]"
            >
              {gateBusy ? <Loader2 size={15} className="animate-spin" /> : <ShieldCheck size={15} />}
              {gateBusy ? '验证中…' : '验证并进入数据库'}
            </button>
          </form>
        </SpotlightCard>
      </div>
    );
  }

  return (
    <div className="mx-auto max-w-[1160px] px-5 pb-16 pt-8 sm:px-6">
      {/* 页头 */}
      <div className="flex flex-wrap items-end justify-between gap-4">
        <div>
          <h1 className="text-[28px] font-semibold tracking-[-0.025em] text-ink sm:text-[32px]">
            数据库管理
          </h1>
          <p className="mt-1.5 text-[14px] text-muted">
            MySQL {overview?.database ?? 'olfaction_h5'} · 浏览表结构、在线维护与只读 SQL 检索
          </p>
        </div>

        <div className="flex items-center gap-2.5">
          <button
            type="button"
            onClick={() => {
              void loadOverview();
              void loadRows();
            }}
            className="btn h-9 rounded-full px-3.5 text-[12.5px]"
          >
            <RefreshCw size={13} className={loadingOverview || loadingRows ? 'animate-spin' : ''} />
            刷新
          </button>

          <button
            type="button"
            onClick={() => {
              clear();
              setVerified(false);
            }}
            className="btn btn-ghost h-9 rounded-full px-3 text-[12.5px]"
            title="退出锁定数据库"
          >
            <LogOut size={13} />
            锁定
          </button>
        </div>
      </div>

      {/* 顶部 4 张流光指标卡 */}
      <div className="mt-6 grid grid-cols-2 gap-4 lg:grid-cols-4">
        <SpotlightCard accent="emerald" maxTilt={3} innerClassName="px-5 py-4">
          <div className="flex items-center justify-between text-[12px] text-faint">
            <span>数据库实例</span>
            <DbIcon size={14} className="text-emerald" />
          </div>
          <div className="mt-2 truncate text-[20px] font-semibold text-ink">
            {overview?.database ?? '--'}
          </div>
          <div className="tnum mt-1 text-[11.5px] text-muted">
            MySQL {overview?.version ?? '--'}
          </div>
        </SpotlightCard>

        <SpotlightCard accent="cyan" maxTilt={3} innerClassName="px-5 py-4">
          <div className="flex items-center justify-between text-[12px] text-faint">
            <span>活跃数据表</span>
            <Table2 size={14} className="text-cyan" />
          </div>
          <div className="tnum mt-2 text-[22px] font-semibold text-ink">
            {overview ? `${overview.tableCount} 张` : '--'}
          </div>
          <div className="mt-1 text-[11.5px] text-muted">
            科研 {datasetTables.length} · 实时 {realtimeTables.length}
          </div>
        </SpotlightCard>

        <SpotlightCard accent="violet" maxTilt={3} innerClassName="px-5 py-4">
          <div className="flex items-center justify-between text-[12px] text-faint">
            <span>累计记录行</span>
            <Layers size={14} className="text-violet" />
          </div>
          <div className="tnum mt-2 text-[22px] font-semibold text-ink">
            {overview ? fmtInt(overview.totalRows) : '--'}
          </div>
          <div className="mt-1 text-[11.5px] text-muted">实时精准统计</div>
        </SpotlightCard>

        <SpotlightCard accent="amber" maxTilt={3} innerClassName="px-5 py-4">
          <div className="flex items-center justify-between text-[12px] text-faint">
            <span>占用存储</span>
            <HardDrive size={14} className="text-amber" />
          </div>
          <div className="tnum mt-2 text-[22px] font-semibold text-ink">
            {overview ? fmtSize(overview.totalSizeKb) : '--'}
          </div>
          <div className="mt-1 text-[11.5px] text-muted">数据 + 索引总量</div>
        </SpotlightCard>
      </div>

      {/* 主体：左侧表目录 + 右侧数据工作台 */}
      <div className="mt-6 grid grid-cols-1 gap-5 lg:grid-cols-12">
        {/* 左：分组表目录 */}
        <aside className="lg:col-span-3">
          <div className="glass-3d rounded-[22px] p-3.5">
            {[
              { title: '实时终端库', list: realtimeTables },
              { title: '科研数据集', list: datasetTables },
            ].map((grp) => (
              <div key={grp.title} className="mb-4 last:mb-0">
                <div className="px-2.5 pb-1.5 text-[11.5px] font-medium text-faint">
                  {grp.title}
                </div>
                <div className="space-y-1">
                  {grp.list.map((t) => {
                    const active = selectedTable === t.name;
                    return (
                      <button
                        key={t.name}
                        type="button"
                        onClick={() => switchTable(t.name)}
                        className={`flex w-full items-center justify-between gap-2 rounded-xl px-3 py-2 text-left transition ${
                          active
                            ? 'border border-emerald/35 bg-emerald/[0.12] text-ink'
                            : 'border border-transparent text-muted hover:bg-line/[0.05] hover:text-ink'
                        }`}
                      >
                        <div className="min-w-0">
                          <div className="truncate text-[13px] font-medium">{t.label}</div>
                          <div className="font-mono truncate text-[11px] text-faint">{t.name}</div>
                        </div>
                        <div className="shrink-0 text-right">
                          <div className="tnum text-[12px] font-medium text-ink">{fmtInt(t.rows)}</div>
                          <div className="tnum text-[10.5px] text-faint">{fmtSize(t.sizeKb)}</div>
                        </div>
                      </button>
                    );
                  })}
                </div>
              </div>
            ))}
          </div>
        </aside>

        {/* 右：数据浏览 / 表结构 / SQL 查询台 */}
        <section className="min-w-0 lg:col-span-9">
          <div className="glass-3d overflow-hidden rounded-[22px]">
            {/* 顶部标签栏 + 操作 */}
            <div className="flex flex-wrap items-center justify-between gap-3 border-b border-line/[0.08] px-5 py-3.5">
              <div className="flex items-center gap-3">
                <div className="inline-flex items-center gap-1 rounded-full border border-line/10 bg-canvas/55 p-1">
                  {[
                    { id: 'rows' as const, label: '数据浏览' },
                    { id: 'schema' as const, label: '表结构' },
                    { id: 'sql' as const, label: 'SQL 查询' },
                  ].map((tab) => (
                    <button
                      key={tab.id}
                      type="button"
                      onClick={() => setActiveTab(tab.id)}
                      className={`rounded-full px-3.5 py-1 text-[12.5px] transition ${
                        activeTab === tab.id
                          ? 'bg-line/[0.14] font-medium text-ink'
                          : 'text-muted hover:text-ink'
                      }`}
                    >
                      {tab.label}
                    </button>
                  ))}
                </div>

                {activeMeta && activeTab !== 'sql' ? (
                  <span className="font-mono hidden text-[12px] text-faint sm:inline">
                    {activeMeta.name}
                  </span>
                ) : null}
              </div>

              {activeTab === 'rows' && tableData ? (
                <div className="flex flex-wrap items-center gap-2">
                  <button
                    type="button"
                    onClick={() => void exportCsv(tableData.table)}
                    className="btn h-8 rounded-full px-3 text-[12px]"
                  >
                    <Download size={13} />
                    导出 CSV
                  </button>
                  <button
                    type="button"
                    onClick={() => {
                      setClearConfirm('');
                      setPruneOpen(true);
                    }}
                    className="btn h-8 rounded-full border-rose/25 px-3 text-[12px] text-rose hover:border-rose/50 hover:bg-rose/10"
                  >
                    <Eraser size={13} />
                    清理
                  </button>
                </div>
              ) : null}
            </div>

            {/* ================= 视图 1：数据浏览 ================= */}
            {activeTab === 'rows' ? (
              <div>
                {/* 搜索栏 */}
                <div className="flex flex-wrap items-center justify-between gap-3 border-b border-line/[0.06] px-5 py-3">
                  <div className="relative min-w-[200px] flex-1">
                    <Search size={14} className="pointer-events-none absolute left-3 top-1/2 -translate-y-1/2 text-faint" />
                    <input
                      className="field rounded-full pl-9"
                      placeholder={`在 ${selectedTable} 中搜索关键字…`}
                      value={search}
                      onChange={(e) => {
                        setSearch(e.target.value);
                        setPage(1);
                      }}
                    />
                  </div>
                  <div className="tnum flex items-center gap-2 text-[12px] text-muted">
                    <span>共 {fmtInt(tableData?.total ?? 0)} 行</span>
                    <select
                      className="field h-8 w-auto min-w-[88px] rounded-full text-[12px]"
                      value={pageSize}
                      onChange={(e) => {
                        setPageSize(Number(e.target.value));
                        setPage(1);
                      }}
                    >
                      <option value={10}>10 行/页</option>
                      <option value={25}>25 行/页</option>
                      <option value={50}>50 行/页</option>
                    </select>
                  </div>
                </div>

                {/* 数据表格 */}
                <div className="overflow-x-auto">
                  {loadingRows && !tableData ? (
                    <div className="py-16 text-center text-[13px] text-faint">正在读取数据…</div>
                  ) : !tableData || tableData.rows.length === 0 ? (
                    <div className="py-16 text-center text-[13px] text-faint">当前表暂无匹配记录</div>
                  ) : (
                    <table className="w-full border-collapse text-left text-[12.5px]">
                      <thead>
                        <tr className="border-b border-line/[0.08] bg-canvas/45">
                          {tableData.columns.map((col) => {
                            const sorted = tableData.sortBy === col.name;
                            return (
                              <th
                                key={col.name}
                                className="whitespace-nowrap px-3.5 py-2.5 font-medium text-faint"
                              >
                                <button
                                  type="button"
                                  onClick={() => toggleSort(col.name)}
                                  className="inline-flex items-center gap-1 transition hover:text-ink"
                                >
                                  <span>{col.name}</span>
                                  {sorted ? (
                                    tableData.sortDir === 'asc' ? <ArrowUp size={11} className="text-emerald" /> : <ArrowDown size={11} className="text-emerald" />
                                  ) : null}
                                </button>
                              </th>
                            );
                          })}
                          {tableData.pk ? (
                            <th className="sticky right-0 whitespace-nowrap border-l border-line/[0.08] bg-panel/95 px-3.5 py-2.5 text-right font-medium text-faint shadow-[-10px_0_16px_-12px_rgba(0,0,0,0.2)]">
                              操作
                            </th>
                          ) : null}
                        </tr>
                      </thead>
                      <tbody className="divide-y divide-line/[0.06]">
                        {tableData.rows.map((row, rIdx) => (
                          <tr key={String(tableData.pk ? row[tableData.pk] : rIdx)} className="transition hover:bg-line/[0.035]">
                            {tableData.columns.map((col) => {
                              const cell = formatCell(col.name, row[col.name]);
                              return (
                                <td
                                  key={col.name}
                                  title={cell.title}
                                  className={`tnum max-w-[240px] truncate whitespace-nowrap px-3.5 py-2.5 ${
                                    cell.muted ? 'text-faint/60 italic' : 'text-ink/90'
                                  }`}
                                >
                                  {cell.text}
                                </td>
                              );
                            })}
                            {tableData.pk ? (
                              <td className="sticky right-0 whitespace-nowrap border-l border-line/[0.08] bg-panel/95 px-3 py-2 text-right shadow-[-10px_0_16px_-12px_rgba(0,0,0,0.2)]">
                                <div className="inline-flex items-center gap-1">
                                  <button
                                    type="button"
                                    onClick={() => openEditor(row)}
                                    className="rounded-lg p-1.5 text-muted transition hover:bg-line/[0.08] hover:text-ink"
                                    title="编辑记录"
                                  >
                                    <Pencil size={13} />
                                  </button>
                                  <button
                                    type="button"
                                    onClick={() => void deleteRow(row)}
                                    className="rounded-lg p-1.5 text-muted transition hover:bg-rose/15 hover:text-rose"
                                    title="删除记录"
                                  >
                                    <Trash2 size={13} />
                                  </button>
                                </div>
                              </td>
                            ) : null}
                          </tr>
                        ))}
                      </tbody>
                    </table>
                  )}
                </div>

                {/* 分页条 */}
                {tableData && tableData.totalPages > 1 ? (
                  <div className="flex items-center justify-between border-t border-line/[0.07] px-5 py-3 text-[12px] text-muted">
                    <span className="tnum">
                      第 {tableData.page} / {tableData.totalPages} 页
                    </span>
                    <div className="flex items-center gap-1.5">
                      <button
                        type="button"
                        disabled={page <= 1}
                        onClick={() => setPage((p) => Math.max(1, p - 1))}
                        className="btn h-8 rounded-full px-3 text-[12px]"
                      >
                        <ChevronLeft size={14} /> 上一页
                      </button>
                      <button
                        type="button"
                        disabled={page >= tableData.totalPages}
                        onClick={() => setPage((p) => Math.min(tableData.totalPages, p + 1))}
                        className="btn h-8 rounded-full px-3 text-[12px]"
                      >
                        下一页 <ChevronRight size={14} />
                      </button>
                    </div>
                  </div>
                ) : null}
              </div>
            ) : null}

            {/* ================= 视图 2：表结构 ================= */}
            {activeTab === 'schema' ? (
              <div className="overflow-x-auto">
                <table className="w-full border-collapse text-left text-[13px]">
                  <thead>
                    <tr className="border-b border-line/[0.08] bg-canvas/45 text-[12px] text-faint">
                      <th className="px-5 py-3 font-medium">字段名</th>
                      <th className="px-4 py-3 font-medium">数据类型</th>
                      <th className="px-4 py-3 font-medium">键 / 约束</th>
                      <th className="px-4 py-3 font-medium">默认值</th>
                      <th className="px-4 py-3 font-medium">说明</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-line/[0.06]">
                    {(tableData?.columns ?? []).map((col) => (
                      <tr key={col.name} className="hover:bg-line/[0.03]">
                        <td className="font-mono whitespace-nowrap px-5 py-2.5 font-medium text-ink">
                          {col.name}
                        </td>
                        <td className="font-mono whitespace-nowrap px-4 py-2.5 text-[12px] text-cyan">
                          {col.colType}
                        </td>
                        <td className="whitespace-nowrap px-4 py-2.5 text-[11.5px]">
                          <div className="flex items-center gap-1.5">
                            {col.colKey === 'PRI' ? <span className="chip border-emerald/35 bg-emerald/12 text-emerald">PK</span> : null}
                            {col.colKey === 'UNI' ? <span className="chip border-cyan/35 bg-cyan/12 text-cyan">UNIQUE</span> : null}
                            {col.colKey === 'MUL' ? <span className="chip">INDEX</span> : null}
                            <span className="text-faint">{col.nullable === 'YES' ? '可空' : '非空'}</span>
                          </div>
                        </td>
                        <td className="font-mono whitespace-nowrap px-4 py-2.5 text-[12px] text-muted">
                          {col.defaultVal ?? (col.extra.includes('auto_increment') ? 'AUTO' : '--')}
                        </td>
                        <td className="px-4 py-2.5 text-[12.5px] text-muted">{col.comment || '--'}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            ) : null}

            {/* ================= 视图 3：只读 SQL 查询台 ================= */}
            {activeTab === 'sql' ? (
              <div className="p-5">
                <div className="flex flex-wrap items-center gap-2">
                  <span className="inline-flex items-center gap-1.5 text-[12px] text-faint">
                    <Terminal size={13} /> 快捷查询
                  </span>
                  {SQL_TEMPLATES.map((tpl) => (
                    <button
                      key={tpl.label}
                      type="button"
                      onClick={() => setSqlText(tpl.sql)}
                      className="rounded-full border border-line/12 bg-canvas/55 px-3 py-1 text-[12px] text-muted transition hover:border-emerald/40 hover:text-ink"
                    >
                      {tpl.label}
                    </button>
                  ))}
                </div>

                <textarea
                  value={sqlText}
                  onChange={(e) => setSqlText(e.target.value)}
                  onKeyDown={(e) => {
                    if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') {
                      e.preventDefault();
                      void runSql();
                    }
                  }}
                  rows={4}
                  spellCheck={false}
                  className="font-mono mt-3 w-full rounded-2xl border border-line/12 bg-canvas/70 p-4 text-[12.5px] leading-6 text-ink outline-none transition focus:border-emerald/50"
                  placeholder="输入只读 SELECT / SHOW / DESCRIBE 语句（Ctrl + Enter 执行）"
                />

                <div className="mt-3 flex flex-wrap items-center justify-between gap-3">
                  <span className="text-[12px] text-faint">
                    安全只读模式 · 最多返回 200 行 · Ctrl + Enter 执行
                  </span>
                  <button
                    type="button"
                    disabled={runningSql}
                    onClick={() => void runSql()}
                    className="btn btn-primary btn-sheen h-9 rounded-full px-5 text-[13px]"
                  >
                    <Play size={13} />
                    {runningSql ? '执行中…' : '执行查询'}
                  </button>
                </div>

                {sqlError ? (
                  <div className="mt-4 rounded-xl border border-rose/30 bg-rose/10 px-4 py-2.5 text-[12.5px] text-rose">
                    {sqlError}
                  </div>
                ) : null}

                {sqlResult ? (
                  <div className="mt-5 overflow-hidden rounded-2xl border border-line/[0.08]">
                    <div className="tnum flex items-center justify-between border-b border-line/[0.07] bg-canvas/50 px-4 py-2 text-[12px] text-muted">
                      <span>
                        返回 {sqlResult.rowCount} 行{sqlResult.truncated ? '（已截断至 200 行）' : ''}
                      </span>
                      <span>耗时 {sqlResult.elapsedMs} ms</span>
                    </div>
                    <div className="max-h-[420px] overflow-auto">
                      {sqlResult.columns.length === 0 ? (
                        <div className="py-10 text-center text-[12.5px] text-faint">查询结果为空</div>
                      ) : (
                        <table className="w-full border-collapse text-left text-[12px]">
                          <thead>
                            <tr className="border-b border-line/[0.08] bg-canvas/35 text-faint">
                              {sqlResult.columns.map((c) => (
                                <th key={c} className="whitespace-nowrap px-3.5 py-2 font-medium">{c}</th>
                              ))}
                            </tr>
                          </thead>
                          <tbody className="divide-y divide-line/[0.06]">
                            {sqlResult.rows.map((r, i) => (
                              <tr key={i} className="hover:bg-line/[0.03]">
                                {sqlResult.columns.map((c) => {
                                  const cell = formatCell(c, r[c]);
                                  return (
                                    <td
                                      key={c}
                                      title={cell.title}
                                      className={`tnum max-w-[260px] truncate whitespace-nowrap px-3.5 py-2 ${
                                        cell.muted ? 'text-faint/60 italic' : 'text-ink/90'
                                      }`}
                                    >
                                      {cell.text}
                                    </td>
                                  );
                                })}
                              </tr>
                            ))}
                          </tbody>
                        </table>
                      )}
                    </div>
                  </div>
                ) : null}
              </div>
            ) : null}
          </div>
        </section>
      </div>

      {/* ================= 行编辑弹窗 ================= */}
      {editingRow && tableData ? (
        <div className="fixed inset-0 z-[80] flex items-center justify-center p-4">
          <div className="absolute inset-0 bg-black/60 backdrop-blur-sm" onClick={() => setEditingRow(null)} />
          <div className="glass-3d relative flex max-h-[82vh] w-full max-w-[540px] flex-col overflow-hidden rounded-3xl">
            <div className="flex items-center justify-between border-b border-line/[0.08] px-6 py-4">
              <div>
                <div className="text-[15px] font-semibold text-ink">编辑记录</div>
                <div className="font-mono mt-0.5 text-[11.5px] text-faint">
                  {tableData.table} · {tableData.pk} = {String(editingRow[tableData.pk ?? ''])}
                </div>
              </div>
              <button type="button" onClick={() => setEditingRow(null)} className="text-muted hover:text-ink">
                <X size={17} />
              </button>
            </div>

            <div className="flex-1 space-y-3 overflow-y-auto px-6 py-4">
              {tableData.columns.map((col) => {
                const isPk = col.name === tableData.pk;
                return (
                  <div key={col.name}>
                    <label className="mb-1 flex items-center justify-between text-[12px]">
                      <span className="font-mono font-medium text-ink">{col.name}</span>
                      <span className="text-[11px] text-faint">{col.colType}</span>
                    </label>
                    <input
                      disabled={isPk}
                      value={editDraft[col.name] ?? ''}
                      onChange={(e) => setEditDraft((prev) => ({ ...prev, [col.name]: e.target.value }))}
                      placeholder={col.nullable === 'YES' ? '留空为 NULL' : ''}
                      className="field font-mono text-[12.5px] disabled:opacity-55"
                    />
                  </div>
                );
              })}
            </div>

            <div className="flex justify-end gap-2.5 border-t border-line/[0.08] px-6 py-4">
              <button type="button" onClick={() => setEditingRow(null)} className="btn rounded-full px-4">
                取消
              </button>
              <button
                type="button"
                disabled={savingRow}
                onClick={() => void saveEdit()}
                className="btn btn-primary rounded-full px-5"
              >
                {savingRow ? '保存中…' : '保存修改'}
              </button>
            </div>
          </div>
        </div>
      ) : null}

      {/* ================= 数据清理维护弹窗 ================= */}
      {pruneOpen && tableData ? (
        <div className="fixed inset-0 z-[80] flex items-center justify-center p-4">
          <div className="absolute inset-0 bg-black/60 backdrop-blur-sm" onClick={() => setPruneOpen(false)} />
          <div className="glass-3d relative w-full max-w-[460px] rounded-3xl p-6">
            <div className="flex items-center justify-between">
              <div className="text-[16px] font-semibold text-ink">数据维护 · {tableData.table}</div>
              <button type="button" onClick={() => setPruneOpen(false)} className="text-muted hover:text-ink">
                <X size={17} />
              </button>
            </div>

            {tableData.timeCol ? (
              <div className="mt-5 rounded-2xl border border-line/10 bg-canvas/50 p-4">
                <div className="text-[13px] font-medium text-ink">按保留天数清理历史数据</div>
                <div className="mt-3 flex items-center gap-2.5">
                  <span className="text-[12.5px] text-muted">删除早于</span>
                  <input
                    type="number"
                    min={1}
                    max={3650}
                    value={pruneDays}
                    onChange={(e) => setPruneDays(Math.max(1, Number(e.target.value) || 1))}
                    className="field tnum h-8 w-20 text-center"
                  />
                  <span className="text-[12.5px] text-muted">天的记录</span>
                  <button
                    type="button"
                    disabled={pruning}
                    onClick={() => void runPrune('older_than')}
                    className="btn ml-auto h-8 rounded-full px-3.5 text-[12px]"
                  >
                    执行清理
                  </button>
                </div>
              </div>
            ) : null}

            <div className="mt-4 rounded-2xl border border-rose/25 bg-rose/[0.06] p-4">
              <div className="text-[13px] font-medium text-rose">危险操作：清空整张表</div>
              <p className="mt-1 text-[12px] text-muted">
                请输入表名 <span className="font-mono text-ink">{tableData.table}</span> 确认清空全部记录。
              </p>
              <div className="mt-3 flex items-center gap-2">
                <input
                  value={clearConfirm}
                  onChange={(e) => setClearConfirm(e.target.value)}
                  placeholder={tableData.table}
                  className="field font-mono h-9 flex-1 text-[12.5px]"
                />
                <button
                  type="button"
                  disabled={pruning || clearConfirm.trim() !== tableData.table}
                  onClick={() => void runPrune('clear_all')}
                  className="btn h-9 rounded-full border-rose/40 bg-rose/20 px-4 text-[12px] text-rose hover:bg-rose/30"
                >
                  确认清空
                </button>
              </div>
            </div>
          </div>
        </div>
      ) : null}
    </div>
  );
}
