/* 数据序列与图表：折线图（canvas）＋ 设备卡上的气味羽流 */

import { METRICS } from './protocol.js';
import { clock, hhmm } from './dom.js';

export const RANGES = [
  { value: '1m', label: '1 分钟', ms: 60_000 },
  { value: '5m', label: '5 分钟', ms: 300_000 },
  { value: '1h', label: '1 小时', ms: 3_600_000 },
  { value: 'all', label: '全部', ms: 0 },
];

export function series(samples, metricKey, rangeMs = 0) {
  const field = METRICS[metricKey]?.field;
  if (!field) return [];
  const from = rangeMs ? Date.now() - rangeMs : 0;
  const points = [];
  for (const sample of samples) {
    const value = sample[field];
    if (Number.isFinite(value) && sample.t >= from) points.push({ t: sample.t, v: value });
  }
  return points;
}

export function stats(points) {
  if (!points.length) return { min: null, max: null, avg: null, count: 0, delta: null };
  let min = Infinity;
  let max = -Infinity;
  let sum = 0;
  for (const point of points) {
    if (point.v < min) min = point.v;
    if (point.v > max) max = point.v;
    sum += point.v;
  }
  const first = points[0];
  const last = points[points.length - 1];
  return {
    min,
    max,
    avg: sum / points.length,
    count: points.length,
    delta: last.v - first.v,
  };
}

function cssVar(name) {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

/* 让刻度落在整齐的数值上 */
function niceScale(min, max, target = 3) {
  if (!Number.isFinite(min) || !Number.isFinite(max)) return { lo: 0, hi: 1, step: 0.5 };
  let lo = min;
  let hi = max;
  if (hi - lo < 1e-9) {
    const pad = Math.max(Math.abs(hi) * 0.02, 0.4);
    lo -= pad;
    hi += pad;
  }
  const raw = (hi - lo) / target;
  const mag = 10 ** Math.floor(Math.log10(raw));
  const norm = raw / mag;
  const step = (norm <= 1 ? 1 : norm <= 2 ? 2 : norm <= 2.5 ? 2.5 : norm <= 5 ? 5 : 10) * mag;
  const start = Math.floor(lo / step) * step;
  const end = Math.ceil(hi / step) * step;
  return { lo: start, hi: end, step };
}

function decimalsFor(step) {
  if (!Number.isFinite(step) || step <= 0) return 1;
  const value = Math.ceil(-Math.log10(step));
  return Math.max(0, Math.min(3, value));
}

function formatTick(value, digits) {
  const abs = Math.abs(value);
  if (abs >= 1000) return value.toFixed(0);
  return value.toFixed(digits);
}

function downsample(points, max) {
  if (points.length <= max) return points;
  const stride = points.length / max;
  const out = [];
  for (let i = 0; i < max; i += 1) out.push(points[Math.floor(i * stride)]);
  out.push(points[points.length - 1]);
  return out;
}

/** 用二次贝塞尔穿过相邻点中点，得到无过冲的平滑折线 */
function traceSmooth(ctx, points) {
  const n = points.length;
  ctx.moveTo(points[0][0], points[0][1]);
  for (let i = 1; i < n - 1; i += 1) {
    const cx = (points[i][0] + points[i + 1][0]) / 2;
    const cy = (points[i][1] + points[i + 1][1]) / 2;
    ctx.quadraticCurveTo(points[i][0], points[i][1], cx, cy);
  }
  if (n > 1) ctx.lineTo(points[n - 1][0], points[n - 1][1]);
}

export class LineChart {
  constructor(canvas, { onScrub } = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.metricKey = 'gas';
    this.points = [];
    this.hover = null;
    this.onScrub = onScrub;
    this.frame = 0;
    this.width = 0;
    this.height = 0;
    this.dpr = 1;

    this.observer = new ResizeObserver(() => this.resize());
    this.observer.observe(canvas);
    this.resize();

    canvas.addEventListener('pointerdown', (event) => {
      this.dragging = true;
      canvas.setPointerCapture?.(event.pointerId);
      this.pointer(event);
    });
    canvas.addEventListener('pointermove', (event) => {
      if (!this.dragging && event.pointerType !== 'mouse') return;
      this.pointer(event);
    });
    const release = () => { this.dragging = false; };
    canvas.addEventListener('pointerup', release);
    canvas.addEventListener('pointercancel', release);
    canvas.addEventListener('pointerleave', () => {
      this.dragging = false;
      this.hover = null;
      this.schedule();
      this.onScrub?.(null);
    });
  }

  destroy() {
    this.observer.disconnect();
    cancelAnimationFrame(this.frame);
  }

  resize() {
    const rect = this.canvas.getBoundingClientRect();
    const dpr = Math.min(window.devicePixelRatio || 1, 3);
    if (!rect.width) return;
    this.width = rect.width;
    this.height = rect.height;
    this.dpr = dpr;
    this.canvas.width = Math.round(rect.width * dpr);
    this.canvas.height = Math.round(rect.height * dpr);
    this.schedule();
  }

  setMetric(key) {
    if (this.metricKey === key) return;
    this.metricKey = key;
    this.hover = null;
    this.schedule();
  }

  setPoints(points) {
    this.points = points;
    this.schedule();
  }

  schedule() {
    if (this.frame) return;
    this.frame = requestAnimationFrame(() => {
      this.frame = 0;
      this.draw();
    });
  }

  pointer(event) {
    const rect = this.canvas.getBoundingClientRect();
    this.hover = this.nearest(event.clientX - rect.left);
    this.schedule();
    this.onScrub?.(this.hover);
  }

  nearest(x) {
    if (!this.points.length) return null;
    const pad = this.padding();
    const plot = this.width - pad.left - pad.right;
    if (plot <= 0) return null;
    const ratio = Math.min(1, Math.max(0, (x - pad.left) / plot));
    const index = Math.round(ratio * (this.points.length - 1));
    return this.points[index] || null;
  }

  padding() {
    return { left: 46, right: 14, top: 16, bottom: 26 };
  }

  draw() {
    const ctx = this.ctx;
    if (!ctx || !this.width) return;
    const { width, height, dpr } = this;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, width, height);
    const meta = METRICS[this.metricKey] || METRICS.gas;
    const accent = cssVar(meta.color) || '#30D158';
    const label = cssVar('--label-2') || 'rgba(235,235,245,.6)';
    const sep = cssVar('--sep') || 'rgba(84,84,88,.6)';
    const pad = this.padding();
    const plotW = width - pad.left - pad.right;
    const plotH = height - pad.top - pad.bottom;
    if (plotW <= 0 || plotH <= 0) return;

    const points = this.points;
    if (points.length < 2) {
      ctx.strokeStyle = sep;
      ctx.setLineDash([3, 4]);
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(pad.left, pad.top + plotH / 2);
      ctx.lineTo(pad.left + plotW, pad.top + plotH / 2);
      ctx.stroke();
      ctx.setLineDash([]);
      return;
    }

    const values = points.map((point) => point.v);
    const { lo, hi, step } = niceScale(Math.min(...values), Math.max(...values));
    const digits = decimalsFor(step);
    const span = hi - lo || 1;
    const xOf = (index) => pad.left + (index / (points.length - 1)) * plotW;
    const yOf = (value) => pad.top + (1 - (value - lo) / span) * plotH;

    /* 网格与刻度 */
    ctx.font = `500 10px ${cssVar('--font-mono') || 'monospace'}`;
    ctx.fillStyle = label;
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    for (let value = lo; value <= hi + step / 2; value += step) {
      const y = yOf(value);
      const isBase = Math.abs(value - lo) < step / 2;
      ctx.strokeStyle = sep;
      ctx.globalAlpha = isBase ? 0.5 : 0.3;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(pad.left, y);
      ctx.lineTo(pad.left + plotW, y);
      ctx.stroke();
      ctx.globalAlpha = 1;
      ctx.fillStyle = label;
      ctx.fillText(formatTick(value, digits), pad.left - 9, y);
    }

    /* 时间刻度 */
    const spanMs = points[points.length - 1].t - points[0].t;
    const timeLabel = spanMs < 150_000 ? (t) => clock(t) : (t) => hhmm(t);
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    const labels = [0, Math.floor(points.length / 2), points.length - 1];
    labels.forEach((index, i) => {
      const point = points[index];
      if (!point) return;
      ctx.textAlign = i === 0 ? 'left' : i === labels.length - 1 ? 'right' : 'center';
      const x = Math.min(pad.left + plotW, Math.max(pad.left, xOf(index)));
      ctx.fillText(timeLabel(point.t), x, height - pad.bottom + 9);
    });

    /* 面积 */
    const render = downsample(points.map((point, index) => [xOf(index), yOf(point.v)]), 360);
    const gradient = ctx.createLinearGradient(0, pad.top, 0, pad.top + plotH);
    gradient.addColorStop(0, hexAlpha(accent, 0.24));
    gradient.addColorStop(1, hexAlpha(accent, 0));
    ctx.beginPath();
    ctx.moveTo(render[0][0], pad.top + plotH);
    ctx.lineTo(render[0][0], render[0][1]);
    traceSmooth(ctx, render);
    ctx.lineTo(render[render.length - 1][0], pad.top + plotH);
    ctx.closePath();
    ctx.fillStyle = gradient;
    ctx.fill();

    /* 折线 */
    ctx.beginPath();
    traceSmooth(ctx, render);
    ctx.strokeStyle = accent;
    ctx.lineWidth = 2;
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.stroke();

    /* 末点 */
    const last = points[points.length - 1];
    const lastX = xOf(points.length - 1);
    const lastY = yOf(last.v);
    ctx.beginPath();
    ctx.arc(lastX, lastY, 6, 0, Math.PI * 2);
    ctx.fillStyle = hexAlpha(accent, 0.18);
    ctx.fill();
    ctx.beginPath();
    ctx.arc(lastX, lastY, 3, 0, Math.PI * 2);
    ctx.fillStyle = accent;
    ctx.fill();

    /* 手势读数 */
    if (this.hover) {
      const index = points.findIndex((point) => point.t === this.hover.t);
      if (index >= 0) {
        const x = xOf(index);
        const y = yOf(this.hover.v);
        ctx.strokeStyle = hexAlpha(label, 0.45);
        ctx.lineWidth = 1;
        ctx.setLineDash([2, 3]);
        ctx.beginPath();
        ctx.moveTo(x, pad.top);
        ctx.lineTo(x, pad.top + plotH);
        ctx.stroke();
        ctx.setLineDash([]);
        ctx.beginPath();
        ctx.arc(x, y, 4, 0, Math.PI * 2);
        ctx.fillStyle = accent;
        ctx.fill();
        ctx.strokeStyle = cssVar('--card') || '#000';
        ctx.lineWidth = 2;
        ctx.stroke();
      }
    }
  }
}

function hexAlpha(color, alpha) {
  const value = color.trim();
  if (value.startsWith('#') && (value.length === 7 || value.length === 4)) {
    const hex = value.length === 4
      ? value.slice(1).split('').map((c) => c + c).join('')
      : value.slice(1);
    const r = parseInt(hex.slice(0, 2), 16);
    const g = parseInt(hex.slice(2, 4), 16);
    const b = parseInt(hex.slice(4, 6), 16);
    return `rgba(${r}, ${g}, ${b}, ${alpha})`;
  }
  if (value.startsWith('rgb')) {
    return value.replace(/rgba?\(([^)]+)\)/, (_, body) => {
      const parts = body.split(',').map((part) => part.trim());
      return `rgba(${parts[0]}, ${parts[1]}, ${parts[2]}, ${alpha})`;
    });
  }
  return value;
}

/** 设备卡上的羽流路径，viewBox 0 0 100 36；只用二次贝塞尔，避免过冲 */
export function plumePath(values, { width = 100, height = 36 } = {}) {
  if (!values || values.length < 2) return `M0 ${height * 0.72} L${width} ${height * 0.72}`;
  const min = Math.min(...values);
  const max = Math.max(...values);
  const span = max - min || 1;
  const points = values.map((value, index) => [
    (index / (values.length - 1)) * width,
    height - 6 - ((value - min) / span) * (height - 14),
  ]);
  const n = points.length;
  let d = `M${points[0][0].toFixed(2)} ${points[0][1].toFixed(2)}`;
  for (let i = 1; i < n - 1; i += 1) {
    const cx = (points[i][0] + points[i + 1][0]) / 2;
    const cy = (points[i][1] + points[i + 1][1]) / 2;
    d += ` Q${points[i][0].toFixed(2)} ${points[i][1].toFixed(2)} ${cx.toFixed(2)} ${cy.toFixed(2)}`;
  }
  d += ` L${points[n - 1][0].toFixed(2)} ${points[n - 1][1].toFixed(2)}`;
  return d;
}

export function plumeAmplitude(values) {
  if (!values || values.length < 4) return 0.25;
  const min = Math.min(...values);
  const max = Math.max(...values);
  const span = max - min;
  return Math.max(0.12, Math.min(1, span / 8 + 0.2));
}
