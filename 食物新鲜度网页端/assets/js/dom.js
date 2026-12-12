/* DOM 小工具、图标、格式化 */

export const $ = (sel, root = document) => root.querySelector(sel);
export const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

export function el(tag, props, ...children) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (v === null || v === undefined || v === false) continue;
    if (k === 'class') node.className = v;
    else if (k === 'text') node.textContent = v;
    else if (k === 'html') node.innerHTML = v;
    else if (k === 'dataset') Object.assign(node.dataset, v);
    else if (k === 'style') {
      if (typeof v === 'string') node.setAttribute('style', v);
      else Object.assign(node.style, v);
    } else if (k.startsWith('on') && typeof v === 'function') {
      node.addEventListener(k.slice(2).toLowerCase(), v);
    } else if (k in node && k !== 'style') {
      try { node[k] = v; } catch { node.setAttribute(k, String(v)); }
    } else {
      node.setAttribute(k, String(v));
    }
  }
  for (const c of children.flat(3)) {
    if (c === null || c === undefined || c === false) continue;
    node.append(c.nodeType ? c : document.createTextNode(String(c)));
  }
  return node;
}

const ICONS = {
  scent: '<path d="M4 8.5c2.4-2 4.4 2 6.8 0s4.4 2 6.8 0"/><path d="M4 13c2.4-2 4.4 2 6.8 0s4.4 2 6.8 0"/><path d="M4 17.5c2.4-2 4.4 2 6.8 0s4.4 2 6.8 0"/>',
  bluetooth: '<path d="M12 3v18"/><path d="M12 3l5 4.6L7 16.6"/><path d="M12 21l5-4.6L7 7.4"/>',
  wifi: '<path d="M3.4 8.8a13 13 0 0 1 17.2 0"/><path d="M6.3 12.4a8.7 8.7 0 0 1 11.4 0"/><path d="M9.1 15.9a4.5 4.5 0 0 1 5.8 0"/><circle cx="12" cy="19.1" r="1.1" fill="currentColor" stroke="none"/>',
  thermometer: '<path d="M14 14.3V5a2 2 0 0 0-4 0v9.3a4.2 4.2 0 1 0 4 0Z"/><circle cx="12" cy="17.4" r="1.4" fill="currentColor" stroke="none"/>',
  droplet: '<path d="M12 3.6c0 0 5.4 6 5.4 9.8a5.4 5.4 0 0 1-10.8 0C6.6 9.6 12 3.6 12 3.6Z"/>',
  gauge: '<path d="M4.4 17.6a9 9 0 1 1 15.2 0"/><path d="M12 13.2l3.6-3.6"/><circle cx="12" cy="13.4" r="1.2" fill="currentColor" stroke="none"/>',
  wave: '<path d="M3 12h3.6l2.2-5.6 3.6 11.4 2.4-6 1.6 3.2H21"/>',
  chip: '<rect x="6.5" y="6.5" width="11" height="11" rx="2.4"/><path d="M9.5 3v3.2M14.5 3v3.2M9.5 17.8V21M14.5 17.8V21M3 9.5h3.2M3 14.5h3.2M17.8 9.5H21M17.8 14.5H21"/>',
  target: '<circle cx="12" cy="12" r="7.6"/><circle cx="12" cy="12" r="3.2"/><circle cx="12" cy="12" r=".9" fill="currentColor" stroke="none"/>',
  sliders: '<path d="M4 7h9M17 7h3M4 12h3M11 12h9M4 17h11M19 17h1"/><circle cx="15" cy="7" r="2"/><circle cx="9" cy="12" r="2"/><circle cx="17" cy="17" r="2"/>',
  chevronRight: '<path d="M9.5 5.5 16 12l-6.5 6.5"/>',
  chevronLeft: '<path d="M14.5 5.5 8 12l6.5 6.5"/>',
  check: '<path d="M4.8 12.6l4.6 4.6L19.4 7"/>',
  xmark: '<path d="M6.2 6.2l11.6 11.6M17.8 6.2 6.2 17.8"/>',
  plus: '<path d="M12 5v14M5 12h14"/>',
  lock: '<rect x="4.6" y="10.6" width="14.8" height="9.6" rx="2.6"/><path d="M7.8 10.6V7.9a4.2 4.2 0 0 1 8.4 0v2.7"/>',
  refresh: '<path d="M20 12a8 8 0 1 1-2.4-5.7"/><path d="M20 4.4v5.2h-5.2"/>',
  trash: '<path d="M4.4 7h15.2M9.2 7V4.8h5.6V7M6.6 7l.9 12.2h9l.9-12.2"/>',
  doc: '<path d="M7 3.2h7l4 4V21H7z"/><path d="M14 3.2V7.4h4M10 12h4.4M10 16h4.4"/>',
  info: '<circle cx="12" cy="12" r="8.4"/><path d="M12 11v5.2"/><circle cx="12" cy="8.1" r=".95" fill="currentColor" stroke="none"/>',
  warning: '<path d="M12 3.8 21 20H3z"/><path d="M12 9.6v4.6"/><circle cx="12" cy="17" r=".9" fill="currentColor" stroke="none"/>',
  sparkles: '<path d="M11 4.2l1.9 4.4 4.4 1.9-4.4 1.9L11 16.8 9.1 12.4 4.7 10.5l4.4-1.9z"/><path d="M18.2 15.4l.8 1.9 1.9.8-1.9.8-.8 1.9-.8-1.9-1.9-.8 1.9-.8z"/>',
  power: '<path d="M12 3.8v7.4"/><path d="M7.4 6.4a7.2 7.2 0 1 0 9.2 0"/>',
  arrowDown: '<path d="M12 4.6v14.8M6.2 13.6 12 19.4l5.8-5.8"/>',
  link: '<path d="M10 14a4.2 4.2 0 0 0 6 0l2.6-2.6a4.2 4.2 0 1 0-6-6L11 7"/><path d="M14 10a4.2 4.2 0 0 0-6 0l-2.6 2.6a4.2 4.2 0 1 0 6 6L13 17"/>',
  copy: '<rect x="8.4" y="8.4" width="11.2" height="11.2" rx="2.4"/><path d="M15.6 6V6a2.4 2.4 0 0 0-2.4-2.4H6A2.4 2.4 0 0 0 3.6 6v7.2A2.4 2.4 0 0 0 6 15.6"/>',
  scan: '<path d="M4 8.4V6a2 2 0 0 1 2-2h2.4M15.6 4H18a2 2 0 0 1 2 2v2.4M20 15.6V18a2 2 0 0 1-2 2h-2.4M8.4 20H6a2 2 0 0 1-2-2v-2.4"/><path d="M4 12h16"/>',
  tune: '<path d="M4 7h6M16 7h4M4 12h11M21 12h-1M4 17h3M13 17h7"/><circle cx="13" cy="7" r="2"/><circle cx="18" cy="12" r="2"/><circle cx="10" cy="17" r="2"/>',
  pause: '<path d="M9 5v14M15 5v14"/>',
  play: '<path d="M7.5 5.4 18 12 7.5 18.6z"/>',
  signal: '<path d="M4 18v-4M9.3 18v-8M14.6 18V6M20 18V3"/>',
  history: '<path d="M3.8 12a8.2 8.2 0 1 0 2.4-5.8"/><path d="M3.6 4.6v4.8h4.8"/><path d="M12 8v4.4l3 1.8"/>',
};

export const ICON_NAMES = Object.keys(ICONS);

export function icon(name, size = 24, cls = '') {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('width', size);
  svg.setAttribute('height', size);
  svg.setAttribute('fill', 'none');
  svg.setAttribute('stroke', 'currentColor');
  svg.setAttribute('stroke-width', '1.7');
  svg.setAttribute('stroke-linecap', 'round');
  svg.setAttribute('stroke-linejoin', 'round');
  svg.setAttribute('aria-hidden', 'true');
  if (cls) svg.setAttribute('class', cls);
  svg.innerHTML = ICONS[name] || '';
  return svg;
}

export const hasIcon = (name) => Boolean(ICONS[name]);

export function text(node, value) {
  if (node && node.textContent !== String(value)) node.textContent = String(value);
  return node;
}

export function toggleClass(node, cls, on) {
  if (!node) return;
  node.classList.toggle(cls, Boolean(on));
}

export function show(node, visible) {
  if (!node) return;
  node.hidden = !visible;
}

export function clamp(n, min, max) {
  return Math.min(max, Math.max(min, n));
}

export function pad2(n) {
  return String(Math.round(n)).padStart(2, '0');
}

export function clock(ts = Date.now()) {
  const d = new Date(ts);
  return `${pad2(d.getHours())}:${pad2(d.getMinutes())}:${pad2(d.getSeconds())}`;
}

export function hhmm(ts = Date.now()) {
  const d = new Date(ts);
  return `${pad2(d.getHours())}:${pad2(d.getMinutes())}`;
}

export function dateTime(ts = Date.now()) {
  const d = new Date(ts);
  return `${d.getMonth() + 1}月${d.getDate()}日 ${clock(ts)}`;
}

export function fmt(value, digits = 1) {
  if (value === null || value === undefined || !Number.isFinite(Number(value))) return '--';
  return Number(value).toFixed(digits);
}

export function signed(value, digits = 1) {
  if (!Number.isFinite(Number(value))) return '--';
  const n = Number(value);
  return `${n >= 0 ? '+' : '−'}${Math.abs(n).toFixed(digits)}`;
}

export function delay(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export function uid(prefix = 'id') {
  return `${prefix}-${Math.random().toString(36).slice(2, 8)}`;
}

export function rssiLevel(rssi) {
  if (!Number.isFinite(Number(rssi))) return 0;
  const r = Number(rssi);
  if (r >= -55) return 4;
  if (r >= -67) return 3;
  if (r >= -78) return 2;
  return 1;
}

export function copyText(value) {
  if (navigator.clipboard?.writeText) return navigator.clipboard.writeText(value);
  return Promise.reject(new Error('clipboard unavailable'));
}
