/**
 * 浏览器内写操作链路验收：抽屉 → 审核弹窗 → 输入令牌 → 提交 PATCH → 状态更新
 * 用法：$env:DATASET_TOKEN="..."; node ui-write-test.mjs
 */
import puppeteer from 'puppeteer-core';

const BASE = process.env.SITE || 'https://zouyuhang.online/olfaction/';
const CHROME = process.env.CHROME_PATH || 'C:/Program Files/Google/Chrome/Application/chrome.exe';
const TOKEN = String(process.env.DATASET_TOKEN || '').trim();

const problems = [];
let pass = 0;
const fails = [];
const ok = (name, cond, detail) => {
  if (cond) { pass += 1; console.log(`PASS  ${name}${detail ? `  ${detail}` : ''}`); }
  else { fails.push(name); console.log(`FAIL  ${name}${detail ? `  ${detail}` : ''}`); }
};

const browser = await puppeteer.launch({
  executablePath: CHROME,
  headless: 'new',
  args: ['--no-sandbox', '--disable-gpu', '--hide-scrollbars'],
  defaultViewport: { width: 1440, height: 940, deviceScaleFactor: 1 },
});
const page = await browser.newPage();
page.on('console', (m) => { if (m.type() === 'error') problems.push(m.text()); });
page.on('pageerror', (e) => problems.push(`pageerror: ${e.message}`));
page.on('response', (r) => { if (r.status() >= 400) problems.push(`http${r.status()} ${r.url()}`); });

const clickByText = async (text) => page.evaluate((t) => {
  const nodes = [...document.querySelectorAll('button, a')];
  const el = nodes.find((n) => (n.textContent || '').trim().includes(t));
  if (!el) return false;
  el.click();
  return true;
}, text);

const badgeTexts = async () => page.$$eval('aside span.chip', (els) => els.map((e) => (e.textContent || '').trim()));

try {
  await page.goto(`${BASE}dataset?theme=dark`, { waitUntil: 'networkidle2', timeout: 60000 });
  await page.waitForSelector('tbody tr', { timeout: 20000 });
  const rows = await page.$$('tbody tr');
  ok('样本表存在', rows.length > 0, `rows=${rows.length}`);

  await rows[0].click();
  await page.waitForSelector('aside', { timeout: 15000 });
  await new Promise((r) => setTimeout(r, 1200));
  const before = await badgeTexts();
  ok('抽屉打开且显示标签', before.length >= 2, before.join(' / '));

  const opened = await clickByText('剔除');
  ok('点击「剔除」弹出令牌闸门', opened);
  await page.waitForSelector('#dataset-token', { timeout: 10000 });
  ok('令牌弹窗出现', true);

  // 先用错误令牌验证鉴权
  await page.type('#dataset-token', 'wrong-token-should-fail');
  await clickByText('校验并保存');
  await new Promise((r) => setTimeout(r, 1800));
  const wrongErr = await page.$$eval('form .text-rose', (els) => els.map((e) => (e.textContent || '').trim()).join(' '));
  ok('错误令牌被拒绝并提示', /令牌校验失败|无效|失败/.test(wrongErr), wrongErr.slice(0, 60));

  // 全选覆盖后输入真实令牌
  await page.click('#dataset-token');
  await page.keyboard.down('Control');
  await page.keyboard.press('KeyA');
  await page.keyboard.up('Control');
  await page.keyboard.press('Backspace');
  await page.type('#dataset-token', TOKEN);
  const typedLen = await page.$eval('#dataset-token', (el) => el.value.length);
  ok('输入框已替换为真实令牌', typedLen === TOKEN.length, `len=${typedLen}`);
  await clickByText('校验并保存');
  await page.waitForSelector('#dataset-token', { hidden: true, timeout: 12000 }).catch(() => {});
  const modalGone = (await page.$('#dataset-token')) === null;
  ok('正确令牌通过校验且弹窗关闭', modalGone);

  await new Promise((r) => setTimeout(r, 2500));
  const after = await badgeTexts();
  ok('样本标签已更新为「已剔除」', after.includes('已剔除'), after.join(' / '));

  const toast = await page.evaluate(() => document.body.innerText.includes('已标记剔除'));
  ok('出现成功提示', toast);

  await page.screenshot({ path: process.env.SHOT_PATH || './ui-write-test.png' });
  ok('控件台无错误', problems.length === 0, problems.slice(0, 3).join(' | '));
} catch (err) {
  fails.push(`异常: ${err.message}`);
  console.error('执行异常:', err.message);
} finally {
  await browser.close();
}

console.log(`\n== UI WRITE RESULT: ${pass} passed, ${fails.length} failed ==`);
if (fails.length) { console.log(`FAILED: ${fails.join(' | ')}`); process.exitCode = 1; }
