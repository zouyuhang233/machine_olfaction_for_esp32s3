/* 设置：iOS 26 极简分组（外观、云端数据、记录管理） */

import { $ } from '../dom.js';
import * as store from '../store.js';
import { alertDialog, hydrateIcons, iconRow, segmented, toast, watchCollapse } from '../ui.js';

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
        <div class="card" style="padding:12px 14px 14px" id="themeCard"></div>
      </div>

      <div class="group">
        <div class="group__label">设备与云端</div>
        <div class="card" id="dataCard"></div>
      </div>

      <div class="group" id="dangerGroup" hidden>
        <div class="group__label">数据管理</div>
        <div class="card" id="dangerCard"></div>
      </div>

      <div class="group">
        <div class="group__label">关于</div>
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

      <p class="settings-ver">食物新鲜度 · ESP32-S3 机器嗅觉终端 · Web 2.6</p>
    `;

    refs = {
      themeCard: $('#themeCard', root),
      dataCard: $('#dataCard', root),
      dangerGroup: $('#dangerGroup', root),
      dangerCard: $('#dangerCard', root),
    };

    buildTheme();
    hydrateIcons(root);
    unsubscribe = store.subscribe(update);
    unwatch = watchCollapse(root);
    update(store.state);
  }

  function buildTheme() {
    themeSeg = segmented({
      items: [
        { value: 'system', label: '跟随系统' },
        { value: 'light', label: '浅色' },
        { value: 'dark', label: '深色' },
      ],
      value: store.state.theme,
      large: true,
      label: '外观主题',
      onChange: (value) => {
        store.setTheme(value);
        toast(value === 'system' ? '已跟随系统' : value === 'light' ? '已切换浅色' : '已切换深色');
      },
    });
    refs.themeCard.replaceChildren(themeSeg.el);
  }

  function buildDataRows(snapshot) {
    const live = snapshot.mode === 'live';
    const online = Boolean(snapshot.presence?.device?.online);
    const dbReady = Boolean(snapshot.db?.ready);
    const signature = [
      live,
      online,
      dbReady,
      snapshot.db?.readings,
      snapshot.db?.sessions,
      snapshot.sessions.length,
    ].join('|');
    if (signature === statusSignature) return;
    statusSignature = signature;

    refs.dataCard.replaceChildren(
      iconRow({
        iconName: 'cloud',
        tone: live ? 'green' : online ? 'blue' : 'grey',
        title: '终端连接',
        sub: live ? 'ESP32-S3 已接入实时 WSS 通道' : '由 PC 上位机配网后自动上线',
        value: live ? '在线' : online ? '接入中' : '离线',
      }),
      iconRow({
        iconName: 'database',
        tone: dbReady ? 'teal' : 'grey',
        title: 'MySQL 数据库',
        sub: dbReady ? `传感点 ${snapshot.db.readings} 条 · 检测 ${snapshot.db.sessions} 条` : '等待数据库就绪',
        value: dbReady ? '已连接' : '离线',
        onClick: () => {
          store.syncFromServer();
          toast('已同步最新云端统计');
        },
      }),
    );
    hydrateIcons(refs.dataCard);

    refs.dangerGroup.hidden = snapshot.sessions.length === 0;
    if (snapshot.sessions.length > 0) {
      refs.dangerCard.replaceChildren(
        iconRow({
          iconName: 'trash',
          tone: 'red',
          title: '清空云端检测记录',
          destructive: true,
          value: `${snapshot.sessions.length} 条`,
          onClick: async () => {
            const answer = await alertDialog({
              title: '清空云端检测记录？',
              message: `数据库中的 ${snapshot.sessions.length} 条检测记录将被永久删除。`,
              actions: [
                { label: '取消', value: false },
                { label: '清空', value: true, strong: true, danger: true },
              ],
            });
            if (!answer) return;
            store.clearSessions();
            store.resetDetection();
            toast('已清空');
          },
        }),
      );
      hydrateIcons(refs.dangerCard);
    }
  }

  function update(snapshot) {
    themeSeg?.set(snapshot.theme);
    buildDataRows(snapshot);
  }

  function destroy() {
    unsubscribe?.();
    unwatch?.();
    themeSeg?.destroy?.();
  }

  return { mount, destroy, name: 'settings' };
}
