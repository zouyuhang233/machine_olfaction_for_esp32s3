/* 设置：外观、数据与设备、关于 */

import { $, el, text } from '../dom.js';
import * as store from '../store.js';
import {
  alertDialog, hydrateIcons, iconRow, segmented, toast, watchCollapse,
} from '../ui.js';
import { openDiagnostics } from './diagnostics.js';

export function SettingsView() {
  let root;
  let refs = {};
  let unsubscribe = null;
  let unwatch = null;
  let themeSeg = null;
  let statusSignature = '';

  function mount(container) {
    root = container;
    root.innerHTML = `
      <header class="navbar">
        <div class="navbar__lead"></div>
        <h1 class="navbar__title">设置</h1>
        <div class="navbar__trail"></div>
      </header>

      <h2 class="lg-title" data-collapse-anchor>设置</h2>

      <div class="group">
        <div class="group__label">外观</div>
        <div class="card" style="padding:12px 16px 14px" id="themeCard"></div>
      </div>

      <div class="group">
        <div class="group__label">数据与设备</div>
        <div class="card" id="dataCard"></div>
        <div class="group__foot">网页不再做蓝牙配对与 Wi-Fi 配网；Wi-Fi 由上位机配置好后，设备按 1 Hz 上报数据。</div>
      </div>

      <div class="group">
        <div class="group__label">关于</div>
        <div class="card brand">
          <img class="brand__logo" src="assets/icons/logo.png" alt="">
          <div>
            <div class="brand__name">食物新鲜度</div>
            <div class="brand__sub">ESP32-S3 · 机器嗅觉终端</div>
          </div>
        </div>
        <div class="card" id="aboutCard"></div>
        <div class="group__foot">食物新鲜度 Web 2.1.0 · 已接入 MySQL 历史存储，演示数据仅在设备离线时本地展示。</div>
      </div>
    `;

    refs = {
      themeCard: $('#themeCard', root),
      dataCard: $('#dataCard', root),
      aboutCard: $('#aboutCard', root),
    };

    buildTheme();
    buildAbout();
    hydrateIcons(root);
    unsubscribe = store.subscribe(update);
    unwatch = watchCollapse(root);
    update(store.state);
  }

  function buildTheme() {
    refs.themeCard.replaceChildren(
      el('div', { class: 'row', style: 'padding:0;min-height:0' },
        el('span', { class: 'row__body' },
          el('span', { class: 'row__title', text: '主题' }),
          el('span', { class: 'row__sub', text: '浅色 / 深色跟随 iOS 系统色板' }),
        ),
      ),
    );
    themeSeg = segmented({
      items: [
        { value: 'system', label: '跟随系统' },
        { value: 'light', label: '浅色' },
        { value: 'dark', label: '深色' },
      ],
      value: store.state.theme,
      large: true,
      label: '主题',
      onChange: (value) => {
        store.setTheme(value);
        toast(value === 'system' ? '已跟随系统外观' : value === 'light' ? '已切换浅色' : '已切换深色');
      },
    });
    refs.themeCard.append(themeSeg.el);
  }

  function buildAbout() {
    refs.aboutCard.replaceChildren(
      iconRow({ iconName: 'scent', tone: 'green', title: '网页版本', value: '2.1.0' }),
      iconRow({ iconName: 'link', tone: 'blue', title: '连接方式', value: 'WSS / REST' }),
      iconRow({ iconName: 'doc', tone: 'grey', title: '数据格式', value: 'JSON · 1 Hz' }),
      iconRow({ iconName: 'history', tone: 'teal', title: '云端数据库', value: 'MySQL 8' }),
    );
  }

  function buildDataRows(snapshot) {
    const live = snapshot.mode === 'live';
    const online = Boolean(snapshot.presence?.device?.online);
    const dbReady = Boolean(snapshot.db?.ready);
    const signature = [snapshot.device.name, snapshot.device.interval, snapshot.sessions.length,
      Math.floor(snapshot.lastAt / 1000), live, online, snapshot.connecting, snapshot.presence?.viewers,
      dbReady, snapshot.db?.readings, snapshot.db?.sessions].join('|');
    if (signature === statusSignature) return;
    statusSignature = signature;

    refs.dataCard.replaceChildren(
      iconRow({
        iconName: 'scent', tone: live ? 'green' : 'orange', title: '数据源',
        sub: live ? '设备通过 WSS 上报并自动入库' : '设备未联网，使用本机演示数据',
        value: live ? '设备在线' : online ? '接入中' : '演示',
      }),
      iconRow({
        iconName: 'link', tone: online ? 'green' : 'grey', title: '设备状态',
        sub: snapshot.presence?.device?.lastSeen && !online ? '最近一次在线' : undefined,
        value: online ? '在线' : '离线',
      }),
      iconRow({
        iconName: 'history', tone: dbReady ? 'green' : 'grey', title: 'MySQL 数据库',
        sub: dbReady
          ? `已存 ${snapshot.db.readings} 条传感点 · ${snapshot.db.sessions} 条检测`
          : '数据库未连接或离线模式',
        value: dbReady ? '已连接' : '离线',
        onClick: () => {
          store.syncFromServer();
          toast('已刷新云端数据状态');
        },
      }),
      iconRow({
        iconName: 'doc', tone: 'blue', title: '导出历史 CSV',
        sub: '下载近 60 分钟数据库传感器记录',
        chevron: true,
        onClick: () => {
          if (!dbReady) {
            toast('云端数据库未就绪');
            return;
          }
          window.open(store.getExportCsvUrl(60), '_blank');
        },
      }),
      iconRow({
        iconName: 'wifi', tone: 'teal', title: 'Wi-Fi 配置',
        sub: '由上位机下发给 ESP32，连网后自动同步', value: '上位机',
      }),
      iconRow({
        iconName: 'refresh', tone: 'grey', title: '更新周期',
        value: snapshot.device.interval ? `${(snapshot.device.interval / 1000).toFixed(0)} 秒` : '—',
      }),
      iconRow({
        iconName: 'doc', tone: 'grey', title: '诊断日志', sub: '数据源原始 JSON', chevron: true,
        onClick: openDiagnostics,
      }),
      iconRow({
        iconName: 'refresh', tone: 'blue', title: '重新开始演示',
        sub: live ? '设备在线时不可用' : '清空曲线并从头生成数据',
        onClick: () => {
          if (!store.restartDemo()) {
            toast('当前是设备实时数据', 'green');
            return;
          }
          toast('演示数据已重置', 'green');
        },
      }),
      iconRow({
        iconName: 'trash', tone: 'red', title: '清空采样记录', destructive: true,
        value: `${snapshot.sessions.length} 条`,
        onClick: async () => {
          if (!snapshot.sessions.length) {
            toast('没有记录可以清空');
            return;
          }
          const answer = await alertDialog({
            title: '清空采样记录？',
            message: `本机保存的 ${snapshot.sessions.length} 条记录会被删除，无法恢复。`,
            actions: [
              { label: '取消', value: false },
              { label: '清空', value: true, strong: true, danger: true },
            ],
          });
          if (!answer) return;
          store.clearSessions();
          store.resetDetection();
          toast('记录已清空');
        },
      }),
    );
    hydrateIcons(refs.dataCard);
  }

  function update(snapshot) {
    themeSeg?.set(snapshot.theme);
    buildDataRows(snapshot);
    const sessionRowValue = refs.dataCard.querySelector('.row--destructive .row__value');
    if (sessionRowValue) text(sessionRowValue, `${snapshot.sessions.length} 条`);
  }

  function destroy() {
    unsubscribe?.();
    unwatch?.();
    themeSeg?.destroy?.();
  }

  return { mount, destroy, name: 'settings' };
}
