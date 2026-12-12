/* 启动、路由与视口适配 */

import { $, el } from './dom.js';
import * as store from './store.js';
import { mountTabbar, setActiveTab, setTabbarVisible } from './ui.js';
import { startLive } from './live.js';import { DeviceView } from './views/device.js';
import { MonitorView } from './views/monitor.js';
import { DetectView } from './views/detect.js';
import { SettingsView } from './views/settings.js';

const ROUTES = {
  device: DeviceView,
  monitor: MonitorView,
  detect: DetectView,
  settings: SettingsView,
};

const TITLES = {
  device: '设备',
  monitor: '实时监测',
  detect: '新鲜度检测',
  settings: '设置',
};

const viewEl = () => $('#view');
const scrollEl = () => $('#scroll');

let current = null;
let currentRoute = '';

function parseRoute() {
  const raw = location.hash.replace(/^#\/?/, '').trim();
  return ROUTES[raw] ? raw : 'device';
}

function render(route) {
  if (route === currentRoute && current) {
    scrollEl()?.scrollTo({ top: 0, behavior: 'smooth' });
    return;
  }

  current?.destroy?.();
  current = null;
  currentRoute = route;
  store.state.route = route;
  document.title = `${TITLES[route] || '控制台'} · 食物新鲜度`;

  document.querySelectorAll('#overlay > *').forEach((node) => node.remove());

  const root = viewEl();
  root.classList.remove('is-leaving', 'is-entering');
  root.replaceChildren();
  void root.offsetWidth;

  current = ROUTES[route]();
  current.mount(root);
  root.classList.add('is-entering');
  scrollEl().scrollTo({ top: 0 });
  setActiveTab(route);
}

window.addEventListener('hashchange', () => {
  render(parseRoute());
});

function syncViewport() {
  const vv = window.visualViewport;
  if (!vv) return;
  if (window.innerWidth >= 760) {
    document.documentElement.style.removeProperty('--vvh');
    return;
  }
  document.documentElement.style.setProperty('--vvh', `${Math.round(vv.height)}px`);
}

function debugPanel() {
  const params = new URLSearchParams(location.search);
  if (!params.has('debug')) return;
  const panel = el('div', {
    style: 'position:fixed;left:8px;right:8px;bottom:8px;z-index:999;padding:8px 10px;border-radius:10px;'
      + 'background:rgba(255,59,48,.94);color:#fff;font:11px/1.4 monospace;white-space:pre-wrap;max-height:30vh;overflow:auto',
    text: 'debug',
  });
  document.body.append(panel);
  const write = (message) => {
    panel.textContent = `${panel.textContent}\n${message}`.trim().slice(-4000);
  };
  window.addEventListener('error', (event) => write(`error: ${event.message}`));
  window.addEventListener('unhandledrejection', (event) => write(`reject: ${event.reason?.message || event.reason}`));
}

async function boot() {
  store.bootstrap();
  startLive();
  mountTabbar($('#tabbar'));
  setTabbarVisible(true);
  syncViewport();
  window.visualViewport?.addEventListener('resize', syncViewport);
  window.addEventListener('resize', () => {
    syncViewport();
    if (window.innerWidth < 760) document.documentElement.style.removeProperty('--vvh');
  });
  debugPanel();

  const params = new URLSearchParams(location.search);
  const themeParam = params.get('theme');
  if (themeParam === 'light' || themeParam === 'dark') {
    store.state.theme = themeParam;
    store.applyTheme();
  }

  if (!location.hash) history.replaceState(null, '', '#/device');
  render(parseRoute());

  const bootNode = $('#boot');
  if (bootNode) {
    setTimeout(() => {
      bootNode.classList.add('is-off');
      setTimeout(() => bootNode.remove(), 320);
    }, 80);
  }
}

if ('serviceWorker' in navigator && location.protocol !== 'file:') {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('sw.js').catch(() => {});
  });
}

boot();
