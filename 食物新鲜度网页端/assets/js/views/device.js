/* 设备首页：iOS 26 极简实时视图（BME690 + SCD41 核心指标与云端同步状态） */

import { $, clock, el, fmt, icon, text } from '../dom.js';
import * as store from '../store.js';
import { hydrateIcons, iconRow, watchCollapse } from '../ui.js';
import { plumeAmplitude, plumePath } from '../charts.js';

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
        <div class="navbar__trail"></div>
      </header>

      <div class="scroll-anchor" data-collapse-anchor aria-hidden="true"></div>

      <section class="device-head">
        <img class="device-head__avatar" src="assets/icons/logo.png" alt="">
        <div class="device-head__id">
          <div class="device-head__name" id="heroName">Olfaction-ESP32</div>
          <div class="device-head__meta">
            <span id="heroSource">BME690 + SCD41</span><i></i><span id="heroInterval">1 秒同步</span>
          </div>
        </div>
        <div class="device-head__status" id="heroStatus"><span class="dot dot--grey"></span><span>离线</span></div>
      </section>

      <section class="hero" id="hero">
        <div class="hero__aura" aria-hidden="true">
          <span class="hero__blob hero__blob--a"></span>
          <span class="hero__blob hero__blob--b"></span>
        </div>

        <div class="hero__primary">
          <div class="hero__primary-item">
            <div class="hero__metric-label">气体阻值 Rs</div>
            <div class="hero__metric-value hero__metric-value--lg"><span id="mRs">--</span><span class="hero__metric-unit">kΩ</span></div>
          </div>
          <div class="hero__primary-item">
            <div class="hero__metric-label">二氧化碳 CO₂</div>
            <div class="hero__metric-value hero__metric-value--lg"><span id="mCo2">--</span><span class="hero__metric-unit">ppm</span></div>
          </div>
        </div>

        <div class="hero__metrics hero__metrics--tri">
          <div>
            <div class="hero__metric-label">温度</div>
            <div class="hero__metric-value hero__metric-value--sm"><span id="mTemp">--</span><span class="hero__metric-unit">°C</span></div>
          </div>
          <div>
            <div class="hero__metric-label">湿度</div>
            <div class="hero__metric-value hero__metric-value--sm"><span id="mHumi">--</span><span class="hero__metric-unit">%RH</span></div>
          </div>
          <div>
            <div class="hero__metric-label">气压</div>
            <div class="hero__metric-value hero__metric-value--sm"><span id="mPress">--</span><span class="hero__metric-unit">hPa</span></div>
          </div>
        </div>

        <svg class="hero__wave" viewBox="0 0 100 36" preserveAspectRatio="none" aria-hidden="true">
          <defs>
            <linearGradient id="waveGrad" x1="0" y1="0" x2="1" y2="0">
              <stop offset="0" stop-color="#57E39B" stop-opacity=".1"/>
              <stop offset=".55" stop-color="#57E39B" stop-opacity=".8"/>
              <stop offset="1" stop-color="#9BF4CC" stop-opacity="1"/>
            </linearGradient>
          </defs>
          <path id="wavePath" d="M0 26 L100 26" fill="none" stroke="url(#waveGrad)" stroke-width="1.6"
                stroke-linecap="round" vector-effect="non-scaling-stroke"/>
        </svg>

        <div class="hero__foot">
          <span><span class="dot dot--grey" id="heroDot"></span>最近更新 <b id="lastAt">--:--:--</b></span>
          <span id="heroLink">等待设备连接</span>
        </div>
      </section>

      <div id="banners"></div>

      <div class="group">
        <div class="group__label">连接与云端</div>
        <div class="card" id="statusCard"></div>
        <div class="group__foot">ESP32-S3 通过上位机配网连入 Wi-Fi 后，自动经 WSS 同步实时数据并写入云端 MySQL 数据库。</div>
      </div>

      <div class="group">
        <div class="group__label">科研平台</div>
        <div class="card">
          <a class="row row--action" href="https://zouyuhang.online/olfaction/" target="_blank" rel="noopener noreferrer">
            <span class="row__icon row__icon--blue" data-icon="doc" data-icon-size="17"></span>
            <span class="row__body">
              <span class="row__title">打开科研官网与数据集平台</span>
              <span class="row__sub">数据集 / 论文 / 实时统计</span>
            </span>
          </a>
        </div>
      </div>
    `;

    refs = {
      hero: $('#hero', root),
      heroName: $('#heroName', root),
      heroSource: $('#heroSource', root),
      heroInterval: $('#heroInterval', root),
      heroStatus: $('#heroStatus', root),
      heroDot: $('#heroDot', root),
      heroLink: $('#heroLink', root),
      mRs: $('#mRs', root),
      mCo2: $('#mCo2', root),
      mTemp: $('#mTemp', root),
      mHumi: $('#mHumi', root),
      mPress: $('#mPress', root),
      wave: $('#wavePath', root),
      lastAt: $('#lastAt', root),
      banners: $('#banners', root),
      statusCard: $('#statusCard', root),
    };

    hydrateIcons(root);
    unsubscribe = store.subscribe(update);
    unwatch = watchCollapse(root);
    update(store.state);
  }

  function buildStatusRows(snapshot) {
    const live = snapshot.mode === 'live';
    const online = Boolean(snapshot.presence?.device?.online);
    const dbReady = Boolean(snapshot.db?.ready);
    const signature = [
      snapshot.device.name,
      snapshot.device.interval,
      live,
      online,
      snapshot.connecting,
      dbReady,
      snapshot.db?.readings,
      snapshot.db?.sessions,
    ].join('|');
    if (signature === statusSignature) return;
    statusSignature = signature;

    refs.statusCard.replaceChildren(
      iconRow({
        iconName: 'cloud',
        tone: live ? 'green' : online ? 'blue' : 'grey',
        title: '终端状态',
        sub: live ? 'WSS 实时通道已连接' : online ? '检测到设备在线，正在接入' : '等待 ESP32-S3 连入 Wi-Fi',
        value: live ? '在线' : online ? '接入中' : '离线',
      }),
      iconRow({
        iconName: 'database',
        tone: dbReady ? 'teal' : 'grey',
        title: '云端数据库',
        sub: dbReady ? `已记录 ${snapshot.db.readings} 条传感点 · ${snapshot.db.sessions} 条检测` : '等待服务器连接',
        value: dbReady ? 'MySQL' : '离线',
      }),
      iconRow({
        iconName: 'cloudSync',
        tone: 'blue',
        title: '上报周期',
        value: `${((snapshot.device.interval || 1000) / 1000).toFixed(0)} 秒`,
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
    text(refs.heroInterval, `${((snapshot.device.interval || 1000) / 1000).toFixed(0)} 秒同步`);
    text(refs.heroSource, live ? '实时采集' : sample ? '云端最近读数' : 'BME690 + SCD41');
    text(refs.heroLink, live ? 'WSS · 已入库' : snapshot.db?.ready ? 'MySQL 就绪' : '等待连接');

    let dotClass = 'dot dot--grey';
    let statusText = '离线';
    if (live) {
      dotClass = 'dot dot--green';
      statusText = '实时在线';
    } else if (connecting || online) {
      dotClass = 'dot dot--orange';
      statusText = '接入中';
    }
    refs.heroStatus.replaceChildren(
      el('span', { class: dotClass }),
      el('span', { text: statusText }),
    );
    refs.heroDot.className = dotClass;

    if (sample) {
      text(refs.mRs, fmt(sample.rs, 2));
      text(refs.mCo2, Number.isFinite(sample.co2) ? String(Math.round(sample.co2)) : '--');
      text(refs.mTemp, fmt(sample.temp, 1));
      text(refs.mHumi, fmt(sample.humi, 1));
      text(refs.mPress, fmt(sample.press, 1));
      text(refs.lastAt, clock(sample.t));
    } else {
      ['mRs', 'mCo2', 'mTemp', 'mHumi', 'mPress'].forEach((key) => text(refs[key], '--'));
      text(refs.lastAt, snapshot.lastAt ? clock(snapshot.lastAt) : '--:--:--');
    }

    const values = snapshot.samples.slice(-64).map((item) => item.rs).filter(Number.isFinite);
    refs.wave.setAttribute('d', plumePath(values));
    refs.hero.style.setProperty('--amp', plumeAmplitude(values).toFixed(2));

    refs.banners.replaceChildren();
    if (!live && connecting) {
      refs.banners.append(banner('info', '正在接入设备', '已检测到终端在线，正在建立 WSS 实时通道。'));
    } else if (!live && !sample) {
      refs.banners.append(banner('info', '等待设备联网', '在上位机 Wi-Fi 配置页下发路由器凭据后，数据将自动实时同步并入库。'));
    }

    buildStatusRows(snapshot);
  }

  function banner(tone, title, message) {
    return el('div', { class: `banner banner--${tone}` },
      el('span', { class: 'banner__icon' }, icon(tone === 'warn' ? 'warning' : 'info', 18)),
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
