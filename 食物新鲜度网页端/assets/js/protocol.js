/* 显示用的指标与判定文案 */

export const FRESHNESS = {
  fresh: { label: '新鲜', tone: 'green' },
  ok: { label: '临期', tone: 'orange' },
  spoiled: { label: '变质', tone: 'red' },
  unknown: { label: '待判定', tone: 'grey' },
};

export const FOOD_CLASS = {
  meat: '肉类',
  fruit: '水果',
  vegetable: '蔬菜',
};

export const METRICS = {
  gas: { label: '气体阻值', short: '气体', unit: 'kΩ', field: 'rs', digits: 1, color: '--chart-gas' },
  temp: { label: '温度', short: '温度', unit: '°C', field: 'temp', digits: 1, color: '--chart-temp' },
  humi: { label: '湿度', short: '湿度', unit: '%', field: 'humi', digits: 1, color: '--chart-humi' },
  press: { label: '气压', short: '气压', unit: 'hPa', field: 'press', digits: 2, color: '--chart-press' },
  /* 辅助气体通道：SCD41 的 CO2 与 MQ-137 的 Rs；未接入时字段为 null，曲线自动跳过。 */
  co2: { label: 'CO₂ 浓度', short: 'CO₂', unit: 'ppm', field: 'co2', digits: 0, color: '--chart-co2' },
  nh3: { label: '氨气阻值', short: '氨气', unit: 'kΩ', field: 'nh3', digits: 1, color: '--chart-nh3' },
};
