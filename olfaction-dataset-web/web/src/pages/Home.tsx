import { useEffect, useRef, useState } from 'react';
import { Link } from 'react-router-dom';
import gsap from 'gsap';
import { ScrollTrigger } from 'gsap/ScrollTrigger';
import { useGSAP } from '@gsap/react';
import {
  ArrowRight, ArrowUpRight, Check, Copy, Cpu, Database, Download, Flame, FlaskConical, Sparkles, Wind,
} from 'lucide-react';
import { useOverview } from '../app/OverviewContext';
import { HeroOlfactionScene } from '../components/HeroOlfactionScene';
import { Tilt3D } from '../components/Tilt3D';
import { SpotlightCard } from '../components/SpotlightCard';
import { QrCodeSvg } from '../components/QrCodeSvg';
import { fmtNum } from '../lib/format';

gsap.registerPlugin(useGSAP, ScrollTrigger);

const H5_PUBLIC_URL = 'https://zouyuhang.online/host-h5/';
const ASSET_BASE = import.meta.env.BASE_URL;

const HOST_DOWNLOADS = {
  version: 'v2.4',
  exe: {
    href: `${ASSET_BASE}downloads/MSF-TM_FFE_Host_Win64.exe`,
    filename: 'MSF-TM_FFE_Host_Win64.exe',
    size: '30.95 MB',
    sha256: '9e3a5d8cbd68b43ae2026feb180cac1218736027cb7aa5aca7fd44b3c09fb007',
  },
  zip: {
    href: `${ASSET_BASE}downloads/MSF-TM_FFE_Host_Win64.zip`,
    filename: 'MSF-TM_FFE_Host_Win64.zip',
    size: '30.88 MB',
  },
};

const QT_VIEWS = [
  { id: 'monitor', label: '实时波形', img: `${ASSET_BASE}showcase/qt-monitor-light.png` },
  { id: 'dataset-dark', label: '数据采集 · 深色', img: `${ASSET_BASE}showcase/qt-dataset-dark.png` },
  { id: 'dataset-light', label: '数据采集 · 浅色', img: `${ASSET_BASE}showcase/qt-dataset-light.png` },
] as const;

const H5_VIEWS = [
  { id: 'device', label: '设备', img: `${ASSET_BASE}showcase/h5-device.png` },
  { id: 'monitor', label: '监测', img: `${ASSET_BASE}showcase/h5-monitor.png` },
  { id: 'detect', label: '检测', img: `${ASSET_BASE}showcase/h5-detect.png` },
] as const;

const SENSOR_CARDS = [
  {
    icon: Flame,
    accent: 'emerald' as const,
    iconTone: 'border-emerald/35 bg-emerald/12 text-emerald',
    title: 'BME690 温度调制',
    desc: '300 °C 脉冲激发气敏层，同步绝对湿度补偿',
    metric: 'VOC · T / RH / P',
  },
  {
    icon: Wind,
    accent: 'cyan' as const,
    iconTone: 'border-cyan/35 bg-cyan/12 text-cyan',
    title: 'SCD41 光声 CO₂',
    desc: '光声红外传感，捕捉微生物呼吸与发酵产气',
    metric: '400 – 5000 ppm',
  },
  {
    icon: FlaskConical,
    accent: 'amber' as const,
    iconTone: 'border-amber/35 bg-amber/12 text-amber',
    title: 'MQ137 氨气传感',
    desc: '特异性捕捉高蛋白腐败释放的 NH₃ 特征响应',
    metric: 'NH₃ · 5 – 500 ppm',
  },
] as const;

const SYSTEM_CARDS = [
  {
    icon: Cpu,
    accent: 'violet' as const,
    iconTone: 'border-violet/35 bg-violet/12 text-violet',
    title: 'ESP32-S3 端侧核心',
    desc: '双核 240 MHz + 8 MB PSRAM，三路传感与 BLE / Wi-Fi / WSS 并发运行',
    metric: 'BLE · UART · WSS',
  },
  {
    icon: Database,
    accent: 'emerald' as const,
    iconTone: 'border-emerald/35 bg-emerald/12 text-emerald',
    title: '防泄露科研数据集',
    desc: '物理批次 70/15/15 分层切分，自动计算特征并支持 CSV / JSONL 导出',
    metric: 'CSV · JSONL · SHA-256',
  },
] as const;

type SlideItem = {
  readonly id: string;
  readonly label: string;
  readonly img: string;
};

/** 方向感知丝滑轮播容器：所有图片预加载叠放，切换时无白闪，带横向位移 + 景深缩放 + 淡入淡出 */
function AnimatedSlideDeck({
  items,
  activeIdx,
  prevIdx,
  aspectClass,
  altPrefix,
}: {
  items: readonly SlideItem[];
  activeIdx: number;
  prevIdx: number;
  aspectClass: string;
  altPrefix: string;
}) {
  const forward = activeIdx >= prevIdx;

  return (
    <div className={`relative w-full overflow-hidden ${aspectClass}`}>
      {items.map((item, idx) => {
        const isActive = idx === activeIdx;
        let transform = 'translate3d(0, 0, 0) scale(1)';
        if (!isActive) {
          if (idx === prevIdx) {
            transform = forward
              ? 'translate3d(-9%, 0, 0) scale(0.96)'
              : 'translate3d(9%, 0, 0) scale(0.96)';
          } else {
            transform = idx > activeIdx
              ? 'translate3d(10%, 0, 0) scale(0.96)'
              : 'translate3d(-10%, 0, 0) scale(0.96)';
          }
        }

        return (
          <img
            key={item.id}
            src={item.img}
            alt={`${altPrefix} - ${item.label}`}
            className="absolute inset-0 h-full w-full object-cover object-top will-change-transform"
            style={{
              opacity: isActive ? 1 : 0,
              transform,
              zIndex: isActive ? 2 : idx === prevIdx ? 1 : 0,
              transition:
                'transform 520ms cubic-bezier(0.22, 1, 0.36, 1), opacity 420ms cubic-bezier(0.22, 1, 0.36, 1)',
              pointerEvents: isActive ? 'auto' : 'none',
            }}
          />
        );
      })}
    </div>
  );
}

export function Home() {
  const { data } = useOverview();
  const rootRef = useRef<HTMLDivElement | null>(null);

  const [qtViewIdx, setQtViewIdx] = useState(0);
  const [qtPrevIdx, setQtPrevIdx] = useState(0);
  const [qtHoverAuto, setQtHoverAuto] = useState(false);

  const [h5ViewIdx, setH5ViewIdx] = useState(0);
  const [h5PrevIdx, setH5PrevIdx] = useState(0);
  const [h5HoverAuto, setH5HoverAuto] = useState(false);

  const [copiedKey, setCopiedKey] = useState<string | null>(null);

  const selectQt = (next: number) => {
    setQtViewIdx((cur) => {
      if (cur === next) return cur;
      setQtPrevIdx(cur);
      return next;
    });
  };

  const selectH5 = (next: number) => {
    setH5ViewIdx((cur) => {
      if (cur === next) return cur;
      setH5PrevIdx(cur);
      return next;
    });
  };

  // 鼠标悬浮在展示屏幕区域时自动丝滑轮播；悬停到具体胶囊标签时锁定到该标签
  useEffect(() => {
    if (!qtHoverAuto) return undefined;
    const id = window.setInterval(() => {
      setQtViewIdx((cur) => {
        setQtPrevIdx(cur);
        return (cur + 1) % QT_VIEWS.length;
      });
    }, 2400);
    return () => window.clearInterval(id);
  }, [qtHoverAuto]);

  useEffect(() => {
    if (!h5HoverAuto) return undefined;
    const id = window.setInterval(() => {
      setH5ViewIdx((cur) => {
        setH5PrevIdx(cur);
        return (cur + 1) % H5_VIEWS.length;
      });
    }, 2400);
    return () => window.clearInterval(id);
  }, [h5HoverAuto]);

  const device = data?.device;
  const snap = data?.snapshot;
  const stats = data?.stats;
  const online = Boolean(device?.online);

  const copyText = (key: string, text: string) => {
    navigator.clipboard?.writeText(text).then(() => {
      setCopiedKey(key);
      setTimeout(() => setCopiedKey((cur) => (cur === key ? null : cur)), 1800);
    }).catch(() => {});
  };

  useGSAP(
    () => {
      // 首屏轻快入场（不与页面级切入动画冲突，避免延迟发沉）
      gsap.from('.hero-in', {
        y: 16,
        opacity: 0,
        duration: 0.55,
        stagger: 0.06,
        ease: 'power3.out',
        clearProps: 'transform,opacity',
      });

      // 桌面 3D 屏幕随滚动微幅展开入场（适配左右布局）
      gsap.fromTo(
        '.desktop-3d-stage',
        { rotateY: 8, scale: 0.96, y: 24, opacity: 0.8 },
        {
          rotateY: 0,
          scale: 1,
          y: 0,
          opacity: 1,
          ease: 'none',
          scrollTrigger: {
            trigger: '#desktop-host',
            start: 'top 88%',
            end: 'top 34%',
            scrub: 0.7,
          },
        },
      );

      // H5 3D 手机随滚动微悬浮视差
      gsap.fromTo(
        '.phone-3d-stage',
        { y: 32, rotateY: -10 },
        {
          y: -14,
          rotateY: 0,
          ease: 'none',
          scrollTrigger: {
            trigger: '#mobile-h5',
            start: 'top 90%',
            end: 'bottom 20%',
            scrub: 0.9,
          },
        },
      );

      // 其余区块流光浮现
      gsap.utils.toArray<HTMLElement>('.sec-reveal').forEach((el) => {
        gsap.from(el, {
          y: 30,
          opacity: 0,
          duration: 0.8,
          ease: 'power3.out',
          clearProps: 'transform,opacity',
          scrollTrigger: {
            trigger: el,
            start: 'top 85%',
            once: true,
          },
        });
      });
    },
    { scope: rootRef },
  );

  return (
    <div ref={rootRef} className="relative overflow-x-clip">
      {/* ====================================================================
          1 · 首屏 Hero：全幅无边界 3D 沉浸式舞台 + 悬浮液态玻璃遥测
         ==================================================================== */}
      <section className="hero-stage-bg relative -mt-[68px] overflow-x-clip pt-[68px]">
        {/* 零 filter:blur 损耗的纯径向极光 + 极淡科技暗格 */}
        <div aria-hidden className="aurora-orb hero-orb-cyan absolute -left-24 top-10 h-[420px] w-[420px]" />
        <div aria-hidden className="aurora-orb--slow hero-orb-emerald absolute right-0 top-12 h-[500px] w-[500px]" />
        <div className="grid-veil pointer-events-none absolute inset-0 opacity-75" />

        {/* 全幅无边界 Three.js 3D 画布：铺满整个 Hero 宽与高，零方框裁切 */}
        <div className="absolute inset-0 z-0">
          <HeroOlfactionScene className="h-full w-full" online={online} desktopOffsetRatio={0.21} />
        </div>

        {/* 底部柔和羽化融入页面背景，不截断 3D 粒子 */}
        <div
          aria-hidden
          className="pointer-events-none absolute inset-x-0 bottom-0 z-[1] h-24 bg-gradient-to-t from-canvas via-canvas/45 to-transparent"
        />

        <div className="pointer-events-none relative z-10 mx-auto grid max-w-[1160px] grid-cols-1 items-center gap-8 px-5 pb-16 pt-10 sm:px-6 lg:min-h-[670px] lg:grid-cols-12 lg:pb-20 lg:pt-12">
          {/* 左：论文题目主标题 + 双扫光主按钮 */}
          <div className="lg:col-span-6">
            <h1 className="hero-in text-[28px] font-semibold leading-[1.24] tracking-[-0.025em] text-ink sm:text-[34px] lg:text-[38px]">
              <span className="block">基于 ESP32-S3 端侧智能的</span>
              <span className="text-chrome mt-1.5 block">食物新鲜度检测系统设计与实现</span>
            </h1>

            <p className="hero-in mt-5 text-[15px] leading-7 text-muted">
              BME690 · SCD41 · MQ137 三路融合与温度调制感知
            </p>

            <div className="hero-in pointer-events-auto mt-9 flex flex-wrap items-center gap-3.5">
              <a
                href="#desktop-host"
                className="btn btn-primary btn-sheen h-12 rounded-full px-6 text-[14px] shadow-[0_16px_38px_-12px_rgba(16,185,129,0.88)]"
              >
                <Download size={16} />
                下载上位机
              </a>

              <a
                href={H5_PUBLIC_URL}
                target="_blank"
                rel="noreferrer"
                className="btn btn-sheen glass-3d h-12 rounded-full px-6 text-[14px] hover:border-cyan/45 hover:text-cyan"
              >
                打开 H5 终端
                <ArrowUpRight size={15} />
              </a>
            </div>
          </div>

          {/* 右：开放式 3D 交互区（无边框容器）+ 底部悬浮液态玻璃实时遥测胶囊 */}
          <div className="relative flex min-h-[360px] flex-col justify-between sm:min-h-[440px] lg:col-span-6 lg:min-h-[540px]">
            <div className="flex justify-end pt-2">
              <div className="glass-3d inline-flex items-center gap-1.5 rounded-full px-3 py-1 text-[11.5px] text-muted opacity-80">
                <Sparkles size={12} className="text-emerald" />
                任意处拖拽旋转 360°
              </div>
            </div>

            {/* 悬浮实时数字胶囊（纯数字，少文字） */}
            <div className="pointer-events-auto glass-3d mx-auto flex w-full max-w-[520px] flex-wrap items-center justify-between gap-x-5 gap-y-2 rounded-full px-5 py-3 text-[13px]">
              <div className="flex items-center gap-2">
                <span
                  className={`h-2 w-2 rounded-full ${
                    online ? 'bg-emerald shadow-[0_0_10px_#10b981]' : 'bg-faint'
                  }`}
                />
                <span className="font-medium text-ink">{online ? '实时在线' : '离线'}</span>
              </div>

              <div className="tnum flex flex-wrap items-center gap-x-5 gap-y-1 text-muted">
                <span>
                  Rs <strong className="font-semibold text-emerald">{snap?.gas_kohm != null ? `${fmtNum(snap.gas_kohm, 1)} kΩ` : '--'}</strong>
                </span>
                <span>
                  CO₂ <strong className="font-semibold text-cyan">{snap?.co2_ppm != null ? `${fmtNum(snap.co2_ppm, 0)} ppm` : '--'}</strong>
                </span>
                <span>
                  <strong className="font-semibold text-ink">{snap?.temp_c != null ? `${fmtNum(snap.temp_c, 1)} °C` : '--'}</strong>
                </span>
                <span>
                  <strong className="font-semibold text-ink">{snap?.humidity_pct != null ? `${fmtNum(snap.humidity_pct, 0)}%` : '--'}</strong>
                </span>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* ====================================================================
          2 · 桌面上位机：左右分布（左 3D 悬浮显示器 + 右精简介绍与流光下载）
         ==================================================================== */}
      <section
        id="desktop-host"
        className="relative mx-auto max-w-[1160px] scroll-mt-24 px-5 pt-16 sm:px-6 sm:pt-24"
      >
        <SpotlightCard
          accent="emerald"
          maxTilt={1.8}
          innerClassName="relative overflow-hidden px-6 py-8 sm:px-10 sm:py-9"
        >
          <div
            aria-hidden
            className="aurora-orb hero-orb-emerald absolute -left-24 -top-24 h-80 w-80"
          />

          <div className="relative grid grid-cols-1 items-center gap-8 lg:grid-cols-12 lg:gap-10">
            {/* 左：3D 悬浮屏幕舞台 + 悬浮即切丝滑轮播胶囊 */}
            <div className="relative lg:col-span-7" style={{ perspective: '1300px' }}>
              <div
                aria-hidden
                className="stage-pedestal absolute bottom-10 left-1/2 h-20 w-[78%] -translate-x-1/2 rounded-full"
              />

              <div
                className="desktop-3d-stage will-change-transform"
                onMouseEnter={() => setQtHoverAuto(true)}
                onMouseLeave={() => setQtHoverAuto(false)}
              >
                <Tilt3D maxTilt={6.5} className="w-full">
                  <div className="desktop-stage-frame">
                    <div className="overflow-hidden rounded-[12px] bg-black/35">
                      <AnimatedSlideDeck
                        items={QT_VIEWS}
                        activeIdx={qtViewIdx}
                        prevIdx={qtPrevIdx}
                        aspectClass="aspect-[16/10]"
                        altPrefix="Qt 桌面上位机"
                      />
                    </div>
                  </div>
                </Tilt3D>
              </div>

              <div className="mt-5 flex justify-center">
                <div
                  className="inline-flex items-center gap-1 rounded-full border border-line/10 bg-canvas/55 p-1 backdrop-blur-md"
                  onMouseEnter={() => setQtHoverAuto(false)}
                >
                  {QT_VIEWS.map((view, idx) => (
                    <button
                      key={view.id}
                      type="button"
                      onMouseEnter={() => selectQt(idx)}
                      onFocus={() => selectQt(idx)}
                      onClick={() => selectQt(idx)}
                      className={`rounded-full px-3.5 py-1.5 text-[12.5px] transition-all duration-200 ${
                        qtViewIdx === idx
                          ? 'bg-line/[0.14] font-medium text-ink shadow-[inset_0_1px_0_rgba(255,255,255,0.2)]'
                          : 'text-muted hover:text-ink'
                      }`}
                    >
                      {view.label}
                    </button>
                  ))}
                </div>
              </div>
            </div>

            {/* 右：少字介绍 + Windows 安装包流光下载区 */}
            <div className="lg:col-span-5">
              <h2 className="text-[30px] font-semibold tracking-[-0.03em] text-ink sm:text-[38px]">
                Qt 6 桌面上位机
              </h2>
              <p className="mt-3 text-[15px] leading-7 text-muted">
                BLE 与串口双模 · 多通道波形 · 三阶段直传采集
              </p>

              <div className="mt-6 flex flex-wrap gap-2 text-[12.5px] text-muted">
                <span className="glass-3d rounded-full px-3.5 py-1.5">Rs / CO₂ / NH₃ / 温湿压</span>
                <span className="glass-3d rounded-full px-3.5 py-1.5">Wi-Fi 配网</span>
                <span className="glass-3d rounded-full px-3.5 py-1.5">断网离线补传</span>
              </div>

              <div className="mt-8 space-y-3">
                <a
                  href={HOST_DOWNLOADS.exe.href}
                  download={HOST_DOWNLOADS.exe.filename}
                  className="btn btn-primary btn-sheen h-12 w-full justify-between rounded-2xl px-5 text-[14px] shadow-[0_14px_32px_-12px_rgba(16,185,129,0.85)]"
                >
                  <span className="flex items-center gap-2">
                    <Download size={16} />
                    下载 Windows 绿色版 (.exe)
                  </span>
                  <span className="tnum text-[12.5px] opacity-85">{HOST_DOWNLOADS.exe.size}</span>
                </a>

                <div className="flex items-center justify-between gap-2 pt-1 text-[12.5px] text-muted">
                  <a
                    href={HOST_DOWNLOADS.zip.href}
                    download={HOST_DOWNLOADS.zip.filename}
                    className="btn glass-3d h-9 flex-1 rounded-xl text-[12.5px]"
                  >
                    便携压缩包 (.zip · {HOST_DOWNLOADS.zip.size})
                  </a>
                  <button
                    type="button"
                    onClick={() => copyText('exe-sha', HOST_DOWNLOADS.exe.sha256)}
                    className="btn glass-3d h-9 rounded-xl px-3.5 text-[12px]"
                    title="复制 EXE SHA-256 校验值"
                  >
                    {copiedKey === 'exe-sha' ? <Check size={13} className="text-emerald" /> : <Copy size={13} />}
                    {copiedKey === 'exe-sha' ? '已复制' : 'SHA-256'}
                  </button>
                </div>

                <div className="tnum pt-1 text-[12px] text-faint">
                  Windows 10 / 11 (x64) · {HOST_DOWNLOADS.version} · 免安装内置运行时
                </div>
              </div>
            </div>
          </div>
        </SpotlightCard>
      </section>

      {/* ====================================================================
          3 · 移动端 H5：紧凑精致暗夜极光舞台 + 3D 钛金属 iPhone + 悬浮丝滑轮播
         ==================================================================== */}
      <section
        id="mobile-h5"
        className="sec-reveal mx-auto max-w-[1160px] scroll-mt-24 px-5 pt-16 sm:px-6 sm:pt-24"
      >
        <SpotlightCard
          accent="cyan"
          maxTilt={2}
          innerClassName="relative overflow-hidden px-6 py-8 sm:px-12 sm:py-9"
        >
          {/* 舞台内动态极光（纯径向渐变零 blur 损耗） */}
          <div
            aria-hidden
            className="aurora-orb hero-orb-cyan absolute -right-24 -top-24 h-80 w-80"
          />
          <div
            aria-hidden
            className="aurora-orb--slow hero-orb-emerald absolute -bottom-24 left-12 h-72 w-72"
          />

          <div className="relative grid grid-cols-1 items-center gap-8 lg:grid-cols-12">
            {/* 左：少字高亮操作 + 磨砂玻璃扫码卡 */}
            <div className="lg:col-span-6">
              <h2 className="text-[30px] font-semibold tracking-[-0.03em] text-ink sm:text-[38px]">
                掌上实时终端 H5
              </h2>
              <p className="mt-2.5 text-[15px] leading-7 text-muted">
                免安装 · WSS 1 秒同步 · 云端历史与快捷检测
              </p>

              <div className="mt-6 flex flex-wrap items-center gap-3">
                <a
                  href={H5_PUBLIC_URL}
                  target="_blank"
                  rel="noreferrer"
                  className="btn btn-sheen h-11 rounded-full border-cyan/50 bg-gradient-to-r from-cyan to-emerald px-6 text-[14px] font-semibold text-[#04141A] shadow-[0_14px_34px_-12px_rgba(6,182,212,0.85)]"
                >
                  立即打开 H5
                  <ArrowUpRight size={16} />
                </a>

                <button
                  type="button"
                  onClick={() => copyText('h5-url', H5_PUBLIC_URL)}
                  className="btn glass-3d h-11 rounded-full px-5 text-[13.5px]"
                >
                  {copiedKey === 'h5-url' ? <Check size={14} className="text-emerald" /> : <Copy size={14} />}
                  {copiedKey === 'h5-url' ? '链接已复制' : '复制链接'}
                </button>
              </div>

              {/* 精致玻璃扫码浮卡 */}
              <div className="glass-3d mt-7 inline-flex items-center gap-4 rounded-2xl p-3.5 pr-6">
                <QrCodeSvg value={H5_PUBLIC_URL} size={92} />
                <div>
                  <div className="text-[14px] font-medium text-ink">手机扫码打开</div>
                  <div className="mt-1 text-[12.5px] text-muted">zouyuhang.online/host-h5/</div>
                </div>
              </div>
            </div>

            {/* 右：更精致紧凑的 3D 钛金属 iPhone 视差舞台 + 悬浮即切轮播 */}
            <div className="relative flex flex-col items-center lg:col-span-6" style={{ perspective: '1200px' }}>
              <div
                aria-hidden
                className="stage-pedestal absolute bottom-8 h-16 w-56 rounded-full"
              />

              <div
                className="phone-3d-stage will-change-transform"
                onMouseEnter={() => setH5HoverAuto(true)}
                onMouseLeave={() => setH5HoverAuto(false)}
              >
                <Tilt3D maxTilt={11} className="w-[220px] sm:w-[236px]">
                  <div className="iphone-titanium-frame relative !rounded-[40px] !p-[8px]">
                    <div
                      aria-hidden
                      className="pointer-events-none absolute left-1/2 top-[14px] z-20 h-[16px] w-[64px] -translate-x-1/2 rounded-full bg-black"
                    />
                    <div className="overflow-hidden rounded-[32px] bg-[#06090F]">
                      <AnimatedSlideDeck
                        items={H5_VIEWS}
                        activeIdx={h5ViewIdx}
                        prevIdx={h5PrevIdx}
                        aspectClass="aspect-[9/19.2]"
                        altPrefix="H5 移动端"
                      />
                    </div>
                  </div>
                </Tilt3D>
              </div>

              {/* 悬浮即切液态玻璃胶囊 */}
              <div
                className="mt-5 inline-flex items-center gap-1 rounded-full border border-line/10 bg-canvas/55 p-1 backdrop-blur-md"
                onMouseEnter={() => setH5HoverAuto(false)}
              >
                {H5_VIEWS.map((view, idx) => (
                  <button
                    key={view.id}
                    type="button"
                    onMouseEnter={() => selectH5(idx)}
                    onFocus={() => selectH5(idx)}
                    onClick={() => selectH5(idx)}
                    className={`rounded-full px-4 py-1.5 text-[12.5px] transition-all duration-200 ${
                      h5ViewIdx === idx
                        ? 'bg-line/[0.15] font-medium text-ink'
                        : 'text-muted hover:text-ink'
                    }`}
                  >
                    {view.label}
                  </button>
                ))}
              </div>
            </div>
          </div>
        </SpotlightCard>
      </section>

      {/* ====================================================================
          4 · 核心技术：三路传感器阵列（3 列）+ 端侧与科研架构（2 列）
         ==================================================================== */}
      <section
        id="technology"
        className="sec-reveal mx-auto max-w-[1160px] scroll-mt-24 px-5 pt-24 sm:px-6 sm:pt-32"
      >
        <div className="flex flex-col justify-between gap-2 sm:flex-row sm:items-end">
          <div>
            <h2 className="text-[30px] font-semibold tracking-[-0.03em] text-ink sm:text-[38px]">
              核心技术
            </h2>
            <p className="mt-2 text-[15px] text-muted">
              BME690 · SCD41 · MQ137 三路融合与端边云闭环
            </p>
          </div>
        </div>

        {/* 上排：三传感器融合阵列 */}
        <div className="mt-10 grid grid-cols-1 gap-5 md:grid-cols-3">
          {SENSOR_CARDS.map((card) => (
            <SpotlightCard key={card.title} accent={card.accent} maxTilt={5} innerClassName="p-6">
              <div className="flex h-full flex-col justify-between">
                <div>
                  <div className="flex items-center justify-between">
                    <span
                      className={`flex h-11 w-11 items-center justify-center rounded-2xl border ${card.iconTone}`}
                    >
                      <card.icon size={20} />
                    </span>
                    <span className="tnum text-[12px] text-faint">{card.metric}</span>
                  </div>

                  <h3 className="mt-5 text-[18px] font-semibold tracking-[-0.015em] text-ink">
                    {card.title}
                  </h3>
                  <p className="mt-2 text-[13.5px] leading-6 text-muted">{card.desc}</p>
                </div>

                <div className="flow-line mt-6 h-[1.5px] w-full rounded-full opacity-55" />
              </div>
            </SpotlightCard>
          ))}
        </div>

        {/* 下排：端侧核心 + 防泄露科研平台 */}
        <div className="mt-5 grid grid-cols-1 gap-5 md:grid-cols-2">
          {SYSTEM_CARDS.map((card) => (
            <SpotlightCard key={card.title} accent={card.accent} maxTilt={4.5} innerClassName="p-6">
              <div className="flex h-full flex-col justify-between">
                <div>
                  <div className="flex items-center justify-between">
                    <span
                      className={`flex h-11 w-11 items-center justify-center rounded-2xl border ${card.iconTone}`}
                    >
                      <card.icon size={20} />
                    </span>
                    <span className="tnum text-[12px] text-faint">{card.metric}</span>
                  </div>

                  <h3 className="mt-5 text-[18px] font-semibold tracking-[-0.015em] text-ink">
                    {card.title}
                  </h3>
                  <p className="mt-2 text-[13.5px] leading-6 text-muted">{card.desc}</p>
                </div>

                <div className="flow-line mt-6 h-[1.5px] w-full rounded-full opacity-55" />
              </div>
            </SpotlightCard>
          ))}
        </div>
      </section>

      {/* ====================================================================
          5 · 科研数据集直通横幅（流光边框 + 实时数字 + 极简入口）
         ==================================================================== */}
      <section className="sec-reveal mx-auto max-w-[1160px] px-5 pt-20 sm:px-6 sm:pt-28">
        <SpotlightCard accent="emerald" maxTilt={2} innerClassName="px-7 py-9 sm:px-10">
          <div className="flex flex-col items-start justify-between gap-7 lg:flex-row lg:items-center">
            <div>
              <h2 className="text-[26px] font-semibold tracking-[-0.025em] text-ink sm:text-[30px]">
                科研数据集平台
              </h2>
              <div className="tnum mt-3 flex flex-wrap items-center gap-6 text-[13.5px] text-muted">
                <span>
                  批次 <strong className="ml-1 text-[16px] font-semibold text-ink">{stats?.totalBatches ?? '--'}</strong>
                </span>
                <span>
                  样本 <strong className="ml-1 text-[16px] font-semibold text-ink">{stats?.totalSamples ?? '--'}</strong>
                </span>
                <span>
                  时序帧 <strong className="ml-1 text-[16px] font-semibold text-ink">{stats?.totalFrames ?? '--'}</strong>
                </span>
              </div>
            </div>

            <div className="flex flex-wrap items-center gap-3">
              <Link
                to="/dataset"
                className="btn btn-primary btn-sheen h-11 rounded-full px-6 text-[13.5px]"
              >
                进入工作台
                <ArrowRight size={15} />
              </Link>
              <Link to="/analytics" className="btn glass-3d h-11 rounded-full px-5 text-[13.5px]">
                特征分析
              </Link>
              <Link to="/export" className="btn glass-3d h-11 rounded-full px-5 text-[13.5px]">
                版本与导出
              </Link>
            </div>
          </div>
        </SpotlightCard>
      </section>
    </div>
  );
}
