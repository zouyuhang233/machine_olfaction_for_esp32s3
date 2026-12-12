/* 演示数据源：不访问硬件，按 1 Hz 生成与设备一致的 JSON 行 */

import { delay } from './dom.js';

export class SimTransport {
  constructor({ onLine, onState, onLog } = {}) {
    this.onLine = onLine;
    this.onState = onState;
    this.onLog = onLog;
    this.timers = new Set();
    this.stopped = false;
    this.startedAt = 0;
    this.sample = 0;
  }

  emit(phase, detail = {}) {
    this.onState?.(phase, detail);
  }

  emitLine(payload) {
    if (this.stopped) return;
    const line = JSON.stringify(payload);
    this.onLog?.('recv', line);
    this.onLine?.(line, payload);
  }

  later(ms, fn) {
    const timer = setTimeout(() => {
      this.timers.delete(timer);
      if (!this.stopped) fn();
    }, ms);
    this.timers.add(timer);
  }

  async start() {
    this.stopped = false;
    this.startedAt = Date.now();
    this.emit('connecting');
    await delay(320);
    this.emit('ready');
    this.later(160, () => {
      this.emitLine({ type: 'hello', device: 'Olfaction-ESP32', fw: '1.0.0-demo', interval_ms: 1000 });
    });
    this.tick();
  }

  tick() {
    if (this.stopped) return;
    const t = (Date.now() - this.startedAt) / 1000;
    this.sample += 1;
    const noise = (Math.random() - 0.5);
    const temp = 27.2 + Math.sin(t / 90) * 0.62 + noise * 0.06;
    const humi = 56.7 + Math.sin(t / 120 + 1.1) * 1.7 + noise * 0.12;
    const press = 1009.02 + Math.sin(t / 210) * 1.1 + noise * 0.04;
    const rs = 32.5 + Math.sin(t / 46) * 3.2 + Math.sin(t / 16.5) * 1.05 + noise * 0.35;
    this.emitLine({
      type: 'sensor',
      ms: Date.now() - this.startedAt,
      temp_c: Number(temp.toFixed(2)),
      humidity_pct: Number(humi.toFixed(2)),
      pressure_hpa: Number(press.toFixed(2)),
      gas_kohm: Number(rs.toFixed(2)),
      valid: true,
      gas_valid: true,
      heat_stable: this.sample > 3,
      present: true,
      chip_id: 97,
      variant_id: 2,
      sample: this.sample,
    });
    this.later(1000, () => this.tick());
  }

  async send(payload, timeoutMs = 1600) {
    if (this.stopped) throw new Error('演示数据源已关闭');
    const id = payload.id ?? 0;
    this.onLog?.('send', JSON.stringify({ ...payload, id }));
    if (payload.cmd === 'detect.start') {
      this.later(1100, () => this.emitLine({ type: 'detect.progress', progress: 0.34 }));
      this.later(2100, () => this.emitLine({ type: 'detect.progress', progress: 0.68 }));
      this.later(3300, () => this.emitLine({
        type: 'detect.result',
        food_class: 'meat',
        freshness: 'fresh',
        confidence: 0.86,
        score: 0.24,
        model: 'tm-v1-demo',
        sample: this.sample,
      }));
    }
    return { id, type: 'ack' };
  }

  async stop() {
    this.stopped = true;
    this.timers.forEach((timer) => clearTimeout(timer));
    this.timers.clear();
    this.emit('closed');
  }
}
