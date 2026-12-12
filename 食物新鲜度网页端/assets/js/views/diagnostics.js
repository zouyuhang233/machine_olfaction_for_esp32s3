/* 诊断日志：数据源原始收发 */

import { el, icon, clock, copyText } from '../dom.js';
import { openSheet, toast } from '../ui.js';
import * as store from '../store.js';

export function openDiagnostics() {
  let unsubscribe = () => {};
  let pinned = true;
  const list = el('div', { class: 'log' });

  const render = () => {
    const entries = store.state.log.slice(-240);
    if (!entries.length) {
      list.replaceChildren(el('div', { class: 'empty' },
        el('div', { class: 'empty__icon' }, icon('doc', 22)),
        el('div', { class: 'empty__title', text: '还没有收发记录' }),
        el('div', { class: 'empty__text', text: 'ESP32-S3 连入 WSS 后，这里会逐行显示实时 JSON 通信内容。' }),
      ));
      return;
    }
    list.replaceChildren(...entries.map((entry) => el('div', { class: `log-row${entry.dir === 'error' ? ' log-row--error' : ''}` },
      el('span', { class: 'log-time', text: clock(entry.t).slice(0, 8) }),
      el('span', { class: `log-dir log-dir--${entry.dir === 'recv' ? 'recv' : entry.dir === 'send' ? 'send' : 'error'}`,
        text: entry.dir === 'recv' ? '↓' : entry.dir === 'send' ? '↑' : '!' }),
      el('span', { class: 'log-text', text: entry.text }),
    )));
    if (pinned) requestAnimationFrame(() => { sheet.body.scrollTop = sheet.body.scrollHeight; });
  };

  const sheet = openSheet({
    title: '诊断日志',
    subtitle: 'TCP / WebSocket 原始收发 · 最多保留 360 行',
    body: list,
    dismissible: true,
    onClose: () => unsubscribe(),
  });

  unsubscribe = store.subscribeLog(() => {
    if (store.state.log.length) render();
  });
  render();

  sheet.body.addEventListener('scroll', () => {
    const { scrollTop, scrollHeight, clientHeight } = sheet.body;
    pinned = scrollHeight - scrollTop - clientHeight < 24;
  });

  sheet.setFoot(el('div', { class: 'btn-row' },
    el('button', {
      class: 'btn btn--plain',
      type: 'button',
      onclick: async () => {
        try {
          const content = store.state.log.map((entry) => {
            const mark = entry.dir === 'recv' ? '↓' : entry.dir === 'send' ? '↑' : '!';
            return `${clock(entry.t)} ${mark} ${entry.text}`;
          }).join('\n');
          await copyText(content);
          toast('已复制日志', 'green');
        } catch {
          toast('当前环境不允许读取剪贴板', 'red');
        }
      },
    }, icon('copy', 17), el('span', { text: '复制' })),
    el('button', {
      class: 'btn btn--plain',
      type: 'button',
      onclick: () => {
        store.state.log.length = 0;
        store.log('info', '日志已清空');
        render();
      },
    }, icon('trash', 17), el('span', { text: '清空' })),
  ));
  return sheet;
}
