/* 新鲜度检测：纯真实设备 3.2 秒采样与云端 MySQL 记录 */

import { $, dateTime, el, fmt, icon, text } from '../dom.js';
import * as store from '../store.js';
import { alertDialog, badge, haptic, hydrateIcons, openSheet, toast, watchCollapse } from '../ui.js';
import { createSuctionField } from '../particles.js';
import { FOOD_CLASS, FRESHNESS, METRICS } from '../protocol.js';

const SOURCE_LABEL = { live: '网页采样', device: '终端记录' };

function verdictBlock(verdict, { waiting = false, missing = false } = {}) {
  if (waiting) {
    return el('div', { class: 'verdict' },
      el('div', { class: 'verdict__head' },
        el('span', { class: 'verdict__title', text: '判定结果' }),
        badge('等待模型', 'blue'),
      ),
      el('div', { class: 'verdict__main' },
        el('span', { class: 'spinner spinner--lg' }),
        el('span', { text: '等待端侧判定' }),
      ),
      el('div', { class: 'verdict__note', text: '采样均值已写入云端数据库。' }),
    );
  }
  if (verdict?.freshness) {
    const meta = FRESHNESS[verdict.freshness] || FRESHNESS.unknown;
    const food = verdict.foodClass ? FOOD_CLASS[verdict.foodClass] : null;
    const confidence = Number.isFinite(verdict.confidence) ? Math.round(verdict.confidence * 100) : null;
    return el('div', { class: 'verdict' },
      el('div', { class: 'verdict__head' },
        el('span', { class: 'verdict__title', text: '判定结果' }),
        badge(meta.label, meta.tone),
      ),
      el('div', { class: 'verdict__main' },
        el('span', { text: food || '新鲜度' }),
        verdict.model ? el('span', { class: 'badge', text: verdict.model }) : null,
      ),
      confidence !== null ? el('div', {},
        el('div', { class: 'meter' }, el('div', {
          class: 'meter__bar',
          style: { width: `${confidence}%`, background: `var(--${meta.tone === 'grey' ? 'green' : meta.tone})` },
        })),
        el('div', { class: 'meter__cap' },
          el('span', { text: '置信度' }),
          el('span', { text: `${confidence}%` }),
        ),
      ) : null,
    );
  }
  return el('div', { class: 'verdict' },
    el('div', { class: 'verdict__head' },
      el('span', { class: 'verdict__title', text: '判定结果' }),
      badge(missing ? '待接入模型' : '已入库', 'blue'),
    ),
    el('div', { class: 'verdict__main', text: '采样已完成' }),
    el('div', { class: 'verdict__note', text: '传感器数据已保存至 MySQL；接入端侧 TinyML 模型后将自动显示分类与新鲜度。' }),
  );
}

export function DetectView() {
  let root;
  let refs = {};
  let unsubscribe = null;
  let unwatch = null;
  let particles = null;
  let lastPhase = 'idle';

  function mount(container) {
    root = container;
    root.innerHTML = `
      <header class="navbar">
        <div class="navbar__lead"></div>
        <h1 class="navbar__title">检测</h1>
        <div class="navbar__trail">
          <button class="iconbtn iconbtn--plain" id="clearBtn" type="button" aria-label="清空记录" hidden></button>
        </div>
      </header>

      <h2 class="lg-title" data-collapse-anchor>检测</h2>
      <p class="lg-sub">采集 3.2 秒真实气体与环境数据，并同步至云端数据库。</p>

      <section class="dial-card">
        <div class="dial" id="dial" style="--p:0">
          <svg viewBox="0 0 178 178" aria-hidden="true">
            <circle class="dial__track" cx="89" cy="89" r="75"/>
            <circle class="dial__bar" cx="89" cy="89" r="75"/>
          </svg>
          <canvas class="dial__particles" id="dialParticles" aria-hidden="true"></canvas>
          <div class="dial__center">
            <div class="dial__value" id="dialValue">0%</div>
            <div class="dial__label" id="dialLabel">待开始</div>
          </div>
        </div>
        <div class="dial__hint" id="dialHint">等待设备在线后开始采样</div>
        <div class="detect-values" id="liveValues"></div>
        <div class="btn-block" style="padding:14px 0 0">
          <button class="btn btn--filled" id="startBtn" type="button">开始采样</button>
        </div>
      </section>

      <div id="resultSlot"></div>

      <div class="group">
        <div class="group__label">云端记录</div>
        <div class="card" id="sessionCard"></div>
        <div class="group__foot" id="sessionFoot">与服务器 MySQL 数据库实时同步。</div>
      </div>
    `;

    refs = {
      dial: $('#dial', root),
      dialValue: $('#dialValue', root),
      dialLabel: $('#dialLabel', root),
      dialHint: $('#dialHint', root),
      particles: $('#dialParticles', root),
      liveValues: $('#liveValues', root),
      startBtn: $('#startBtn', root),
      resultSlot: $('#resultSlot', root),
      sessionCard: $('#sessionCard', root),
      sessionFoot: $('#sessionFoot', root),
      clearBtn: $('#clearBtn', root),
    };

    refs.clearBtn.append(icon('trash', 18));
    refs.clearBtn.addEventListener('click', clearAll);

    refs.startBtn.addEventListener('click', () => {
      if (store.state.detection.phase === 'sampling') {
        store.cancelDetection();
        return;
      }
      if (store.state.mode !== 'live') {
        toast('请先让设备连入 Wi-Fi 在线');
        return;
      }
      haptic(14);
      store.startDetection();
    });

    hydrateIcons(root);
    particles = createSuctionField(refs.particles, { ringRadius: 75 });
    unsubscribe = store.subscribe(update);
    unwatch = watchCollapse(root);
    update(store.state);
  }

  async function clearAll() {
    if (!store.state.sessions.length) return;
    const answer = await alertDialog({
      title: '清空云端检测记录？',
      message: `数据库中的 ${store.state.sessions.length} 条检测记录将被删除，无法恢复。`,
      actions: [
        { label: '取消', value: false },
        { label: '清空', value: true, strong: true, danger: true },
      ],
    });
    if (!answer) return;
    store.clearSessions();
    store.resetDetection();
    toast('记录已清空');
  }

  function valuesGrid(sample) {
    const entries = [
      ['气体阻值', sample?.rs, METRICS.gas.unit, 2],
      ['二氧化碳', sample?.co2, METRICS.co2.unit, 0],
      ['温度', sample?.temp, METRICS.temp.unit, 1],
      ['湿度', sample?.humi, METRICS.humi.unit, 1],
    ];
    return entries.map(([label, value, unit, digits]) => el('div', { class: 'detect-value' },
      el('div', { class: 'detect-value__label', text: label }),
      el('div', { class: 'detect-value__num' },
        el('span', { text: fmt(value, digits) }),
        el('small', { text: unit }),
      ),
    ));
  }

  function update(snapshot) {
    const live = snapshot.mode === 'live';
    const detection = snapshot.detection;
    const sampling = detection.phase === 'sampling';
    const done = detection.phase === 'done';

    const progress = sampling ? detection.progress : done ? 1 : 0;
    refs.dial.style.setProperty('--p', progress.toFixed(3));
    refs.dial.dataset.active = sampling ? 'true' : 'false';
    particles?.setProgress(progress);
    particles?.setActive(sampling);
    text(refs.dialValue, `${Math.round(progress * 100)}%`);
    text(refs.dialLabel, sampling ? '采样中' : done ? '已完成' : !live ? '设备离线' : '就绪');

    if (sampling) {
      text(refs.dialHint, '保持传感器靠近待测食材，采样约 3.2 秒');
    } else if (done) {
      text(refs.dialHint, detection.reason === 'no_data'
        ? '本次窗口未收到有效传感器帧'
        : '已写入云端 MySQL 数据库');
    } else if (!live) {
      text(refs.dialHint, 'ESP32-S3 连入 Wi-Fi 上线后即可开始检测');
    } else {
      text(refs.dialHint, '设备在线，点按下方按钮开始真实采样');
    }

    const liveSample = sampling ? snapshot.last : (done ? detection.aggregate : snapshot.last);
    refs.liveValues.replaceChildren(...valuesGrid(liveSample));

    refs.startBtn.classList.toggle('btn--filled', !sampling);
    refs.startBtn.classList.toggle('btn--plain', sampling);
    refs.startBtn.replaceChildren(
      icon(sampling ? 'xmark' : 'target', 18),
      el('span', { text: sampling ? '取消采样' : !live ? '等待设备上线' : done ? '再次采样' : '开始采样' }),
    );
    refs.startBtn.disabled = !sampling && !live;

    /* 结果区 */
    refs.resultSlot.replaceChildren();
    if (done && detection.aggregate) {
      const waiting = !detection.deviceResult && !detection.verdictMissing;
      refs.resultSlot.append(el('div', { class: 'group' },
        el('div', { class: 'group__label', text: '本次结果' }),
        el('div', { class: 'card', style: 'padding:14px 16px' },
          verdictBlock(detection.deviceResult, { waiting, missing: detection.verdictMissing }),
        ),
      ));
    }

    /* 云端记录 */
    const rows = snapshot.sessions.map((session) => {
      const verdict = session.verdict;
      const meta = verdict?.freshness ? FRESHNESS[verdict.freshness] : null;
      const parts = [
        `${fmt(session.rs, 2)} kΩ`,
        Number.isFinite(session.co2) ? `${Math.round(session.co2)} ppm` : null,
        `${fmt(session.temp, 1)} °C`,
        `${fmt(session.humi, 1)} %`,
      ].filter(Boolean);
      return el('button', {
        class: 'row row--action session-row',
        type: 'button',
        onclick: () => openSession(session),
      },
      el('span', { class: 'row__body' },
        el('span', { class: 'row__title session-time', text: dateTime(session.at) }),
        el('span', { class: 'row__sub', text: parts.join(' · ') }),
      ),
      el('span', { class: 'row__value' },
        meta ? badge(meta.label, meta.tone) : badge(SOURCE_LABEL[session.source] || '已入库', 'green'),
      ),
      el('span', { class: 'row__chev' }, icon('chevronRight', 14)),
      );
    });

    refs.clearBtn.hidden = rows.length === 0;
    if (rows.length) {
      refs.sessionCard.replaceChildren(...rows);
      refs.sessionFoot.textContent = `共 ${rows.length} 条云端记录，自动跨端同步。`;
    } else {
      refs.sessionCard.replaceChildren(el('div', { class: 'empty' },
        el('div', { class: 'empty__icon' }, icon('history', 22)),
        el('div', { class: 'empty__title', text: '暂无云端检测记录' }),
        el('div', { class: 'empty__text', text: '设备联网后，在网页或终端完成一次检测即自动写入 MySQL。' }),
      ));
      refs.sessionFoot.textContent = snapshot.db?.ready ? '已连接云端 MySQL 数据库。' : '等待数据库连接。';
    }

    if (detection.phase === 'done' && lastPhase === 'sampling') {
      requestAnimationFrame(() => {
        refs.resultSlot.scrollIntoView({ behavior: 'smooth', block: 'start' });
      });
    }
    lastPhase = detection.phase;
  }

  function openSession(session) {
    const verdict = session.verdict;
    const meta = verdict?.freshness ? FRESHNESS[verdict.freshness] : null;
    const body = el('div', {},
      el('div', { class: 'card', style: 'margin:8px 16px 14px' },
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '时间' })),
          el('span', { class: 'row__value', text: dateTime(session.at) }),
        ),
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '气体阻值' })),
          el('span', { class: 'row__value', text: `${fmt(session.rs, 2)} kΩ` }),
        ),
        Number.isFinite(session.co2) ? el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '二氧化碳' })),
          el('span', { class: 'row__value', text: `${Math.round(session.co2)} ppm` }),
        ) : null,
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '温度' })),
          el('span', { class: 'row__value', text: `${fmt(session.temp, 2)} °C` }),
        ),
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '湿度' })),
          el('span', { class: 'row__value', text: `${fmt(session.humi, 2)} %RH` }),
        ),
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '气压' })),
          el('span', { class: 'row__value', text: `${fmt(session.press, 2)} hPa` }),
        ),
      ),
      el('div', { style: 'padding:0 16px' }, verdictBlock(verdict || null)),
    );

    const panel = openSheet({
      title: '检测详情',
      subtitle: meta ? `判定：${meta.label}` : '云端数据库记录',
      body,
      dismissible: true,
    });
    panel.setFoot(el('button', {
      class: 'btn btn--danger',
      type: 'button',
      onclick: () => {
        store.removeSession(session.id);
        panel.close('deleted');
        toast('已删除记录');
      },
    }, icon('trash', 17), el('span', { text: '删除这条记录' })));
  }

  function destroy() {
    unsubscribe?.();
    unwatch?.();
    particles?.destroy();
    particles = null;
  }

  return { mount, destroy, name: 'detect' };
}
