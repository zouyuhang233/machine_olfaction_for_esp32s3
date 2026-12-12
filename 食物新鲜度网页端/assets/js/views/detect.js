/* 新鲜度检测：3.2 秒采样、记录、判定区 */

import { $, dateTime, el, fmt, icon, text } from '../dom.js';
import * as store from '../store.js';
import { alertDialog, badge, haptic, hydrateIcons, openSheet, toast, watchCollapse } from '../ui.js';
import { createSuctionField } from '../particles.js';
import { FOOD_CLASS, FRESHNESS, METRICS } from '../protocol.js';

const SOURCE_LABEL = { local: '本机采样', demo: '演示', live: '设备', device: '设备历史' };

function verdictBlock(verdict, { demo = false, waiting = false, missing = false } = {}) {
  if (waiting) {
    return el('div', { class: 'verdict' },
      el('div', { class: 'verdict__head' },
        el('span', { class: 'verdict__title', text: '判定结果' }),
        badge('等待结果', 'blue'),
      ),
      el('div', { class: 'verdict__main' },
        el('span', { class: 'spinner spinner--lg' }),
        el('span', { text: '正在生成判定' }),
      ),
      el('div', { class: 'verdict__note', text: '演示数据源会在采样结束后生成结果，无需重新采样。' }),
    );
  }
  if (verdict?.freshness) {
    const meta = FRESHNESS[verdict.freshness] || FRESHNESS.unknown;
    const food = verdict.foodClass ? FOOD_CLASS[verdict.foodClass] : null;
    const confidence = Number.isFinite(verdict.confidence) ? Math.round(verdict.confidence * 100) : null;
    return el('div', { class: 'verdict' },
      el('div', { class: 'verdict__head' },
        el('span', { class: 'verdict__title' },
          el('span', { text: '判定结果' }),
          demo ? badge('演示', 'orange') : null,
        ),
        badge(meta.label, meta.tone),
      ),
      el('div', { class: 'verdict__main' },
        el('span', { text: food || '新鲜度' }),
        el('span', { class: 'badge', text: verdict.model || '演示模型' }),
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
      demo ? el('div', { class: 'verdict__note', text: '示例判定，仅用于展示界面。' }) : null,
    );
  }
  return el('div', { class: 'verdict' },
    el('div', { class: 'verdict__head' },
      el('span', { class: 'verdict__title', text: '判定结果' }),
      badge(missing ? '未返回' : '待接入', 'orange'),
    ),
    el('div', { class: 'verdict__main', text: missing ? '未收到判定' : '尚未判定' }),
    el('div', { class: 'verdict__note', text: missing
      ? '演示数据源没有返回判定，可以重新采样一次。'
      : '采样数据已保存；接入真实模型后，这里会显示食物类别、新鲜度与置信度。' }),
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
        <h1 class="navbar__title">新鲜度检测</h1>
        <div class="navbar__trail">
          <button class="iconbtn iconbtn--plain" id="clearBtn" type="button" aria-label="清空采样记录"></button>
        </div>
      </header>

      <h2 class="lg-title" data-collapse-anchor>新鲜度检测</h2>
      <p class="lg-sub">一次采样 3.2 秒，记录此刻的温度、湿度、气压与气体阻值。</p>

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
        <div class="dial__hint" id="dialHint">点按下方按钮开始采样</div>
        <div class="detect-values" id="liveValues"></div>
        <div class="btn-block" style="padding:14px 0 0">
          <button class="btn btn--filled" id="startBtn" type="button">开始采样</button>
        </div>
      </section>

      <div id="resultSlot"></div>

      <div class="group">
        <div class="group__label">采样记录</div>
        <div class="card" id="sessionCard"></div>
        <div class="group__foot" id="sessionFoot">设备实时检测自动同步至云端数据库，离线保留本机缓存。</div>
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

    refs.clearBtn.append(icon('trash', 19));
    refs.clearBtn.addEventListener('click', clearAll);

    refs.startBtn.addEventListener('click', () => {
      if (store.state.detection.phase === 'sampling') {
        store.cancelDetection();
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
      title: '清空采样记录？',
      message: `本机保存的 ${store.state.sessions.length} 条记录会被删除，无法恢复。`,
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
      ['温度', sample?.temp, METRICS.temp.unit, 1],
      ['湿度', sample?.humi, METRICS.humi.unit, 1],
      ['气压', sample?.press, METRICS.press.unit, 2],
      ['气体阻值', sample?.rs, METRICS.gas.unit, 1],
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
    const detection = snapshot.detection;
    const sampling = detection.phase === 'sampling';
    const done = detection.phase === 'done';
    const latestSession = snapshot.sessions[0];

    const progress = sampling ? detection.progress : done ? 1 : 0;
    refs.dial.style.setProperty('--p', progress.toFixed(3));
    refs.dial.dataset.active = sampling ? 'true' : 'false';
    particles?.setProgress(progress);
    particles?.setActive(sampling);
    text(refs.dialValue, `${Math.round(progress * 100)}%`);
    text(refs.dialLabel, sampling ? '采样中' : done ? '已完成' : detection.phase === 'cancelled' ? '已取消' : '待开始');

    if (sampling) {
      text(refs.dialHint, '保持设备周围空气流动，采集约 3 秒');
    } else if (done) {
      text(refs.dialHint, detection.reason === 'no_data'
        ? '这次采样没有收到有效数据'
        : '已保存到本机记录');
    } else if (detection.phase === 'cancelled') {
      text(refs.dialHint, '已取消，未保存记录');
    } else {
      text(refs.dialHint, '点按下方按钮开始采样');
    }

    const liveSample = sampling ? snapshot.last : (done ? detection.aggregate : snapshot.last);
    refs.liveValues.replaceChildren(...valuesGrid(liveSample));

    refs.startBtn.classList.toggle('btn--filled', !sampling);
    refs.startBtn.classList.toggle('btn--plain', sampling);
    refs.startBtn.replaceChildren(
      sampling ? icon('xmark', 18) : icon('target', 18),
      el('span', { text: sampling ? '取消采样' : done ? '再次采样' : '开始采样' }),
    );
    refs.startBtn.disabled = false;

    /* 结果区 */
    refs.resultSlot.replaceChildren();
    if (sampling) {
      refs.resultSlot.append(el('div', { class: 'banner banner--info' },
        el('span', { class: 'banner__icon' }, icon('info', 16)),
        el('div', { class: 'banner__body' },
          el('div', { class: 'banner__text', text: '采样期间可以继续查看实时曲线；取消不会生成记录。' }),
        ),
      ));
    } else if (done && detection.aggregate) {
      const waiting = !detection.deviceResult && !detection.verdictMissing;
      const card = el('div', { class: 'group' },
        el('div', { class: 'group__label', text: '本次结果' }),
        el('div', { class: 'card', style: 'padding:14px 16px' },
          verdictBlock(detection.deviceResult, {
            demo: snapshot.demo,
            waiting,
            missing: detection.verdictMissing,
          }),
        ),
      );
      refs.resultSlot.append(card);
    } else if (done) {
      refs.resultSlot.append(el('div', { class: 'banner banner--warn' },
        el('span', { class: 'banner__icon' }, icon('warning', 17)),
        el('div', { class: 'banner__body' },
          el('div', { class: 'banner__title', text: '没有采到数据' }),
          el('div', { class: 'banner__text', text: '采样窗口内没有收到数据，重试一次即可。' }),
        ),
      ));
    }

    /* 记录 */
    const rows = snapshot.sessions.map((session) => {
      const verdict = session.verdict;
      const meta = verdict?.freshness ? FRESHNESS[verdict.freshness] : null;
      return el('button', {
        class: 'row row--action session-row',
        type: 'button',
        onclick: () => openSession(session),
      },
      el('span', { class: 'row__body' },
        el('span', { class: 'row__title session-time', text: dateTime(session.at) }),
        el('span', { class: 'row__sub', text: [
          `${fmt(session.temp, 1)} °C`,
          `${fmt(session.humi, 1)} %`,
          `${fmt(session.press, 2)} hPa`,
          `${fmt(session.rs, 1)} kΩ`,
        ].join(' · ') }),
      ),
      el('span', { class: 'row__value' },
        meta ? badge(meta.label, meta.tone) : badge(
          SOURCE_LABEL[session.source] || '已采样',
          session.source === 'demo' ? 'orange' : session.source === 'live' ? 'green' : '',
        ),
      ),
      el('span', { class: 'row__chev' }, icon('chevronRight', 15)),
      );
    });

    if (rows.length) {
      refs.sessionCard.replaceChildren(...rows);
      refs.sessionFoot.textContent = snapshot.db?.ready
        ? `共 ${rows.length} 条 · 已接入云端 MySQL 数据库（演示记录仅存本机）。`
        : `共 ${rows.length} 条 · 当前保存在本机浏览器。`;
    } else {
      refs.sessionCard.replaceChildren(el('div', { class: 'empty' },
        el('div', { class: 'empty__icon' }, icon('history', 22)),
        el('div', { class: 'empty__title', text: '还没有采样记录' }),
        el('div', { class: 'empty__text', text: '完成一次采样后，这里会保存当时的环境与气体读数。' }),
      ));
      refs.sessionFoot.textContent = snapshot.db?.ready
        ? '已连接云端 MySQL 数据库，真实设备检测自动入库并跨端同步。'
        : '设备联网后自动同步至云端数据库。';
    }
    refs.clearBtn.disabled = rows.length === 0;

    if (latestSession && detection.phase === 'idle' && detection.sessionId === latestSession.id) {
      /* 保持结果卡片可见，直到用户开始下一次采样 */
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
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '数据来源' })),
          el('span', { class: 'row__value', text: SOURCE_LABEL[session.source] || '本机' }),
        ),
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '有效样本' })),
          el('span', { class: 'row__value', text: `${session.count || 0} 个` }),
        ),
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
        el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '气体阻值' })),
          el('span', { class: 'row__value', text: `${fmt(session.rs, 2)} kΩ` }),
        ),
        Number.isFinite(session.co2) ? el('div', { class: 'row' },
          el('span', { class: 'row__body' }, el('span', { class: 'row__title', text: '二氧化碳' })),
          el('span', { class: 'row__value', text: `${Math.round(session.co2)} ppm` }),
        ) : null,
      ),
      el('div', { style: 'padding:0 16px' }, verdictBlock(verdict || null, { demo: session.source === 'demo' })),
    );

    const panel = openSheet({
      title: '采样详情',
      subtitle: meta ? `判定：${meta.label}` : '仅记录读数',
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
