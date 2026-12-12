/* 浮层、控件与导航等可复用 UI */

import { $, el, icon, text } from './dom.js';

const overlay = () => $('#overlay');

export function hydrateIcons(scope, size = 18) {
  scope.querySelectorAll('[data-icon]').forEach((node) => {
    const px = Number(node.dataset.iconSize) || size;
    node.replaceChildren(icon(node.dataset.icon, px));
  });
}

export function iconRow({
  iconName, tone = 'blue', title, sub, value, onClick,
  chevron = false, destructive = false, valueClass = '', disabled = false,
}) {
  const body = el('span', { class: 'row__body' },
    el('span', { class: 'row__title', text: title }),
    sub ? el('span', { class: 'row__sub', text: sub }) : null,
  );
  const tag = onClick ? 'button' : 'div';
  return el(tag, {
    class: `row${onClick ? ' row--action' : ''}${destructive ? ' row--destructive' : ''}`,
    type: onClick ? 'button' : null,
    onclick: onClick || null,
    disabled: onClick ? disabled : null,
  },
  iconName ? el('span', { class: `row__icon row__icon--${tone}` }, icon(iconName, 17)) : null,
  body,
  value !== undefined && value !== null ? el('span', { class: `row__value${valueClass ? ` ${valueClass}` : ''}`, text: value }) : null,
  chevron ? el('span', { class: 'row__chev' }, icon('chevronRight', 15)) : null,
  );
}

export function haptic(pattern = 8) {
  try { navigator.vibrate?.(pattern); } catch { /* 忽略 */ }
}

/* ---------- toast ---------- */

let toastNode = null;
let toastTimer = 0;

export function hideToast() {
  if (!toastNode) return;
  clearTimeout(toastTimer);
  toastNode.classList.remove('is-on');
}

export function toast(message, tone = 'plain') {
  if (!overlay()) return;
  if (!toastNode) {
    toastNode = el('div', { class: 'toast', role: 'status' });
    overlay().append(toastNode);
  }
  toastNode.className = `toast${tone === 'green' ? ' toast--green' : tone === 'red' ? ' toast--red' : ''}`;
  toastNode.replaceChildren(
    icon(tone === 'red' ? 'warning' : tone === 'green' ? 'check' : 'info', 17),
    el('span', { text: message }),
  );
  requestAnimationFrame(() => toastNode.classList.add('is-on'));
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    toastNode?.classList.remove('is-on');
  }, 2400);
}

/* ---------- 底部 sheet ---------- */

export function openSheet({ title, subtitle = '', body, foot = null, dismissible = true, onClose } = {}) {
  hideToast();
  const layer = el('div', { class: 'sheet-layer' });
  const backdrop = el('div', { class: 'sheet-backdrop' });
  const sheet = el('div', { class: 'sheet', role: 'dialog', 'aria-modal': 'true', 'aria-label': title || '面板' });
  const grabber = el('div', { class: 'sheet__grabber' });
  const titleNode = el('div', { class: 'sheet__title', text: title || '' });
  const subNode = el('div', { class: 'sheet__sub', text: subtitle || '' });
  const head = el('div', { class: 'sheet__head' },
    el('div', { class: 'sheet__heading' }, titleNode, subtitle ? subNode : null),
    el('button', { class: 'textlink', text: '取消', onclick: () => close() }),
  );
  const bodyNode = el('div', { class: 'sheet__body' });
  if (body) bodyNode.append(body);
  const footNode = el('div', { class: 'sheet__foot' });
  if (foot) footNode.append(foot);
  sheet.append(grabber, head, bodyNode, footNode);
  layer.append(backdrop, sheet);
  overlay().append(layer);

  let closed = false;
  const onKey = (event) => {
    if (event.key === 'Escape' && dismissible) close('escape');
  };
  function close(result) {
    if (closed) return;
    closed = true;
    document.removeEventListener('keydown', onKey);
    layer.classList.remove('is-open');
    setTimeout(() => layer.remove(), 360);
    onClose?.(result);
  }
  document.addEventListener('keydown', onKey);

  if (dismissible) {
    backdrop.addEventListener('click', () => close('dismiss'));
  } else {
    head.querySelector('.textlink')?.remove();
  }

  /* 下拉关闭 */
  let startY = 0;
  let dy = 0;
  let dragging = false;
  const onDown = (event) => {
    if (!dismissible) return;
    dragging = true;
    startY = event.clientY;
    dy = 0;
    sheet.classList.add('is-dragging');
    sheet.setPointerCapture?.(event.pointerId);
  };
  const onMove = (event) => {
    if (!dragging) return;
    dy = Math.max(0, event.clientY - startY);
    sheet.style.transform = `translate3d(0, ${dy}px, 0)`;
  };
  const onUp = () => {
    if (!dragging) return;
    dragging = false;
    sheet.classList.remove('is-dragging');
    sheet.style.transform = '';
    if (dy > 110) close('drag');
  };
  head.addEventListener('pointerdown', onDown);
  head.addEventListener('pointermove', onMove);
  head.addEventListener('pointerup', onUp);
  head.addEventListener('pointercancel', onUp);

  requestAnimationFrame(() => layer.classList.add('is-open'));

  const onScroll = () => head.classList.toggle('is-scrolled', bodyNode.scrollTop > 2);
  bodyNode.addEventListener('scroll', onScroll, { passive: true });

  const api = {
    layer,
    sheet,
    head,
    body: bodyNode,
    foot: footNode,
    close,
    setTitle(value) { text(titleNode, value); },
    setSubtitle(value) {
      text(subNode, value);
      if (value && !subNode.isConnected) head.querySelector('.sheet__heading')?.append(subNode);
    },
    setFoot(content) { footNode.replaceChildren(content); },
    setBody(content) { bodyNode.replaceChildren(content); },
    setDismissVisible(visible) {
      const button = head.querySelector('.textlink');
      if (button) button.style.visibility = visible ? '' : 'hidden';
    },
  };
  return api;
}

/* ---------- 居中 alert ---------- */

export function alertDialog({ title, message = '', actions = [{ label: '好', value: true, strong: true }] } = {}) {
  hideToast();
  return new Promise((resolve) => {
    const layer = el('div', { class: 'alert-layer' });
    const buttons = actions.map((action, index) => el('button', {
      class: `alert__action${action.strong ? ' alert__action--strong' : ''}${action.danger ? ' alert__action--danger' : ''}`,
      text: action.label,
      onclick: () => {
        layer.classList.remove('is-open');
        setTimeout(() => layer.remove(), 240);
        resolve(action.value ?? index);
      },
    }));
    const box = el('div', { class: 'alert', role: 'alertdialog', 'aria-modal': 'true' },
      el('div', { class: 'alert__head' },
        el('div', { class: 'alert__title', text: title }),
        message ? el('div', { class: 'alert__msg', text: message }) : null,
      ),
      el('div', { class: 'alert__actions' }, ...buttons),
    );
    layer.append(box);
    overlay().append(layer);
    requestAnimationFrame(() => layer.classList.add('is-open'));
  });
}

/* ---------- 分段控件 ---------- */

export function segmented({ items, value, onChange, large = false, label = '' }) {
  const node = el('div', {
    class: `segmented${large ? ' segmented--lg' : ''}`,
    role: 'tablist',
    'aria-label': label,
  });
  const thumb = el('div', { class: 'segmented__thumb' });
  node.append(thumb);
  const buttons = items.map((item) => {
    const button = el('button', {
      class: 'segmented__item',
      role: 'tab',
      text: item.label,
      'aria-selected': String(item.value === value),
      onclick: () => {
        haptic(6);
        api.set(item.value);
        onChange?.(item.value);
      },
    });
    node.append(button);
    return { item, button };
  });

  function layout() {
    const index = Math.max(0, items.findIndex((item) => item.value === api.value));
    const rect = node.getBoundingClientRect();
    if (!rect.width) return;
    const count = items.length;
    const width = (rect.width - 4 - (count - 1) * 2) / count;
    thumb.style.width = `${width}px`;
    thumb.style.transform = `translateX(${index * (width + 2)}px)`;
  }

  const api = {
    el: node,
    value,
    set(next) {
      if (api.value === next) return;
      api.value = next;
      buttons.forEach(({ item, button }) => button.setAttribute('aria-selected', String(item.value === next)));
      layout();
    },
  };

  const observer = new ResizeObserver(layout);
  observer.observe(node);
  requestAnimationFrame(layout);
  api.destroy = () => observer.disconnect();
  return api;
}

/* ---------- 开关 ---------- */

export function switchControl({ checked = false, onChange, label = '' }) {
  const button = el('button', {
    class: 'switch',
    role: 'switch',
    'aria-checked': String(Boolean(checked)),
    'aria-label': label,
    onclick: () => {
      const next = button.getAttribute('aria-checked') !== 'true';
      button.setAttribute('aria-checked', String(next));
      haptic(10);
      onChange?.(next);
    },
  });
  return button;
}

export function setSwitch(button, on) {
  button?.setAttribute('aria-checked', String(Boolean(on)));
}

/* ---------- 徽标 ---------- */

export function badge(label, tone = '') {
  return el('span', { class: `badge${tone ? ` badge--${tone}` : ''}`, text: label });
}

/* ---------- iOS 26 悬浮液态玻璃底栏（阿里官方双态图标 + 滑动高光胶囊） ---------- */

const TABS = [
  { route: 'device', label: '设备', icon: 'tabDevice', activeIcon: 'tabDeviceFill' },
  { route: 'monitor', label: '监测', icon: 'tabMonitor', activeIcon: 'tabMonitorFill' },
  { route: 'detect', label: '检测', icon: 'tabDetect', activeIcon: 'tabDetectFill' },
  { route: 'settings', label: '设置', icon: 'tabSettings', activeIcon: 'tabSettingsFill' },
];

let tabNodes = null;
let tabPill = null;
let tabBarEl = null;
let activeRouteKey = 'device';

function layoutTabPill() {
  if (!tabBarEl || !tabPill) return;
  const idx = Math.max(0, TABS.findIndex((t) => t.route === activeRouteKey));
  const rect = tabBarEl.getBoundingClientRect();
  if (!rect.width) return;
  const pad = 5;
  const gap = 2;
  const width = (rect.width - pad * 2 - gap * (TABS.length - 1)) / TABS.length;
  tabPill.style.width = `${width}px`;
  tabPill.style.transform = `translate3d(${idx * (width + gap)}px, 0, 0)`;
}

export function mountTabbar(root) {
  tabBarEl = root;
  tabPill = el('div', { class: 'tabbar__pill', 'aria-hidden': 'true' });
  const buttons = TABS.map((tab) => {
    const iconSlot = el('span', { class: 'tab__icon' }, icon(tab.icon, 22));
    const button = el('button', {
      class: 'tab',
      type: 'button',
      'aria-current': 'false',
      onclick: () => {
        haptic(6);
        const hash = `#/${tab.route}`;
        if (location.hash === hash) $('#scroll')?.scrollTo({ top: 0, behavior: 'smooth' });
        else location.hash = hash;
      },
    }, iconSlot, el('span', { class: 'tab__label', text: tab.label }));
    button.dataset.route = tab.route;
    return { tab, button, iconSlot };
  });
  root.replaceChildren(tabPill, ...buttons.map((b) => b.button));
  tabNodes = new Map(buttons.map((b) => [b.tab.route, b]));

  if ('ResizeObserver' in window) {
    const observer = new ResizeObserver(layoutTabPill);
    observer.observe(root);
  }
  requestAnimationFrame(layoutTabPill);
}

export function setActiveTab(route) {
  activeRouteKey = route;
  if (!tabNodes) return;
  tabNodes.forEach(({ tab, button, iconSlot }, key) => {
    const on = key === route;
    button.setAttribute('aria-current', on ? 'page' : 'false');
    iconSlot.replaceChildren(icon(on ? tab.activeIcon : tab.icon, 22));
  });
  layoutTabPill();
}

export function setTabbarVisible(visible) {
  const bar = $('#tabbar');
  if (!bar) return;
  if (!visible) {
    bar.classList.add('is-hidden');
    bar.hidden = true;
    return;
  }
  if (bar.hidden) {
    bar.hidden = false;
    bar.classList.add('is-hidden');
    requestAnimationFrame(() => requestAnimationFrame(() => bar.classList.remove('is-hidden')));
  } else {
    bar.classList.remove('is-hidden');
  }
}

/* ---------- 页面骨架 ---------- */

/** 大标题滚出视口后，导航栏浮出标题与分隔线 */
export function watchCollapse(view, onCollapse = (v) => {}) {
  const sentinel = view.querySelector('[data-collapse-anchor]');
  const bar = view.querySelector('.navbar');
  if (!sentinel || !bar || !('IntersectionObserver' in window)) return () => {};
  const observer = new IntersectionObserver(([entry]) => {
    const collapsed = !entry.isIntersecting;
    bar.classList.toggle('is-collapsed', collapsed);
    onCollapse(collapsed);
  }, { root: $('#scroll'), threshold: 0, rootMargin: '-56px 0px 0px 0px' });
  observer.observe(sentinel);
  return () => observer.disconnect();
}

export function scrollToTop() {
  $('#scroll')?.scrollTo({ top: 0 });
}
