/* 设备首页：实时/演示数据、读数与快捷入口 */

import { $, clock, el, fmt, icon, text } from '../dom.js';
import * as store from '../store.js';
import { hydrateIcons, iconRow, toast, watchCollapse } from '../ui.js';
import { plumeAmplitude, plumePath } from '../charts.js';
import { openDiagnostics } from './diagnostics.js';

export function DeviceView() {
  let root;
  let refs = {};
  let unsubscribe = null;
  let unwatch = null;
  let statusSignature = '';

  function mount(container) {
    root = container;
    root.innerHTML = `
      <header class="navbar">
        <div class="navbar__lead"></div>
        <h1 class="navbar__title">设备</h1>
        <div class="navbar__trail">
          <button class="iconbtn iconbtn--plain" id="logBtn" type="button" aria-label="诊断日志"></button>
        </div>
      </header>

      <h2 class="lg-title" data-collapse-anchor>设备</h2>

      <section class="hero" id="hero">
        <div class="hero__aura" aria-hidden="true">
          <span class="hero__blob hero__blob--a"></span>
          <span class="hero__blob hero__blob--b"></span>
        </div>
        <div class="hero__top">
          <img class="hero__avatar" src="assets/icons/logo.png" alt="">
          <div class="hero__id">
            <div class="hero__name" id="heroName">Olfaction-ESP32</div>
            <div class="hero__meta">
              <span id="heroSource">演示数据</span><i></i><span id="heroInterval">1 秒更新</span><i></i><span id="heroVia">本地生成</span>
            </div>
          </div>
          <div class="hero__status" id="heroStatus"><span class="dot dot--orange"></span><span>演示</span></div>
        </div>
        <div class="hero__metrics">
          <div>
            <div class="hero__metric-label">温度</div>
            <div class="hero__metric-value"><span id="mTemp">--</span><span class="hero__metric-unit">°C</span></div>
          </div>
          <div>
            <div class="hero__metric-label">湿度</div>
            <div class="hero__metric-value"><span id="mHumi">--</span><span class="hero__metric-unit">%RH</span></div>
          </div>
          <div>
            <div class="hero__metric-label">气压</div>
            <div class="hero__metric-value"><span id="mPress">--</span><span class="hero__metric-unit">hPa</span></div>
          </div>
          <div>
            <div class="hero__metric-label">气体阻值</div>
            <div class="hero__metric-value"><span id="mRs">--</span><span class="hero__metric-unit">kΩ</span></div>
          </div>
        </div>
        <svg class="hero__wave" viewBox="0 0 100 36" preserveAspectRatio="none" aria-hidden="true">
          <defs>
            <linearGradient id="waveGrad" x1="0" y1="0" x2="1" y2="0">
              <stop offset="0" stop-color="#57E39B" stop-opacity=".08"/>
              <stop offset=".55" stop-color="#57E39B" stop-opacity=".75"/>
              <stop offset="1" stop-color="#9BF4CC" stop-opacity="1"/>
            </linearGradient>
          </defs>
          <path id="wavePath" d="M0 26 L100 26" fill="none" stroke="url(#waveGrad)" stroke-width="1.5"
                stroke-linecap="round" vector-effect="non-scaling-stroke"/>
        </svg>
        <div class="hero__foot">
          <span><span class="dot dot--orange" id="heroDot"></span>最近更新 <b id="lastAt">--:--:--</b></span>
          <span id="heroLink">等待设备</span>
        </div>
      </section>

      <div id="banners"></div>

      <div class="group">
        <div class="group__label">连接</div>
        <div class="card" id="statusCard"></div>
        <div class="group__foot">Wi-Fi 由上位机配置；单片机联网后通过 TCP/WebSocket 上报，网页自动发现并接入。</div>
      </div>

      <div class="group">
        <div class="group__label">快捷操作</div>
        <div class="card" id="actionsCard"></div>
      </div>
    `;

    refs = {
      hero: $('#hero', root),
      heroName: $('#heroName', root),
      heroSource: $('#heroSource', root),
      heroInterval: $('#heroInterval', root),
      heroVia: $('#heroVia', root),
      heroStatus: $('#heroStatus', root),
      heroDot: $('#heroDot', root),
      heroLink: $('#heroLink', root),
      mTemp: $('#mTemp', root),
      mHumi: $('#mHumi', root),
      mPress: $('#mPress', root),
      mRs: $('#mRs', root),
      wave: $('#wavePath', root),
      lastAt: $('#lastAt', root),
      banners: $('#banners', root),
      statusCard: $('#statusCard', root),
      actionsCard: $('#actionsCard', root),
    };

    $('#logBtn', root).append(icon('doc', 20));
    $('#logBtn', root).addEventListener('click', openDiagnostics);

    buildActions();
    hydrateIcons(root);
    unsubscribe = store.subscribe(update);
    unwatch = watchCollapse(root);
    update(store.state);
  }

  function buildActions() {
    refs.actionsCard.replaceChildren(
      iconRow({
        iconName: 'wave', tone: 'green', title: '实时监测', sub: '曲线与统计', chevron: true,
        onClick: () => { location.hash = '#/monitor'; },
      }),
      iconRow({
        iconName: 'target', tone: 'orange', title: '新鲜度检测', sub: '采样并保存记录', chevron: true,
        onClick: () => { location.hash = '#/detect'; },
      }),
      iconRow({
        iconName: 'doc', tone: 'grey', title: '诊断日志', sub: '数据源原始 JSON', chevron: true,
        onClick: openDiagnostics,
      }),
      iconRow({
        iconName: 'refresh', tone: 'blue', title: '重新开始演示',
        sub: '仅在设备离线时可用',
        onClick: () => {
          if (!store.restartDemo()) {
            toast('当前是设备实时数据', 'green');
            return;
          }
          toast('演示数据已重置', 'green');
        },
      }),
    );
  }

  function buildStatusRows(snapshot) {
    const live = snapshot.mode === 'live';
    const online = Boolean(snapshot.presence?.device?.online);
    const signature = [snapshot.device.name, snapshot.device.interval, Math.floor(snapshot.lastAt / 1000),
      live, online, snapshot.connecting].join('|');
    if (signature === statusSignature) return;
    statusSignature = signature;

    refs.statusCard.replaceChildren(
      iconRow({
        iconName: 'scent', tone: live ? 'green' : 'orange',
        title: '数据源', value: live ? '设备 TCP' : '演示数据',
      }),
      iconRow({
        iconName: 'chip', tone: 'blue', title: '设备', value: snapshot.device.name || 'Olfaction-ESP32',
      }),
      iconRow({
        iconName: 'link', tone: online ? 'green' : 'grey', title: '设备状态',
        value: live ? '已接入' : online ? '在线' : '离线',
      }),
      iconRow({
        iconName: 'refresh', tone: 'grey', title: '更新周期',
        value: snapshot.device.interval ? `${(snapshot.device.interval / 1000).toFixed(0)} 秒` : '—',
      }),
    );
    hydrateIcons(refs.statusCard);
  }

  function update(snapshot) {
    const live = snapshot.mode === 'live';
    const online = Boolean(snapshot.presence?.device?.online);
    const connecting = snapshot.connecting;
    const sample = snapshot.last;

    text(refs.heroName, snapshot.device.name || 'Olfaction-ESP32');
    text(refs.heroInterval, `${((snapshot.device.interval || 1000) / 1000).toFixed(0)} 秒更新`);
    text(refs.heroSource, live ? '实时数据' : '演示数据');
    text(refs.heroVia, live ? 'TCP' : connecting || online ? '设备在线' : '设备未联网');
    text(refs.heroLink, live ? 'WebSocket' : '1 Hz');

    let dotClass = 'dot dot--orange';
    let statusText = '演示';
    if (live) {
      dotClass = 'dot dot--green';
      statusText = '设备在线';
    } else if (connecting) {
      statusText = '接入中';
    }
    refs.heroStatus.replaceChildren(
      el('span', { class: dotClass }),
      el('span', { text: statusText }),
    );
    refs.heroDot.className = dotClass;

    if (sample) {
      text(refs.mTemp, fmt(sample.temp, 1));
      text(refs.mHumi, fmt(sample.humi, 1));
      text(refs.mPress, fmt(sample.press, 2));
      text(refs.mRs, fmt(sample.rs, 1));
      text(refs.lastAt, clock(sample.t));
    } else {
      ['mTemp', 'mHumi', 'mPress', 'mRs'].forEach((key) => text(refs[key], '--'));
      text(refs.lastAt, snapshot.lastAt ? clock(snapshot.lastAt) : '--:--:--');
    }

    const values = snapshot.samples.slice(-64).map((item) => item.rs).filter(Number.isFinite);
    refs.wave.setAttribute('d', plumePath(values));
    refs.hero.style.setProperty('--amp', plumeAmplitude(values).toFixed(2));

    refs.banners.replaceChildren();
    if (!live && connecting) {
      refs.banners.append(banner('info', '设备在线，正在接入', '正在建立实时数据通道，通常是 1 秒内完成。'));
    } else if (!live && online) {
      refs.banners.append(banner('info', '设备在线', '等待实时通道建立；如果长时间没有数据，点一下诊断日志看连接记录。'));
    } else if (!live) {
      refs.banners.append(banner('warn', '设备未联网 · 当前为演示数据',
        'Wi-Fi 由上位机配置。单片机上电并连上服务器后，网页会自动切到实时数据。'));
    }

    buildStatusRows(snapshot);
  }

  function banner(tone, title, message) {
    return el('div', { class: `banner banner--${tone}` },
      el('span', { class: 'banner__icon' }, icon(tone === 'warn' ? 'warning' : 'info', 17)),
      el('div', { class: 'banner__body' },
        el('div', { class: 'banner__title', text: title }),
        el('div', { class: 'banner__text', text: message }),
      ),
    );
  }

  function destroy() {
    unsubscribe?.();
    unwatch?.();
    refs = {};
  }

  return { mount, destroy, name: 'device' };
}
