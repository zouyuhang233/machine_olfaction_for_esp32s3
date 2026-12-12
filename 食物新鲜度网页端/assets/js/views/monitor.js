/* 实时监测：指标切换、范围切换、曲线、统计 */

import { $, clock, el, fmt, icon, signed, text } from '../dom.js';
import * as store from '../store.js';
import { hydrateIcons, segmented, toast, watchCollapse } from '../ui.js';
import { LineChart, RANGES, series, stats } from '../charts.js';
import { METRICS } from '../protocol.js';

const METRIC_ITEMS = [
  { value: 'gas', label: '气体' },
  { value: 'co2', label: 'CO₂' },
  { value: 'nh3', label: '氨气' },
  { value: 'temp', label: '温度' },
  { value: 'humi', label: '湿度' },
  { value: 'press', label: '气压' },
];

export function MonitorView() {
  let root;
  let refs = {};
  let chart = null;
  let unsubscribe = null;
  let unwatch = null;
  let metric = 'gas';
  let range = '1m';
  let paused = false;
  let segmentMetric = null;
  let segmentRange = null;

  function mount(container) {
    root = container;
    root.innerHTML = `
      <header class="navbar">
        <div class="navbar__lead"></div>
        <h1 class="navbar__title">实时监测</h1>
        <div class="navbar__trail">
          <button class="iconbtn" id="pauseBtn" type="button" aria-label="暂停曲线"></button>
        </div>
      </header>

      <h2 class="lg-title" data-collapse-anchor>实时监测</h2>
      <p class="lg-sub">每秒一个采样点，曲线纵轴自动跟随量程。</p>

      <div style="padding:0 16px 10px" id="metricSeg"></div>
      <div style="padding:0 16px 16px" id="rangeSeg"></div>

      <section class="chart-card">
        <div class="chart-head">
          <div class="chart-value"><span id="curValue">--</span><small id="curUnit">kΩ</small></div>
          <div class="chart-delta" id="curDelta">等待数据</div>
        </div>
        <div class="chart-wrap">
          <canvas class="chart" id="chart" aria-label="实时曲线"></canvas>
          <div class="chart-readout" id="readout"></div>
          <div class="chart-empty" id="chartEmpty">
            <span class="spinner" id="chartSpinner"></span>
            <span id="chartEmptyText">等待设备数据</span>
          </div>
        </div>
      </section>

      <div class="stats" id="stats"></div>

      <div class="group">
        <div class="group__label">传感器</div>
        <div class="card" id="sensorCard"></div>
      </div>
    `;

    refs = {
      curValue: $('#curValue', root),
      curUnit: $('#curUnit', root),
      curDelta: $('#curDelta', root),
      chart: $('#chart', root),
      readout: $('#readout', root),
      chartEmpty: $('#chartEmpty', root),
      chartSpinner: $('#chartSpinner', root),
      chartEmptyText: $('#chartEmptyText', root),
      stats: $('#stats', root),
      sensorCard: $('#sensorCard', root),
      pauseBtn: $('#pauseBtn', root),
    };

    segmentMetric = buildSegmented($('#metricSeg', root), METRIC_ITEMS, metric, (value) => {
      metric = value;
      chart.setMetric(value);
      render(true);
    });
    segmentRange = buildSegmented($('#rangeSeg', root), RANGES.map((item) => ({ value: item.value, label: item.label })), range, (value) => {
      range = value;
      render(true);
    });

    chart = new LineChart(refs.chart, {
      onScrub: (point) => {
        if (!point) {
          refs.readout.classList.remove('is-on');
          return;
        }
        const meta = METRICS[metric];
        text(refs.readout, `${clock(point.t).slice(0, 5)} · ${fmt(point.v, meta.digits)} ${meta.unit}`);
        refs.readout.classList.add('is-on');
      },
    });

    refs.pauseBtn.append(icon('pause', 19));
    refs.pauseBtn.addEventListener('click', () => {
      paused = !paused;
      refs.pauseBtn.replaceChildren(icon(paused ? 'play' : 'pause', 19));
      refs.pauseBtn.setAttribute('aria-label', paused ? '继续曲线' : '暂停曲线');
      if (!paused) render(true);
      toast(paused ? '曲线已暂停，数据仍在记录' : '曲线已继续');
    });

    hydrateIcons(root);
    render(true);
    unsubscribe = store.subscribe(() => render(false));
    unwatch = watchCollapse(root);
  }

  function buildSegmented(host, items, value, onChange) {
    const control = segmented({ items, value, onChange, label: '显示范围' });
    host.append(control.el);
    return control;
  }

  function render(force) {
    if (paused && !force) return;
    const snapshot = store.state;
    const meta = METRICS[metric];
    const rangeMs = RANGES.find((item) => item.value === range)?.ms || 0;
    const points = series(snapshot.samples, metric, rangeMs);
    chart.setMetric(metric);
    chart.setPoints(points);

    text(refs.curUnit, meta.unit);
    text(refs.curValue, points.length ? fmt(points[points.length - 1].v, meta.digits) : '--');

    const summary = stats(points);
    if (points.length > 1) {
      const deltaNode = el('span', {},
        el('b', { text: `${signed(summary.delta, meta.digits)} ${meta.unit}` }),
        el('span', { text: ` · ${RANGES.find((item) => item.value === range)?.label || ''}` }),
      );
      refs.curDelta.replaceChildren(deltaNode);
      refs.curDelta.style.color = summary.delta >= 0
        ? 'var(--green-ink)'
        : 'var(--orange-ink)';
    } else {
      text(refs.curDelta, '等待数据');
      refs.curDelta.style.color = '';
    }

    refs.chartEmpty.hidden = points.length >= 2;
    if (!points.length) {
      text(refs.chartEmptyText, '等待数据');
      refs.chartSpinner.hidden = false;
    }

    renderStats(summary, meta);
    renderSensor(snapshot);

    if (paused) {
      refs.chartEmpty.hidden = true;
      text(refs.curDelta, '已暂停');
    }
  }

  function renderStats(summary, meta) {
    const cells = [
      ['最小值', summary.min, meta.digits, meta.unit],
      ['平均值', summary.avg, meta.digits, meta.unit],
      ['最大值', summary.max, meta.digits, meta.unit],
      ['样本数', summary.count, 0, '个'],
    ];
    refs.stats.replaceChildren(...cells.map(([label, value, digits, unit]) => el('div', { class: 'stat' },
      el('div', { class: 'stat__label', text: label }),
      el('div', { class: 'stat__value' },
        el('span', { text: digits === 0 ? (value || 0).toFixed(0) : fmt(value, digits) }),
        el('span', { class: 'stat__unit', text: unit }),
      ),
    )));
  }

  function renderSensor(snapshot) {
    const sample = snapshot.last;
    const rows = [
      ['加热稳定', sample ? (sample.heatStable ? '是' : '预热中') : '—'],
      ['芯片 ID', sample && Number.isFinite(sample.chipId) ? `0x${sample.chipId.toString(16)}` : '—'],
      ['采样计数', sample ? String(sample.sample) : '—'],
      ['最近更新', snapshot.lastAt ? clock(snapshot.lastAt) : '—'],
    ];
    refs.sensorCard.replaceChildren(...rows.map(([label, value]) => el('div', { class: 'row' },
      el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: label })),
      el('span', { class: 'row__value', text: value }),
    )));
  }

  function destroy() {
    unsubscribe?.();
    unwatch?.();
    chart?.destroy();
    segmentMetric?.destroy?.();
    segmentRange?.destroy?.();
  }

  return { mount, destroy, name: 'monitor' };
}
