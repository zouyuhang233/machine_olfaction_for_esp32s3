/**
 * 视觉验收截图（可选开发工具，不属于生产依赖）
 * 依赖：puppeteer-core + 本机 Chrome
 * 用法：
 *   $env:CHROME_PATH="C:\Program Files\Google\Chrome\Application\chrome.exe"
 *   node shots.mjs <输出目录>
 */
import fs from 'node:fs';
import path from 'node:path';
import puppeteer from 'puppeteer-core';

const BASE = process.env.SITE || 'https://zouyuhang.online/olfaction/';
const CHROME = process.env.CHROME_PATH || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const OUT = process.argv[2] || './shots';

fs.mkdirSync(OUT, { recursive: true });

const browser = await puppeteer.launch({
  executablePath: CHROME,
  headless: 'new',
  args: ['--no-sandbox', '--disable-gpu', '--force-device-scale-factor=1', '--hide-scrollbars'],
  defaultViewport: { width: 1440, height: 940, deviceScaleFactor: 1 },
});

const problems = [];

async function newPage() {
  const page = await browser.newPage();
  page.on('console', (msg) => {
    if (msg.type() === 'error') problems.push(`console: ${msg.text()}`);
  });
  page.on('pageerror', (err) => problems.push(`pageerror: ${err.message}`));
  page.on('requestfailed', (req) => problems.push(`requestfailed: ${req.url()} ${req.failure()?.errorText}`));
  page.on('response', (res) => {
    if (res.status() >= 400) problems.push(`http${res.status()}: ${res.url()}`);
  });
  return page;
}

async function settle(page, ms = 900) {
  // 等网络安静 + 图表动画结束（不要额外跳转，否则会截到空白页）
  await page.waitForNetworkIdle({ idleTime: 700, timeout: 45000 }).catch(() => {});
  await new Promise((r) => setTimeout(r, ms));
}

async function shot(page, name, { fullPage = true } = {}) {
  const file = path.join(OUT, `${name}.png`);
  await page.screenshot({ path: file, fullPage });
  const kb = Math.round(fs.statSync(file).size / 1024);
  console.log(`saved ${name}.png (${kb} KB)`);
}

async function open(url) {
  const page = await newPage();
  await page.goto(url, { waitUntil: 'networkidle2', timeout: 60000 });
  await settle(page);
  return page;
}

// 1) 首页 深色
let page = await open(`${BASE}?theme=dark`);
await shot(page, 'home-dark');
await page.close();

// 2) 首页 浅色
page = await open(`${BASE}?theme=light`);
await shot(page, 'home-light');
await page.close();

// 3) 数据集 深色（视口）
page = await open(`${BASE}dataset?theme=dark`);
await page.screenshot({ path: path.join(OUT, 'dataset-dark.png') });
console.log('saved dataset-dark.png');

// 4) 样本抽屉 + 波形
const row = await page.$('tbody tr');
if (row) {
  await row.click();
  await page.waitForSelector('aside .chart-wrap, aside canvas', { timeout: 15000 }).catch(() => {});
  await new Promise((r) => setTimeout(r, 1600));
  await page.screenshot({ path: path.join(OUT, 'dataset-drawer-dark.png') });
  console.log('saved dataset-drawer-dark.png');
} else {
  problems.push('dataset 页未找到样本行，抽屉截图跳过');
}
await page.close();

// 5) 数据集 浅色
page = await open(`${BASE}dataset?theme=light`);
await page.screenshot({ path: path.join(OUT, 'dataset-light.png') });
console.log('saved dataset-light.png');
await page.close();

// 6) 分析 深色 / 浅色
page = await open(`${BASE}analytics?theme=dark`);
await shot(page, 'analytics-dark');
await page.close();
page = await open(`${BASE}analytics?theme=light`);
await shot(page, 'analytics-light');
await page.close();

// 7) 版本与导出 深色
page = await open(`${BASE}export?theme=dark`);
await shot(page, 'export-dark');
await page.close();

// 8) 布局溢出检测（1440 与 390 两种宽度）
const overflow = [];
for (const width of [1440, 390]) {
  const p = await newPage();
  await p.setViewport({ width, height: 900, deviceScaleFactor: 1 });
  for (const route of ['', 'dataset', 'analytics', 'export']) {
    await p.goto(`${BASE}${route}?theme=dark`, { waitUntil: 'networkidle2', timeout: 60000 });
    await new Promise((r) => setTimeout(r, 900));
    const res = await p.evaluate(() => ({
      scrollW: document.documentElement.scrollWidth,
      clientW: document.documentElement.clientWidth,
      offenders: [...document.querySelectorAll('*')]
        .filter((el) => el.getBoundingClientRect().right > document.documentElement.clientWidth + 2)
        .slice(0, 5)
        .map((el) => `${el.tagName.toLowerCase()}.${String(el.className).slice(0, 60)} right=${Math.round(el.getBoundingClientRect().right)}`),
    }));
    if (res.scrollW > res.clientW + 2) {
      overflow.push(`${route || '/'}@${width}: scrollW=${res.scrollW} clientW=${res.clientW} :: ${res.offenders.join(' | ')}`);
    }
  }
  if (width === 390) {
    await p.goto(`${BASE}?theme=dark`, { waitUntil: 'networkidle2' });
    await new Promise((r) => setTimeout(r, 800));
    await p.screenshot({ path: path.join(OUT, 'home-mobile-dark.png') });
    console.log('saved home-mobile-dark.png');
  }
  await p.close();
}

await browser.close();

console.log('\n--- 控制台 / 网络问题 ---');
const unique = [...new Set(problems)];
if (!unique.length) console.log('无（0 error / 0 404）');
else unique.forEach((p) => console.log(p));

console.log('\n--- 横向溢出 ---');
if (!overflow.length) console.log('无');
else overflow.forEach((o) => console.log(o));
