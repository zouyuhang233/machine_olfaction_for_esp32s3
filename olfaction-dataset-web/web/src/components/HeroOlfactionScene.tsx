import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { useTheme } from '../app/ThemeContext';

type Props = {
  className?: string;
  online?: boolean;
  /** 真实多端嗅觉扫描进行中（单片机按键 / 网页点击 / H5 触发均会同步） */
  scanning?: boolean;
  /** 扫描开始序列号，每次触发递增以立即释放声纳起手脉冲 */
  scanSeq?: number;
  /** 扫描完成序列号，每次完成递增以释放翡翠终波 */
  doneSeq?: number;
  /** 单击 3D 区域请求真实触发端侧嗅觉扫描 */
  onRequestScan?: () => void;
  /** 桌面宽屏下将核心向右侧偏移（占可见世界宽度比例，0 为居中，如 0.21 靠右） */
  desktopOffsetRatio?: number;
};

/** 柔和多层径向光晕贴图 */
function createGlowTexture(inner: string, mid: string, outer = 'rgba(0,0,0,0)'): THREE.CanvasTexture {
  const size = 128;
  const canvas = document.createElement('canvas');
  canvas.width = size;
  canvas.height = size;
  const ctx = canvas.getContext('2d');
  if (ctx) {
    const g = ctx.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
    g.addColorStop(0, inner);
    g.addColorStop(0.22, mid);
    g.addColorStop(0.55, outer.replace('0)', '0.05)'));
    g.addColorStop(1, outer);
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, size, size);
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.needsUpdate = true;
  return tex;
}

/**
 * 电影级 360° 影棚环境贴图：
 * 球形渐变穹顶 + 上下环形柔光灯管 + 翡翠/青蓝轮廓光箱，
 * 让 CNC 倒角钛金属与蓝宝石玻璃反射出徕卡镜头般的丝绸光泽。
 */
function createStudioEnvironment(renderer: THREE.WebGLRenderer, isDark: boolean): THREE.WebGLRenderTarget {
  const envScene = new THREE.Scene();

  // 渐变影棚穹顶
  const domeGeo = new THREE.SphereGeometry(24, 32, 24);
  const domeMat = new THREE.ShaderMaterial({
    side: THREE.BackSide,
    uniforms: {
      uTop: { value: new THREE.Color(isDark ? 0x0b1724 : 0xffffff) },
      uMid: { value: new THREE.Color(isDark ? 0x050a11 : 0xe4f1f5) },
      uBot: { value: new THREE.Color(isDark ? 0x091b1c : 0xdbf0eb) },
    },
    vertexShader: /* glsl */ `
      varying vec3 vPos;
      void main() {
        vPos = normalize(position);
        gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
      }
    `,
    fragmentShader: /* glsl */ `
      uniform vec3 uTop;
      uniform vec3 uMid;
      uniform vec3 uBot;
      varying vec3 vPos;
      void main() {
        float h = vPos.y;
        vec3 col = h >= 0.0 ? mix(uMid, uTop, pow(h, 0.7)) : mix(uMid, uBot, pow(-h, 0.8));
        gl_FragColor = vec4(col, 1.0);
      }
    `,
  });
  envScene.add(new THREE.Mesh(domeGeo, domeMat));

  // 顶部与底部柔光环形灯管（金属环上拉出极美的连续反光带）
  const addTube = (color: number, intensity: number, r: number, tube: number, y: number, rx = Math.PI / 2) => {
    const geo = new THREE.TorusGeometry(r, tube, 12, 64);
    const mat = new THREE.MeshBasicMaterial({
      color: new THREE.Color(color).multiplyScalar(intensity),
    });
    const m = new THREE.Mesh(geo, mat);
    m.position.y = y;
    m.rotation.x = rx;
    envScene.add(m);
  };
  addTube(0xffffff, isDark ? 4.2 : 3.2, 8.5, 0.7, 9.5);
  addTube(0x6ee7b7, isDark ? 3.2 : 2.0, 11.5, 0.55, -7.0);

  // 侧向多角度柔光板
  const addPanel = (
    color: number,
    intensity: number,
    w: number,
    h: number,
    pos: [number, number, number],
  ) => {
    const geo = new THREE.PlaneGeometry(w, h);
    const mat = new THREE.MeshBasicMaterial({
      color: new THREE.Color(color).multiplyScalar(intensity),
      side: THREE.DoubleSide,
    });
    const m = new THREE.Mesh(geo, mat);
    m.position.set(...pos);
    m.lookAt(0, 0, 0);
    envScene.add(m);
  };

  addPanel(0xffffff, isDark ? 3.8 : 3.4, 14, 3.8, [4, 8, 9]);
  addPanel(0x34d399, isDark ? 4.0 : 2.6, 11, 5.5, [11, 1.5, 5]);
  addPanel(0x38bdf8, isDark ? 3.8 : 2.5, 11, 5.5, [-11, -1.0, 6]);
  addPanel(0xc4b5fd, isDark ? 2.1 : 1.5, 9, 4.0, [-3, 7, -10]);
  addPanel(0xf0fdfa, isDark ? 1.6 : 2.8, 12, 12, [0, -11, 2]);

  const pmrem = new THREE.PMREMGenerator(renderer);
  pmrem.compileEquirectangularShader();
  const rt = pmrem.fromScene(envScene, 0.035);

  envScene.traverse((obj) => {
    if (obj instanceof THREE.Mesh) {
      obj.geometry.dispose();
      (obj.material as THREE.Material).dispose();
    }
  });
  pmrem.dispose();
  return rt;
}

/**
 * 使用 LatheGeometry 车床成型 CNC 精密倒角扁平金属环（六边形斜面倒角断面），
 * 告别普通 TorusGeometry 的塑料圆管感，切面在影棚光下呈现极锐利的高级金属反光。
 */
function createMachinedRingGeometry(
  innerR: number,
  outerR: number,
  thickness: number,
  bevel: number,
  segments = 144,
): THREE.BufferGeometry {
  const halfT = thickness / 2;
  const b = Math.min(bevel, halfT * 0.45, (outerR - innerR) * 0.35);
  const pts = [
    new THREE.Vector2(innerR + b, -halfT),
    new THREE.Vector2(outerR - b, -halfT),
    new THREE.Vector2(outerR, -halfT + b),
    new THREE.Vector2(outerR, halfT - b),
    new THREE.Vector2(outerR - b, halfT),
    new THREE.Vector2(innerR + b, halfT),
    new THREE.Vector2(innerR, halfT - b),
    new THREE.Vector2(innerR, -halfT + b),
    new THREE.Vector2(innerR + b, -halfT),
  ];
  const geo = new THREE.LatheGeometry(pts, segments);
  // 将 Lathe 默认绕 Y 轴对齐到 XY 平面（与 TorusGeometry 坐标系一致）
  geo.rotateX(Math.PI / 2);
  geo.computeVertexNormals();
  return geo;
}

/** GLSL 流动脉冲能量光弧材质（光脉冲沿弧线持续流淌、两端平滑渐隐） */
function createFlowArcMaterial(
  colorA: number,
  colorB: number,
  isDark: boolean,
  speed: number,
  phaseOffset: number,
): THREE.ShaderMaterial {
  return new THREE.ShaderMaterial({
    transparent: true,
    depthWrite: false,
    blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    uniforms: {
      uTime: { value: 0 },
      uBoost: { value: 0 },
      uColorA: { value: new THREE.Color(colorA) },
      uColorB: { value: new THREE.Color(colorB) },
      uSpeed: { value: speed },
      uPhase: { value: phaseOffset },
      uDark: { value: isDark ? 1.0 : 0.0 },
    },
    vertexShader: /* glsl */ `
      varying vec2 vUv;
      varying vec3 vNormal;
      varying vec3 vViewPos;
      void main() {
        vUv = uv;
        vec4 mvPos = modelViewMatrix * vec4(position, 1.0);
        vViewPos = -mvPos.xyz;
        vNormal = normalize(normalMatrix * normal);
        gl_Position = projectionMatrix * mvPos;
      }
    `,
    fragmentShader: /* glsl */ `
      uniform float uTime;
      uniform float uBoost;
      uniform vec3 uColorA;
      uniform vec3 uColorB;
      uniform float uSpeed;
      uniform float uPhase;
      uniform float uDark;
      varying vec2 vUv;
      varying vec3 vNormal;
      varying vec3 vViewPos;

      void main() {
        float edgeFade = smoothstep(0.0, 0.14, vUv.x) * smoothstep(1.0, 0.86, vUv.x);
        float flowPos = fract(vUv.x - uTime * uSpeed + uPhase);
        float pulse = exp(-pow((flowPos - 0.5) * 4.2, 2.0));
        float wave = 0.55 + 0.45 * sin(vUv.x * 12.566 - uTime * uSpeed * 6.0 + uPhase * 6.283);

        vec3 N = normalize(vNormal);
        vec3 V = normalize(vViewPos);
        float coreSpec = pow(max(dot(N, V), 0.0), 1.6);

        vec3 col = mix(uColorA, uColorB, smoothstep(0.0, 1.0, vUv.x));
        col = mix(col, vec3(1.0), (pulse * 0.55 + uBoost * 0.35) * coreSpec);

        float alpha = edgeFade * (0.42 + 0.42 * wave + 0.35 * pulse + uBoost * 0.25);
        alpha *= mix(0.9, 1.0, uDark);
        float bright = mix(0.95 + pulse * 0.25, 1.15 + pulse * 0.55 + uBoost * 0.6, uDark);
        gl_FragColor = vec4(col * bright, clamp(alpha, 0.0, 1.0));
      }
    `,
  });
}

/** 卫星渐隐拖尾弧材质 */
function createTrailMaterial(colorHex: number, isDark: boolean): THREE.ShaderMaterial {
  return new THREE.ShaderMaterial({
    transparent: true,
    depthWrite: false,
    blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    uniforms: {
      uColor: { value: new THREE.Color(colorHex) },
      uDark: { value: isDark ? 1.0 : 0.0 },
    },
    vertexShader: /* glsl */ `
      varying vec2 vUv;
      void main() {
        vUv = uv;
        gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
      }
    `,
    fragmentShader: /* glsl */ `
      uniform vec3 uColor;
      uniform float uDark;
      varying vec2 vUv;
      void main() {
        // vUv.x = 0 为尾端透明，vUv.x = 1 为卫星头部最亮
        float t = pow(clamp(vUv.x, 0.0, 1.0), 2.2);
        vec3 col = mix(uColor, vec3(1.0), pow(vUv.x, 5.0) * 0.65);
        float alpha = t * mix(0.68, 0.85, uDark);
        gl_FragColor = vec4(col, alpha);
      }
    `,
  });
}

type HeroEngine = {
  theme: 'dark' | 'light';
  mount: (
    container: HTMLDivElement,
    offsetRatio: number,
    online: boolean,
    onRequestScan?: () => void,
  ) => () => void;
  setTheme: (theme: 'dark' | 'light') => void;
  setOnline: (online: boolean) => void;
  setScanning: (scanning: boolean) => void;
  triggerPulse: () => void;
  dispose: () => void;
};

/**
 * 超旗舰级程序化 3D 机器嗅觉核心装置（全局单 WebGL 实例 + 0ms 明暗主题热切换）：
 *   - 360° 影棚 HDR 环境贴图 + CNC 车床倒角钛金属环
 *   - 3D Simplex Noise 精确解析法线 + 薄膜干涉虹彩液态琉璃核
 *   - 悬浮发光晶圆内核 + RGB 色散蓝宝石光学气室
 *   - 三路传感器精密探头与渐隐流光尾迹 + 螺旋气味分子飘带 + GPU 散景粒子场
 *   - 支持 360° 惯性拖拽 + 单击触发双层嗅觉声纳脉冲扫描
 */
function createHeroEngine(initialTheme: 'dark' | 'light'): HeroEngine {
  let currentTheme: 'dark' | 'light' = initialTheme;
  let isDark = initialTheme === 'dark';
  let currentOnline = false;

  const renderer = new THREE.WebGLRenderer({
    antialias: true,
    alpha: true,
    powerPreference: 'high-performance',
  });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = isDark ? 1.15 : 1.08;
  renderer.domElement.style.display = 'block';
  renderer.domElement.style.width = '100%';
  renderer.domElement.style.height = '100%';
  renderer.domElement.style.cursor = 'grab';

  const scene = new THREE.Scene();
  // 双主题影棚贴图按需缓存，切换主题绝不销毁重建 WebGL 上下文
  let envDarkRT: THREE.WebGLRenderTarget | null = isDark ? createStudioEnvironment(renderer, true) : null;
  let envLightRT: THREE.WebGLRenderTarget | null = isDark ? null : createStudioEnvironment(renderer, false);
  scene.environment = (isDark ? envDarkRT : envLightRT)!.texture;

  const camera = new THREE.PerspectiveCamera(36, 16 / 9, 0.1, 100);
  camera.position.set(0, 0.06, 7.95);

  // 影棚精密布光
  const ambientLight = new THREE.AmbientLight(isDark ? 0x94a3b8 : 0xffffff, isDark ? 0.3 : 0.78);
  scene.add(ambientLight);
  const keyLight = new THREE.DirectionalLight(0xffffff, isDark ? 2.5 : 2.3);
  keyLight.position.set(5.5, 6.8, 7.5);
  scene.add(keyLight);

  const fillLight = new THREE.DirectionalLight(isDark ? 0x38bdf8 : 0xe0f2fe, isDark ? 1.2 : 1.3);
  fillLight.position.set(-6.0, -2.5, 5.0);
  scene.add(fillLight);

  const emeraldLight = new THREE.PointLight(0x10b981, isDark ? 26 : 14, 24, 1.4);
  emeraldLight.position.set(3.8, 2.0, 4.2);
  scene.add(emeraldLight);

  const cyanLight = new THREE.PointLight(0x06b6d4, isDark ? 22 : 12, 24, 1.4);
  cyanLight.position.set(-4.2, -1.8, 3.6);
  scene.add(cyanLight);

  const stageAnchor = new THREE.Group();
  scene.add(stageAnchor);

  const root = new THREE.Group();
  stageAnchor.add(root);

  const disposables: { dispose: () => void }[] = [];
  const track = <T extends { dispose: () => void }>(res: T): T => {
    disposables.push(res);
    return res;
  };

  /* ----------------------------------------------------------------
   * 1. 内核层 · 悬浮晶圆传感芯 + 3D Simplex Noise 薄膜干涉液态琉璃球
   * ---------------------------------------------------------------- */
  const coreGroup = new THREE.Group();
  root.add(coreGroup);

  // 1a. 内核悬浮八面体硅晶（透过半透明液态核隐约闪耀）
  const crystalGeo = track(new THREE.OctahedronGeometry(0.4, 0));
  const crystalMat = track(
    new THREE.MeshPhysicalMaterial({
      color: isDark ? 0xa7f3d0 : 0xecfeff,
      emissive: isDark ? 0x10b981 : 0x06b6d4,
      emissiveIntensity: isDark ? 1.6 : 0.75,
      metalness: 0.9,
      roughness: 0.08,
      clearcoat: 1,
    }),
  );
  const innerCrystal = new THREE.Mesh(crystalGeo, crystalMat);
  coreGroup.add(innerCrystal);

  // 1b. 高细分液态琉璃球：完整 3D Simplex Noise + 切线有限差分精确法线 + 物理薄膜干涉虹彩
  const coreUniforms = {
    uTime: { value: 0 },
    uPulse: { value: 0.5 },
    uBoost: { value: 0 },
    uDark: { value: isDark ? 1.0 : 0.0 },
    uPrimary: { value: new THREE.Color(isDark ? 0x065f46 : 0x14b8a6) },
    uSecondary: { value: new THREE.Color(isDark ? 0x06b6d4 : 0x38bdf8) },
    uHighlight: { value: new THREE.Color(isDark ? 0x6ee7b7 : 0x99f6e4) },
  };

  const liquidGeo = track(new THREE.SphereGeometry(0.84, 128, 128));
  const liquidMat = track(
    new THREE.ShaderMaterial({
      transparent: true,
      depthWrite: true,
      uniforms: coreUniforms,
      vertexShader: /* glsl */ `
        uniform float uTime;
        uniform float uPulse;
        uniform float uBoost;
        varying vec3 vNormal;
        varying vec3 vViewPos;
        varying float vHeight;
        varying vec3 vObjPos;

        // Ashima 3D Simplex Noise（平滑有机流体曲面）
        vec4 permute(vec4 x) { return mod(((x * 34.0) + 1.0) * x, 289.0); }
        vec4 taylorInvSqrt(vec4 r) { return 1.79284291400159 - 0.85373472095314 * r; }

        float snoise(vec3 v) {
          const vec2 C = vec2(1.0 / 6.0, 1.0 / 3.0);
          const vec4 D = vec4(0.0, 0.5, 1.0, 2.0);
          vec3 i = floor(v + dot(v, C.yyy));
          vec3 x0 = v - i + dot(i, C.xxx);
          vec3 g = step(x0.yzx, x0.xyz);
          vec3 l = 1.0 - g;
          vec3 i1 = min(g.xyz, l.zxy);
          vec3 i2 = max(g.xyz, l.zxy);
          vec3 x1 = x0 - i1 + C.xxx;
          vec3 x2 = x0 - i2 + C.yyy;
          vec3 x3 = x0 - D.yyy;
          i = mod(i, 289.0);
          vec4 p = permute(permute(permute(
            i.z + vec4(0.0, i1.z, i2.z, 1.0))
            + i.y + vec4(0.0, i1.y, i2.y, 1.0))
            + i.x + vec4(0.0, i1.x, i2.x, 1.0));
          float n_ = 1.0 / 7.0;
          vec3 ns = n_ * D.wyz - D.xzx;
          vec4 j = p - 49.0 * floor(p * ns.z * ns.z);
          vec4 x_ = floor(j * ns.z);
          vec4 y_ = floor(j - 7.0 * x_);
          vec4 x = x_ * ns.x + ns.yyyy;
          vec4 y = y_ * ns.x + ns.yyyy;
          vec4 h = 1.0 - abs(x) - abs(y);
          vec4 b0 = vec4(x.xy, y.xy);
          vec4 b1 = vec4(x.zw, y.zw);
          vec4 s0 = floor(b0) * 2.0 + 1.0;
          vec4 s1 = floor(b1) * 2.0 + 1.0;
          vec4 sh = -step(h, vec4(0.0));
          vec4 a0 = b0.xzyw + s0.xzyw * sh.xxyy;
          vec4 a1 = b1.xzyw + s1.xzyw * sh.zzww;
          vec3 p0 = vec3(a0.xy, h.x);
          vec3 p1 = vec3(a0.zw, h.y);
          vec3 p2 = vec3(a1.xy, h.z);
          vec3 p3 = vec3(a1.zw, h.w);
          vec4 norm = taylorInvSqrt(vec4(dot(p0, p0), dot(p1, p1), dot(p2, p2), dot(p3, p3)));
          p0 *= norm.x; p1 *= norm.y; p2 *= norm.z; p3 *= norm.w;
          vec4 m = max(0.6 - vec4(dot(x0, x0), dot(x1, x1), dot(x2, x2), dot(x3, x3)), 0.0);
          m = m * m;
          return 42.0 * dot(m * m, vec4(dot(p0, x0), dot(p1, x1), dot(p2, x2), dot(p3, x3)));
        }

        float evalDisp(vec3 p, float t) {
          float n1 = snoise(p * 1.65 + vec3(t * 0.34, -t * 0.26, t * 0.2));
          float n2 = snoise(p * 3.3 - vec3(t * 0.52, t * 0.38, -t * 0.31)) * 0.38;
          return (n1 + n2) * (0.048 + uPulse * 0.014 + uBoost * 0.032);
        }

        void main() {
          vec3 nrm = normalize(normal);
          float d0 = evalDisp(position, uTime);
          vec3 p0 = position + nrm * d0;

          // 构建正交切空间并做有限差分，获取精确流体曲面法线
          vec3 up = abs(nrm.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
          vec3 T = normalize(cross(up, nrm));
          vec3 B = normalize(cross(nrm, T));
          float eps = 0.025;
          vec3 pt = normalize(position + T * eps) * length(position);
          vec3 pb = normalize(position + B * eps) * length(position);
          vec3 p1 = pt + normalize(pt) * evalDisp(pt, uTime);
          vec3 p2 = pb + normalize(pb) * evalDisp(pb, uTime);
          vec3 displacedNormal = normalize(cross(p1 - p0, p2 - p0));
          if (dot(displacedNormal, nrm) < 0.0) displacedNormal = -displacedNormal;

          vHeight = d0;
          vObjPos = p0;
          vec4 mvPos = modelViewMatrix * vec4(p0, 1.0);
          vViewPos = -mvPos.xyz;
          vNormal = normalize(normalMatrix * displacedNormal);
          gl_Position = projectionMatrix * mvPos;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uTime;
        uniform float uPulse;
        uniform float uBoost;
        uniform float uDark;
        uniform vec3 uPrimary;
        uniform vec3 uSecondary;
        uniform vec3 uHighlight;
        varying vec3 vNormal;
        varying vec3 vViewPos;
        varying float vHeight;
        varying vec3 vObjPos;

        // 物理薄膜干涉彩虹色谱（偏青翠-极光蓝-淡紫高雅色域）
        vec3 thinFilm(float cosTheta, float shift) {
          float phase = clamp(1.0 - cosTheta, 0.0, 1.0) * 1.45 + shift;
          vec3 c = 0.5 + 0.5 * cos(6.28318 * (phase + vec3(0.42, 0.16, 0.02)));
          return mix(uSecondary, c, 0.55);
        }

        void main() {
          vec3 N = normalize(vNormal);
          vec3 V = normalize(vViewPos);
          float ndv = clamp(dot(N, V), 0.0, 1.0);
          float fresnel = pow(1.0 - ndv, 2.55);

          float ripple = smoothstep(-0.065, 0.065, vHeight);
          vec3 irid = thinFilm(ndv, vHeight * 3.8 + uTime * 0.08);

          // 三向影棚主光 + 侧轮廓光 + 底部焦散回光
          vec3 L1 = normalize(vec3(0.55, 0.78, 0.88));
          vec3 H1 = normalize(L1 + V);
          float spec1 = pow(max(dot(N, H1), 0.0), 96.0);
          float diff1 = max(dot(N, L1), 0.0);

          vec3 L2 = normalize(vec3(-0.78, -0.35, 0.52));
          vec3 H2 = normalize(L2 + V);
          float spec2 = pow(max(dot(N, H2), 0.0), 40.0);

          vec3 L3 = normalize(vec3(0.0, -0.9, 0.4));
          float subSurface = pow(max(dot(-N, L3), 0.0), 2.0) * 0.35;

          // 暗夜模式：深邃祖母绿黑曜液态核 + 极光虹彩棱边 + 锐利星芒高光
          vec3 darkBody = mix(uPrimary * 0.55, uSecondary * 0.95, ripple);
          darkBody = mix(darkBody, uHighlight, subSurface);
          darkBody *= (0.58 + 0.65 * diff1);
          vec3 darkRim = mix(irid, vec3(0.75, 1.0, 0.96), 0.4) * fresnel * (1.55 + uBoost * 0.9);
          vec3 darkCol = (darkBody + darkRim + vec3(1.0) * spec1 * 1.15 + uHighlight * spec2 * 0.55)
            * (0.94 + uPulse * 0.14 + uBoost * 0.35);
          float darkAlpha = mix(0.84, 0.98, fresnel);

          // 浅色瓷白模式：晶莹通透翡翠冰晶琉璃（明亮洁净、杜绝发黑实心感）
          vec3 crystalBase = mix(vec3(0.78, 0.98, 0.95), uHighlight, 0.45 + 0.35 * ripple);
          vec3 lightBody = mix(crystalBase, mix(uPrimary, uSecondary, ripple), 0.52 + 0.25 * (1.0 - ndv));
          lightBody = mix(lightBody, vec3(0.95, 1.0, 1.0), diff1 * 0.36 + subSurface * 0.5);
          vec3 lightRim = mix(irid, uPrimary, 0.35) * fresnel * (0.95 + uBoost * 0.5);
          vec3 lightCol = (lightBody + lightRim + vec3(1.0) * spec1 * 1.25 + vec3(0.85, 0.98, 1.0) * spec2 * 0.55)
            * (0.96 + uPulse * 0.08 + uBoost * 0.18);
          float lightAlpha = mix(0.72, 0.94, fresnel);

          vec3 finalCol = mix(lightCol, darkCol, uDark);
          float alpha = mix(lightAlpha, darkAlpha, uDark);

          gl_FragColor = vec4(finalCol, alpha);
        }
      `,
    }),
  );
  const liquidCore = new THREE.Mesh(liquidGeo, liquidMat);
  coreGroup.add(liquidCore);

  // 核心内层极细测地晶格
  const latticeGeo = track(new THREE.IcosahedronGeometry(1.02, 2));
  const latticeEdges = track(new THREE.EdgesGeometry(latticeGeo));
  const latticeMat = track(
    new THREE.LineBasicMaterial({
      color: isDark ? 0x5eead4 : 0x0d9488,
      transparent: true,
      opacity: isDark ? 0.17 : 0.15,
      depthWrite: false,
    }),
  );
  const lattice = new THREE.LineSegments(latticeEdges, latticeMat);
  coreGroup.add(lattice);

  // 核心柔和极光底晕（双主题贴图预缓存，热切换零开销）
  const haloTexDark = track(createGlowTexture('rgba(52,211,153,0.52)', 'rgba(6,182,212,0.20)'));
  const haloTexLight = track(createGlowTexture('rgba(20,184,166,0.22)', 'rgba(56,189,248,0.10)'));
  const haloMat = track(
    new THREE.SpriteMaterial({
      map: isDark ? haloTexDark : haloTexLight,
      transparent: true,
      depthWrite: false,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    }),
  );
  const coreHalo = new THREE.Sprite(haloMat);
  coreHalo.scale.set(3.4, 3.4, 1);
  coreGroup.add(coreHalo);

  /* ----------------------------------------------------------------
   * 2. 蓝宝石光学气室球壳（RGB 边缘棱镜色散 Fresnel）+ CNC 精加工赤道镜框
   * ---------------------------------------------------------------- */
  const glassGeo = track(new THREE.SphereGeometry(1.24, 72, 72));
  const glassMat = track(
    new THREE.ShaderMaterial({
      transparent: true,
      depthWrite: false,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
      uniforms: {
        uDark: { value: isDark ? 1.0 : 0.0 },
        uBoost: { value: 0 },
      },
      vertexShader: /* glsl */ `
        varying vec3 vNormal;
        varying vec3 vViewPos;
        void main() {
          vec4 mvPos = modelViewMatrix * vec4(position, 1.0);
          vViewPos = -mvPos.xyz;
          vNormal = normalize(normalMatrix * normal);
          gl_Position = projectionMatrix * mvPos;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uDark;
        uniform float uBoost;
        varying vec3 vNormal;
        varying vec3 vViewPos;
        void main() {
          vec3 N = normalize(vNormal);
          vec3 V = normalize(vViewPos);
          float ndv = clamp(dot(N, V), 0.0, 1.0);

          // 微量 RGB 三通道折射率差，模拟真实蓝宝石光学色散棱边（随 uDark 连续融合）
          float fR = pow(1.0 - ndv, 3.6);
          float fG = pow(1.0 - ndv, 3.0);
          float fB = pow(1.0 - ndv, 2.5);
          vec3 darkRim = vec3(fR * 0.45, fG * 1.05, fB * 1.15);
          vec3 lightRim = vec3(fR * 0.12, fG * 0.68, fB * 0.85);
          vec3 dispersedRim = mix(lightRim, darkRim, uDark);

          // 双高光弧面反光（模拟摄影棚顶部柔光箱 + 侧光条）
          vec3 L1 = normalize(vec3(0.46, 0.82, 0.72));
          vec3 H1 = normalize(L1 + V);
          float spec1 = pow(max(dot(N, H1), 0.0), 140.0);

          vec3 L2 = normalize(vec3(-0.65, -0.55, 0.58));
          vec3 H2 = normalize(L2 + V);
          float spec2 = pow(max(dot(N, H2), 0.0), 64.0);

          vec3 col = dispersedRim * (1.0 + uBoost * 0.65) + vec3(1.0) * (spec1 * 1.1 + spec2 * 0.35);
          float darkA = clamp(fG * 0.52 + spec1 * 0.85 + spec2 * 0.25 + 0.02, 0.0, 0.92);
          float lightA = clamp(fG * 0.32 + spec1 * 0.78 + spec2 * 0.18 + 0.025, 0.0, 0.72);
          float alpha = mix(lightA, darkA, uDark);
          gl_FragColor = vec4(col, alpha);
        }
      `,
    }),
  );
  coreGroup.add(new THREE.Mesh(glassGeo, glassMat));

  // CNC 精加工金属材质体系
  const brushedTitaniumMat = track(
    new THREE.MeshStandardMaterial({
      color: isDark ? 0xe2e8f0 : 0xcbd5e1,
      metalness: 0.96,
      roughness: isDark ? 0.16 : 0.18,
      envMapIntensity: isDark ? 1.55 : 1.45,
    }),
  );
  const gunmetalMat = track(
    new THREE.MeshStandardMaterial({
      color: isDark ? 0x1e293b : 0x475569,
      metalness: 0.92,
      roughness: 0.26,
      envMapIntensity: 1.2,
    }),
  );
  const accentChromeMat = track(
    new THREE.MeshStandardMaterial({
      color: isDark ? 0x6ee7b7 : 0x0d9488,
      metalness: 0.9,
      roughness: 0.14,
      envMapIntensity: 1.4,
    }),
  );

  // 2b. 赤道 CNC 倒角光学压环 + 6 颗精密六角钛合金螺柱（立体斜倾，不压扁）
  const bezelGroup = new THREE.Group();
  const bezelRing = new THREE.Mesh(
    track(createMachinedRingGeometry(1.22, 1.29, 0.056, 0.014, 128)),
    brushedTitaniumMat,
  );
  bezelGroup.add(bezelRing);

  const boltGeo = track(new THREE.CylinderGeometry(0.028, 0.028, 0.072, 6));
  for (let i = 0; i < 6; i += 1) {
    const a = (i / 6) * Math.PI * 2;
    const bolt = new THREE.Mesh(boltGeo, gunmetalMat);
    bolt.position.set(Math.cos(a) * 1.255, Math.sin(a) * 1.255, 0);
    bolt.rotation.x = Math.PI / 2;
    bezelGroup.add(bolt);
  }
  bezelGroup.rotation.set(Math.PI * 0.24, -Math.PI * 0.22, 0.14);
  root.add(bezelGroup);

  /* ----------------------------------------------------------------
   * 3. CNC 精密三轴立交陀螺仪 + 动态 GLSL 能量流光弧（饱满三维球笼比例）
   * ---------------------------------------------------------------- */
  const flowMaterials: THREE.ShaderMaterial[] = [];

  // 环组 A：内主 CNC 切削金属环（高挺经线倾角，撑起纵向立体轮廓）
  const gimbalA = new THREE.Group();
  const machinedRingA = new THREE.Mesh(
    track(createMachinedRingGeometry(1.52, 1.6, 0.044, 0.011, 144)),
    brushedTitaniumMat,
  );
  gimbalA.add(machinedRingA);

  const flowMatA1 = track(createFlowArcMaterial(0x10b981, 0x67e8f9, isDark, 0.55, 0.0));
  const flowMatA2 = track(createFlowArcMaterial(0x06b6d4, 0x34d399, isDark, 0.55, 0.5));
  flowMaterials.push(flowMatA1, flowMatA2);

  const flowArcA1 = new THREE.Mesh(
    track(new THREE.TorusGeometry(1.56, 0.029, 16, 72, Math.PI * 0.46)),
    flowMatA1,
  );
  const flowArcA2 = new THREE.Mesh(
    track(new THREE.TorusGeometry(1.56, 0.029, 16, 72, Math.PI * 0.34)),
    flowMatA2,
  );
  flowArcA2.rotation.z = Math.PI * 1.04;
  gimbalA.add(flowArcA1, flowArcA2);

  // 4 枚精密径向轴销 + 微小定位卡座
  const axleGeo = track(new THREE.CylinderGeometry(0.026, 0.026, 0.16, 16));
  const collarGeo = track(new THREE.BoxGeometry(0.085, 0.055, 0.068));
  for (let i = 0; i < 4; i += 1) {
    const a = (i * Math.PI) / 2;
    const axle = new THREE.Mesh(axleGeo, gunmetalMat);
    axle.position.set(Math.cos(a) * 1.56, Math.sin(a) * 1.56, 0);
    axle.rotation.z = a + Math.PI / 2;
    const collar = new THREE.Mesh(collarGeo, accentChromeMat);
    collar.position.set(Math.cos(a) * 1.56, Math.sin(a) * 1.56, 0);
    collar.rotation.z = a;
    gimbalA.add(axle, collar);
  }
  gimbalA.rotation.set(Math.PI * 0.14, Math.PI * 0.31, 0.22);
  root.add(gimbalA);

  // 环组 B：中层青蓝精密导轨环（与 A 形成立体交叉经纬球笼）
  const gimbalB = new THREE.Group();
  const machinedRingB = new THREE.Mesh(
    track(createMachinedRingGeometry(1.88, 1.94, 0.032, 0.008, 144)),
    gunmetalMat,
  );
  gimbalB.add(machinedRingB);

  const flowMatB1 = track(createFlowArcMaterial(0x0284c7, 0x67e8f9, isDark, -0.45, 0.15));
  const flowMatB2 = track(createFlowArcMaterial(0x818cf8, 0x22d3ee, isDark, -0.45, 0.65));
  flowMaterials.push(flowMatB1, flowMatB2);

  const flowArcB1 = new THREE.Mesh(
    track(new THREE.TorusGeometry(1.91, 0.025, 16, 72, Math.PI * 0.52)),
    flowMatB1,
  );
  const flowArcB2 = new THREE.Mesh(
    track(new THREE.TorusGeometry(1.91, 0.025, 16, 72, Math.PI * 0.36)),
    flowMatB2,
  );
  flowArcB2.rotation.z = Math.PI * 1.06;
  gimbalB.add(flowArcB1, flowArcB2);
  gimbalB.rotation.set(-Math.PI * 0.16, -Math.PI * 0.28, Math.PI * 0.34);
  root.add(gimbalB);

  // 环组 C：外层双轨精密方位仪器刻度盘（抬升倾角至 54°，饱满圆润不再压扁）
  const dialGroup = new THREE.Group();
  const dialOuter = new THREE.Mesh(
    track(createMachinedRingGeometry(2.26, 2.295, 0.02, 0.005, 160)),
    brushedTitaniumMat,
  );
  const dialInnerMat = track(
    new THREE.MeshBasicMaterial({
      color: isDark ? 0x2dd4bf : 0x0d9488,
      transparent: true,
      opacity: isDark ? 0.32 : 0.38,
    }),
  );
  const dialInner = new THREE.Mesh(track(new THREE.TorusGeometry(2.16, 0.0055, 10, 160)), dialInnerMat);
  dialGroup.add(dialOuter, dialInner);

  const tickGeo = track(new THREE.BoxGeometry(0.013, 0.068, 0.01));
  const tickMat = track(
    new THREE.MeshBasicMaterial({
      color: isDark ? 0x5eead4 : 0x0f766e,
      transparent: true,
      opacity: isDark ? 0.72 : 0.62,
    }),
  );
  const tickCount = 72;
  const ticksMesh = new THREE.InstancedMesh(tickGeo, tickMat, tickCount);
  const dummy = new THREE.Object3D();
  for (let i = 0; i < tickCount; i += 1) {
    const a = (i / tickCount) * Math.PI * 2;
    const isMajor = i % 6 === 0;
    const r = isMajor ? 2.215 : 2.23;
    dummy.position.set(Math.cos(a) * r, Math.sin(a) * r, 0);
    dummy.rotation.set(0, 0, a + Math.PI / 2);
    dummy.scale.set(isMajor ? 1.55 : 0.85, isMajor ? 1.7 : 0.7, 1);
    dummy.updateMatrix();
    ticksMesh.setMatrixAt(i, dummy.matrix);
  }
  ticksMesh.instanceMatrix.needsUpdate = true;
  dialGroup.add(ticksMesh);

  // 4 个 90° 方位机械耳片
  const lugGeo = track(new THREE.BoxGeometry(0.11, 0.042, 0.036));
  for (let i = 0; i < 4; i += 1) {
    const a = (i * Math.PI) / 2 + Math.PI / 4;
    const lug = new THREE.Mesh(lugGeo, gunmetalMat);
    lug.position.set(Math.cos(a) * 2.285, Math.sin(a) * 2.285, 0);
    lug.rotation.z = a + Math.PI / 2;
    dialGroup.add(lug);
  }
  dialGroup.rotation.set(Math.PI * 0.3, -Math.PI * 0.16, 0.12);
  root.add(dialGroup);

  /* ----------------------------------------------------------------
   * 4. 双层立体声纳/嗅觉脉冲扫描波（斜交双环，立体全向绽放）
   * ---------------------------------------------------------------- */
  const sonarGeo = track(new THREE.TorusGeometry(1.24, 0.0085, 12, 128));
  const makeSonar = (hex: number, rx: number, ry: number) => {
    const mat = track(
      new THREE.MeshBasicMaterial({
        color: hex,
        transparent: true,
        opacity: 0,
        depthWrite: false,
        blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
      }),
    );
    const mesh = new THREE.Mesh(sonarGeo, mat);
    mesh.rotation.set(rx, ry, 0);
    root.add(mesh);
    return { mesh, mat };
  };
  const ambientSonar = makeSonar(isDark ? 0x34d399 : 0x0d9488, Math.PI * 0.28, -Math.PI * 0.14);
  const burstSonarA = makeSonar(isDark ? 0x67e8f9 : 0x0284c7, Math.PI * 0.26, Math.PI * 0.16);
  const burstSonarB = makeSonar(isDark ? 0x6ee7b7 : 0x10b981, -Math.PI * 0.18, -Math.PI * 0.32);

  /* ----------------------------------------------------------------
   * 5. 三路传感器精密卫星探头（发光核心 + 微型金属护环 + 渐隐流光尾迹）
   * ---------------------------------------------------------------- */
  const satConfigs = [
    { darkColor: 0x34d399, lightColor: 0x059669, radius: 1.56, phase: 0.35, speed: 0.56, parent: gimbalA },
    { darkColor: 0x38bdf8, lightColor: 0x0284c7, radius: 1.91, phase: 2.25, speed: 0.42, parent: gimbalB },
    { darkColor: 0xfbbf24, lightColor: 0xd97706, radius: 2.28, phase: 4.45, speed: 0.3, parent: dialGroup },
  ];

  const satCoreGeo = track(new THREE.SphereGeometry(0.056, 20, 20));
  const satHaloRingGeo = track(new THREE.TorusGeometry(0.092, 0.011, 10, 32));
  const satGlowTex = track(createGlowTexture('rgba(255,255,255,1)', 'rgba(255,255,255,0.32)'));

  const satellites = satConfigs.map((cfg) => {
    const color = isDark ? cfg.darkColor : cfg.lightColor;
    const orbitPivot = new THREE.Group();
    cfg.parent.add(orbitPivot);

    // 卫星探头本体（置于角度 0 的半径处，整体旋转 orbitPivot 即可连同拖尾丝滑运行）
    const probe = new THREE.Group();
    probe.position.set(cfg.radius, 0, 0);

    const coreMat = track(
      new THREE.MeshStandardMaterial({
        color: 0xffffff,
        emissive: color,
        emissiveIntensity: isDark ? 2.2 : 1.0,
        roughness: 0.1,
        metalness: 0.3,
      }),
    );
    const core = new THREE.Mesh(satCoreGeo, coreMat);
    const miniRing = new THREE.Mesh(satHaloRingGeo, brushedTitaniumMat);
    miniRing.rotation.x = Math.PI * 0.4;
    miniRing.rotation.y = Math.PI * 0.25;

    const haloMatSat = track(
      new THREE.SpriteMaterial({
        map: satGlowTex,
        color,
        transparent: true,
        opacity: isDark ? 0.92 : 0.58,
        depthWrite: false,
        blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
      }),
    );
    const halo = new THREE.Sprite(haloMatSat);
    halo.scale.set(0.5, 0.5, 1);
    probe.add(core, miniRing, halo);
    orbitPivot.add(probe);

    // 拖尾光弧（从 -trailArc 到 0，紧跟探头屁股渐隐消失）
    const trailArc = 0.68;
    const trailGeo = track(new THREE.TorusGeometry(cfg.radius, 0.013, 10, 40, trailArc));
    const trailMat = track(createTrailMaterial(color, isDark));
    const trailMesh = new THREE.Mesh(trailGeo, trailMat);
    trailMesh.rotation.z = -trailArc;
    orbitPivot.add(trailMesh);

    return {
      pivot: orbitPivot,
      miniRing,
      phase: cfg.phase,
      speed: cfg.speed,
      darkColor: cfg.darkColor,
      lightColor: cfg.lightColor,
      coreMat,
      haloMat: haloMatSat,
      trailMat,
    };
  });

  /* ----------------------------------------------------------------
   * 6. 三条立体球面螺旋气味分子飘带（上下饱满包覆核心，不横向拉扁）
   * ---------------------------------------------------------------- */
  const ribbonGroup = new THREE.Group();
  root.add(ribbonGroup);
  for (let k = 0; k < 3; k += 1) {
    const pts: THREE.Vector3[] = [];
    const baseAngle = (k * Math.PI * 2) / 3;
    for (let i = 0; i <= 48; i += 1) {
      const f = i / 48;
      // 沿球面纬线从下向上螺旋贴近核心，纵横比饱满匀称
      const r = 1.32 + Math.sin(f * Math.PI) * 1.12;
      const a = baseAngle + f * Math.PI * 1.85;
      const y = (f - 0.5) * 2.95 + Math.sin(f * Math.PI * 2 + k) * 0.26;
      pts.push(new THREE.Vector3(Math.cos(a) * r, y, Math.sin(a) * r));
    }
    const curve = new THREE.CatmullRomCurve3(pts);
    const tubeGeo = track(new THREE.TubeGeometry(curve, 72, 0.0085, 6, false));
    const cA = k === 0 ? 0x10b981 : k === 1 ? 0x06b6d4 : 0x818cf8;
    const cB = k === 0 ? 0x67e8f9 : k === 1 ? 0x6ee7b7 : 0x38bdf8;
    const rMat = track(createFlowArcMaterial(cA, cB, isDark, -0.32, k * 0.33));
    flowMaterials.push(rMat);
    ribbonGroup.add(new THREE.Mesh(tubeGeo, rMat));
  }

  /* ----------------------------------------------------------------
   * 7. 自定义 GPU 景深散景（Bokeh）三维球壳气味分子粒子场
   * ---------------------------------------------------------------- */
  const pCount = 460;
  const pPos = new Float32Array(pCount * 3);
  const pCol = new Float32Array(pCount * 3);
  const pScale = new Float32Array(pCount);
  const pPhase = new Float32Array(pCount);

  const c1 = new THREE.Color(isDark ? 0x34d399 : 0x059669);
  const c2 = new THREE.Color(isDark ? 0x38bdf8 : 0x0284c7);
  const c3 = new THREE.Color(isDark ? 0xa78bfa : 0x6366f1);

  for (let i = 0; i < pCount; i += 1) {
    // 球面均匀分布 + 轻度螺旋偏移，形成饱满的三维分子星云而非扁盘
    const u = Math.random() * 2 - 1;
    const theta = Math.random() * Math.PI * 2;
    const rSphere = 1.65 + Math.pow(Math.random(), 0.72) * 4.4;
    const sinPhi = Math.sqrt(Math.max(0, 1 - u * u));
    pPos[i * 3] = Math.cos(theta) * sinPhi * rSphere;
    pPos[i * 3 + 1] = u * rSphere * 0.88;
    pPos[i * 3 + 2] = Math.sin(theta) * sinPhi * rSphere;

    const pick = Math.random();
    const col = pick < 0.5 ? c1 : pick < 0.86 ? c2 : c3;
    pCol[i * 3] = col.r;
    pCol[i * 3 + 1] = col.g;
    pCol[i * 3 + 2] = col.b;

    pScale[i] = 0.55 + Math.random() * 1.45;
    pPhase[i] = Math.random() * Math.PI * 2;
  }

  const particleGeo = track(new THREE.BufferGeometry());
  particleGeo.setAttribute('position', new THREE.BufferAttribute(pPos, 3));
  particleGeo.setAttribute('color', new THREE.BufferAttribute(pCol, 3));
  particleGeo.setAttribute('aScale', new THREE.BufferAttribute(pScale, 1));
  particleGeo.setAttribute('aPhase', new THREE.BufferAttribute(pPhase, 1));

  const particleUniforms = {
    uTime: { value: 0 },
    uPixelRatio: { value: Math.min(window.devicePixelRatio || 1, 2) },
    uDark: { value: isDark ? 1.0 : 0.0 },
  };
  const particleMat = track(
    new THREE.ShaderMaterial({
      transparent: true,
      depthWrite: false,
      vertexColors: true,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
      uniforms: particleUniforms,
      vertexShader: /* glsl */ `
        attribute float aScale;
        attribute float aPhase;
        uniform float uTime;
        uniform float uPixelRatio;
        varying vec3 vColor;
        varying float vAlpha;

        void main() {
          vColor = color;
          vec3 p = position;
          // GPU 内柔和漂浮呼吸，CPU 零负载
          p.y += sin(uTime * 0.75 + aPhase) * 0.11;
          p.x += cos(uTime * 0.55 + aPhase * 1.3) * 0.07;

          vec4 mvPos = modelViewMatrix * vec4(p, 1.0);
          float dist = max(1.0, -mvPos.z);
          float twinkle = 0.55 + 0.45 * sin(uTime * 1.8 + aPhase * 2.0);
          vAlpha = twinkle * smoothstep(14.5, 4.2, dist);
          gl_PointSize = clamp((24.0 * aScale * uPixelRatio) / dist, 2.0, 26.0);
          gl_Position = projectionMatrix * mvPos;
        }
      `,
      fragmentShader: /* glsl */ `
        uniform float uDark;
        varying vec3 vColor;
        varying float vAlpha;

        void main() {
          float d = length(gl_PointCoord - vec2(0.5));
          if (d > 0.5) discard;
          // 光学散景圆点：亮核 + 柔和晕圈
          float core = exp(-d * d * 24.0);
          float halo = smoothstep(0.5, 0.0, d) * 0.45;
          vec3 col = mix(vColor, vec3(1.0), core * mix(0.35, 0.65, uDark));
          float alpha = (core + halo) * vAlpha * mix(0.58, 0.85, uDark);
          gl_FragColor = vec4(col, alpha);
        }
      `,
    }),
  );
  const particleField = new THREE.Points(particleGeo, particleMat);
  root.add(particleField);

  // 持久化的交互与多端真实扫描脉冲状态
  let dragRotY = 0;
  let dragRotX = 0;
  let velY = 0;
  let velX = 0;
  let elapsed = 0;
  let scanProgress = 1.0; // 单次脉冲波进度（0..1）
  let isScanning = false; // 真实端侧扫描进行中（持续爆发声纳与高能旋转）
  let scanBoostSmooth = 0; // 平滑能量提升包络（0..1）
  let scanWaveTimer = 0; // 扫描态周期重复释放双环声纳波

  // 颜色插值工作区（零 GC 分配）与随波浪连续变色状态
  const tmpColor = new THREE.Color();
  const cAmbientDark = new THREE.Color(0x94a3b8);
  const cAmbientLight = new THREE.Color(0xffffff);
  const cFillDark = new THREE.Color(0x38bdf8);
  const cFillLight = new THREE.Color(0xe0f2fe);
  const cCrystalDark = new THREE.Color(0xa7f3d0);
  const cCrystalLight = new THREE.Color(0xecfeff);
  const cCrystalEmDark = new THREE.Color(0x10b981);
  const cCrystalEmLight = new THREE.Color(0x06b6d4);
  const cPrimOnDark = new THREE.Color(0x065f46);
  const cPrimOnLight = new THREE.Color(0x14b8a6);
  const cPrimOffDark = new THREE.Color(0x0e7490);
  const cPrimOffLight = new THREE.Color(0x0ea5e9);
  const cSecDark = new THREE.Color(0x06b6d4);
  const cSecLight = new THREE.Color(0x38bdf8);
  const cHiDark = new THREE.Color(0x6ee7b7);
  const cHiLight = new THREE.Color(0x99f6e4);
  const cLatDark = new THREE.Color(0x5eead4);
  const cLatLight = new THREE.Color(0x0d9488);
  const cTiDark = new THREE.Color(0xe2e8f0);
  const cTiLight = new THREE.Color(0xcbd5e1);
  const cGunDark = new THREE.Color(0x1e293b);
  const cGunLight = new THREE.Color(0x475569);
  const cAccDark = new THREE.Color(0x6ee7b7);
  const cAccLight = new THREE.Color(0x0d9488);
  const cDialDark = new THREE.Color(0x2dd4bf);
  const cDialLight = new THREE.Color(0x0d9488);
  const cTickDark = new THREE.Color(0x5eead4);
  const cTickLight = new THREE.Color(0x0f766e);
  const cAmbSonDark = new THREE.Color(0x34d399);
  const cAmbSonLight = new THREE.Color(0x0d9488);
  const cBurADark = new THREE.Color(0x67e8f9);
  const cBurALight = new THREE.Color(0x0284c7);
  const cBurBDark = new THREE.Color(0x6ee7b7);
  const cBurBLight = new THREE.Color(0x10b981);
  const satDarkCols = satellites.map((s) => new THREE.Color(s.darkColor));
  const satLightCols = satellites.map((s) => new THREE.Color(s.lightColor));

  let darkMix = isDark ? 1.0 : 0.0; // 当前连续暗度权重（0=浅色，1=深色）
  let appliedBlendDark = isDark;
  let themeAnimActive = false;
  let themeAnimStartMs = 0;
  let themeAnimFrom = darkMix;
  let themeAnimTo = darkMix;
  let themeAnimWavePulsed = false;
  const THEME_WAVE_DELAY_MS = 320;
  const THEME_WAVE_DUR_MS = 840;

  const applyThemeMix = (mRaw: number) => {
    const m = Math.max(0, Math.min(1, mRaw));
    darkMix = m;
    const hardDark = m >= 0.5;
    isDark = hardDark;

    renderer.toneMappingExposure = 1.08 + (1.15 - 1.08) * m;

    if (hardDark !== appliedBlendDark) {
      appliedBlendDark = hardDark;
      const blend = hardDark ? THREE.AdditiveBlending : THREE.NormalBlending;
      if (hardDark) {
        if (!envDarkRT) envDarkRT = createStudioEnvironment(renderer, true);
        scene.environment = envDarkRT.texture;
      } else {
        if (!envLightRT) envLightRT = createStudioEnvironment(renderer, false);
        scene.environment = envLightRT.texture;
      }
      haloMat.map = hardDark ? haloTexDark : haloTexLight;
      haloMat.blending = blend;
      haloMat.needsUpdate = true;
      glassMat.blending = blend;
      glassMat.needsUpdate = true;
      ambientSonar.mat.blending = blend;
      burstSonarA.mat.blending = blend;
      burstSonarB.mat.blending = blend;
      for (let i = 0; i < flowMaterials.length; i += 1) {
        flowMaterials[i].blending = blend;
        flowMaterials[i].needsUpdate = true;
      }
      for (let i = 0; i < satellites.length; i += 1) {
        satellites[i].haloMat.blending = blend;
        satellites[i].haloMat.needsUpdate = true;
        satellites[i].trailMat.blending = blend;
        satellites[i].trailMat.needsUpdate = true;
      }
      particleMat.blending = blend;
      particleMat.needsUpdate = true;
    }

    ambientLight.color.lerpColors(cAmbientLight, cAmbientDark, m);
    ambientLight.intensity = 0.78 + (0.3 - 0.78) * m;
    keyLight.intensity = 2.3 + (2.5 - 2.3) * m;
    fillLight.color.lerpColors(cFillLight, cFillDark, m);
    fillLight.intensity = 1.3 + (1.2 - 1.3) * m;
    emeraldLight.intensity = 14 + (26 - 14) * m;
    cyanLight.intensity = 12 + (22 - 12) * m;

    crystalMat.color.lerpColors(cCrystalLight, cCrystalDark, m);
    crystalMat.emissive.lerpColors(cCrystalEmLight, cCrystalEmDark, m);
    crystalMat.emissiveIntensity = 0.75 + (1.6 - 0.75) * m;

    coreUniforms.uDark.value = m;
    coreUniforms.uPrimary.value.lerpColors(
      currentOnline ? cPrimOnLight : cPrimOffLight,
      currentOnline ? cPrimOnDark : cPrimOffDark,
      m,
    );
    coreUniforms.uSecondary.value.lerpColors(cSecLight, cSecDark, m);
    coreUniforms.uHighlight.value.lerpColors(cHiLight, cHiDark, m);

    latticeMat.color.lerpColors(cLatLight, cLatDark, m);
    latticeMat.opacity = 0.15 + (0.17 - 0.15) * m;

    glassMat.uniforms.uDark.value = m;

    brushedTitaniumMat.color.lerpColors(cTiLight, cTiDark, m);
    brushedTitaniumMat.roughness = 0.18 + (0.16 - 0.18) * m;
    brushedTitaniumMat.envMapIntensity = 1.45 + (1.55 - 1.45) * m;
    gunmetalMat.color.lerpColors(cGunLight, cGunDark, m);
    accentChromeMat.color.lerpColors(cAccLight, cAccDark, m);

    dialInnerMat.color.lerpColors(cDialLight, cDialDark, m);
    dialInnerMat.opacity = 0.38 + (0.32 - 0.38) * m;
    tickMat.color.lerpColors(cTickLight, cTickDark, m);
    tickMat.opacity = 0.62 + (0.72 - 0.62) * m;

    ambientSonar.mat.color.lerpColors(cAmbSonLight, cAmbSonDark, m);
    burstSonarA.mat.color.lerpColors(cBurALight, cBurADark, m);
    burstSonarB.mat.color.lerpColors(cBurBLight, cBurBDark, m);

    for (let i = 0; i < flowMaterials.length; i += 1) {
      flowMaterials[i].uniforms.uDark.value = m;
    }

    for (let i = 0; i < satellites.length; i += 1) {
      const sat = satellites[i];
      tmpColor.lerpColors(satLightCols[i], satDarkCols[i], m);
      sat.coreMat.emissive.copy(tmpColor);
      sat.coreMat.emissiveIntensity = 1.0 + (2.2 - 1.0) * m;
      sat.haloMat.color.copy(tmpColor);
      sat.haloMat.opacity = 0.58 + (0.92 - 0.58) * m;
      sat.trailMat.uniforms.uColor.value.copy(tmpColor);
      sat.trailMat.uniforms.uDark.value = m;
    }

    particleUniforms.uDark.value = m;
  };

  const setOnline = (online: boolean) => {
    currentOnline = online;
    coreUniforms.uPrimary.value.lerpColors(
      online ? cPrimOnLight : cPrimOffLight,
      online ? cPrimOnDark : cPrimOffDark,
      darkMix,
    );
    emeraldLight.color.setHex(online ? 0x10b981 : 0x06b6d4);
  };

  /**
   * 0ms 热切换 3D 场景明暗主题：
   *   - 当波浪过渡启用了 live-3d 分层时，随波浪扫过右半屏的时间窗连续 60fps 渐变，
   *     全程不停转、不冻结、不闪烁；
   *   - 其他情况则同步切换并立刻渲染一帧。
   */
  const setTheme = (nextTheme: 'dark' | 'light') => {
    if (nextTheme === currentTheme) return;
    currentTheme = nextTheme;
    const targetMix = nextTheme === 'dark' ? 1.0 : 0.0;

    // 预先确保目标环境贴图已在 GPU 就绪，避免中途过半切换时产生卡顿
    if (nextTheme === 'dark' && !envDarkRT) envDarkRT = createStudioEnvironment(renderer, true);
    if (nextTheme === 'light' && !envLightRT) envLightRT = createStudioEnvironment(renderer, false);

    if (document.documentElement.classList.contains('theme-wave-live-3d')) {
      themeAnimActive = true;
      themeAnimStartMs = performance.now();
      themeAnimFrom = darkMix;
      themeAnimTo = targetMix;
      themeAnimWavePulsed = false;
      return;
    }

    themeAnimActive = false;
    applyThemeMix(targetMix);
    renderer.render(scene, camera);
  };

  const setScanning = (scanning: boolean) => {
    if (scanning && !isScanning) {
      scanProgress = 0;
      scanWaveTimer = 0;
    }
    isScanning = scanning;
  };

  const triggerPulse = () => {
    scanProgress = 0;
    scanWaveTimer = 0;
  };

  const mount = (
    container: HTMLDivElement,
    offsetRatio: number,
    online: boolean,
    onRequestScan?: () => void,
  ) => {
    setOnline(online);
    const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

    const getSize = () => ({
      w: Math.max(320, container.clientWidth || window.innerWidth),
      h: Math.max(460, container.clientHeight || 680),
    });

    const updateLayout = (w: number, h: number) => {
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
      renderer.setSize(w, h);
      particleUniforms.uPixelRatio.value = Math.min(window.devicePixelRatio || 1, 2);

      const vFovRad = THREE.MathUtils.degToRad(camera.fov);
      const visibleHeight = 2 * Math.tan(vFovRad / 2) * 7.95;
      const visibleWidth = visibleHeight * (w / h);
      if (w >= 1024) {
        stageAnchor.position.set(Math.min(2.65, visibleWidth * offsetRatio), 0.08, 0);
        stageAnchor.scale.setScalar(Math.max(0.84, Math.min(0.98, (w / 1280) * 0.9)));
      } else {
        stageAnchor.position.set(0, -0.22, 0);
        stageAnchor.scale.setScalar(0.76);
      }
    };

    const { w, h } = getSize();
    updateLayout(w, h);
    container.innerHTML = '';
    container.appendChild(renderer.domElement);

    let pointerX = 0;
    let pointerY = 0;
    let dragging = false;
    let downX = 0;
    let downY = 0;
    let lastX = 0;
    let lastY = 0;
    let scrollFactor = Math.min(1, window.scrollY / 680);
    let inView = true;
    let mounted = true;
    let raf = 0;
    let lastFrameMs = performance.now();

    const onWindowPointerMove = (e: PointerEvent) => {
      const rect = container.getBoundingClientRect();
      if (rect.width > 0 && rect.height > 0) {
        pointerX = Math.max(-1, Math.min(1, ((e.clientX - rect.left) / rect.width - 0.5) * 2));
        pointerY = Math.max(-1, Math.min(1, ((e.clientY - rect.top) / rect.height - 0.5) * 2));
      }
      if (dragging) {
        velY = (e.clientX - lastX) * 0.0085;
        velX = (e.clientY - lastY) * 0.0075;
        dragRotY += velY;
        dragRotX += velX;
        lastX = e.clientX;
        lastY = e.clientY;
      }
    };

    const onPointerDown = (e: PointerEvent) => {
      if (e.button !== 0) return;
      dragging = true;
      velX = 0;
      velY = 0;
      downX = e.clientX;
      downY = e.clientY;
      lastX = e.clientX;
      lastY = e.clientY;
      renderer.domElement.style.cursor = 'grabbing';
    };

    const onPointerUp = (e: PointerEvent) => {
      if (!dragging) return;
      dragging = false;
      renderer.domElement.style.cursor = 'grab';
      // 位移极小则视为点击：触发真实端侧嗅觉扫描（并立即给首帧脉冲反馈）
      if (Math.hypot(e.clientX - downX, e.clientY - downY) < 6) {
        scanProgress = 0;
        scanWaveTimer = 0;
        onRequestScan?.();
      }
    };

    const onScroll = () => {
      scrollFactor = Math.min(1, window.scrollY / 680);
    };

    const ro = new ResizeObserver(() => {
      const sz = getSize();
      updateLayout(sz.w, sz.h);
    });
    ro.observe(container);

    const applyVisualPose = (t: number, s: number, boost: number, instantRoot: boolean) => {
      const pulse = 0.5 + 0.5 * Math.sin(t * 2.0);
      coreUniforms.uTime.value = t * s;
      coreUniforms.uPulse.value = pulse;
      coreUniforms.uBoost.value = boost;
      glassMat.uniforms.uBoost.value = boost;
      particleUniforms.uTime.value = t * s;

      for (let i = 0; i < flowMaterials.length; i += 1) {
        flowMaterials[i].uniforms.uTime.value = t * s;
        flowMaterials[i].uniforms.uBoost.value = boost;
      }

      coreHalo.scale.setScalar(3.3 + pulse * 0.45 + boost * 0.9);
      innerCrystal.rotation.y = -t * 0.85 * s;
      innerCrystal.rotation.x = t * 0.55 * s;
      innerCrystal.scale.setScalar(1 + pulse * 0.06 + boost * 0.15);

      // 常态轻柔扩散波
      const ambPhase = (t * 0.32) % 1;
      ambientSonar.mesh.scale.setScalar(1.0 + ambPhase * 1.55);
      ambientSonar.mat.opacity = (1 - ambPhase) * (0.24 + 0.12 * darkMix);

      // 点击触发的双层高速嗅觉扫描波
      if (scanProgress < 1.0) {
        const pA = Math.min(1, scanProgress * 1.25);
        burstSonarA.mesh.scale.setScalar(0.95 + pA * 2.45);
        burstSonarA.mat.opacity = (1 - pA) * (0.65 + 0.25 * darkMix);

        const pB = Math.max(0, Math.min(1, (scanProgress - 0.14) * 1.25));
        burstSonarB.mesh.scale.setScalar(0.95 + pB * 2.25);
        burstSonarB.mat.opacity = pB > 0 ? (1 - pB) * (0.52 + 0.23 * darkMix) : 0;
      } else {
        burstSonarA.mat.opacity = 0;
        burstSonarB.mat.opacity = 0;
      }

      coreGroup.rotation.y = t * 0.16 * s;
      lattice.rotation.y = -t * 0.24 * s;
      lattice.rotation.x = Math.sin(t * 0.28) * 0.14 * s;

      bezelGroup.rotation.z = -t * 0.14 * s;
      gimbalA.rotation.z = t * 0.34 * s;
      gimbalA.rotation.y = Math.PI * 0.31 + Math.sin(t * 0.26) * 0.18 * s;

      gimbalB.rotation.z = -t * 0.26 * s;
      gimbalB.rotation.x = -Math.PI * 0.16 + Math.cos(t * 0.24) * 0.15 * s;

      dialGroup.rotation.z = t * 0.095 * s;
      ribbonGroup.rotation.y = t * 0.12 * s;
      ribbonGroup.rotation.z = Math.sin(t * 0.2) * 0.08 * s;

      for (let i = 0; i < satellites.length; i += 1) {
        const sat = satellites[i];
        sat.pivot.rotation.z = sat.phase + t * sat.speed * s;
        sat.miniRing.rotation.z = t * 1.4 * s;
      }

      particleField.rotation.y = t * 0.08 * s;

      if (!instantRoot) {
        const targetY = dragRotY + pointerX * 0.3 + t * 0.065 * s + scrollFactor * 0.5;
        const targetX = dragRotX + pointerY * 0.2 - scrollFactor * 0.18;
        root.rotation.y += (targetY - root.rotation.y) * 0.08;
        root.rotation.x += (targetX - root.rotation.x) * 0.08;

        const targetZ = 7.95 - scrollFactor * 0.72 - boost * 0.22;
        camera.position.z += (targetZ - camera.position.z) * 0.07;
      }
    };

    const animate = (now: number) => {
      if (!mounted || !inView || document.hidden) {
        raf = 0;
        return;
      }
      raf = requestAnimationFrame(animate);
      const dt = Math.min(0.05, Math.max(0, (now - lastFrameMs) / 1000));
      lastFrameMs = now;
      const s = reducedMotion ? 0.15 : 1;

      // 随波浪扫过右半屏连续插值 3D 场景配色（全程 60fps 持续运转不静止）
      if (themeAnimActive) {
        const raw = (now - themeAnimStartMs - THEME_WAVE_DELAY_MS) / THEME_WAVE_DUR_MS;
        if (raw >= 0) {
          const clamped = Math.min(1, raw);
          const eased = 0.5 - 0.5 * Math.cos(Math.PI * clamped);
          applyThemeMix(themeAnimFrom + (themeAnimTo - themeAnimFrom) * eased);
          if (!themeAnimWavePulsed && clamped >= 0.42) {
            themeAnimWavePulsed = true;
            if (!isScanning && scanProgress >= 0.85) {
              scanProgress = 0.18;
            }
          }
          if (clamped >= 1) {
            themeAnimActive = false;
          }
        }
      }

      // 脉冲扫描与持续端侧扫描包络推进
      if (isScanning) {
        scanWaveTimer += dt;
        if (scanWaveTimer >= 1.12) {
          scanWaveTimer = 0;
          scanProgress = 0;
        }
      }
      if (scanProgress < 1.0) {
        scanProgress = Math.min(1.0, scanProgress + dt * 0.78);
      }
      const pulseBurst = scanProgress < 1.0 ? Math.sin(scanProgress * Math.PI) : 0;
      const targetBoost = isScanning ? Math.max(0.76, pulseBurst) : pulseBurst;
      scanBoostSmooth += (targetBoost - scanBoostSmooth) * Math.min(1, dt * 8.5);
      const boost = scanBoostSmooth;
      elapsed += dt * (1 + boost * 1.35);
      const t = elapsed;

      if (!dragging) {
        dragRotY += velY;
        dragRotX += velX;
        velY *= 0.945;
        velX *= 0.945;
        if (Math.abs(velY) < 0.0001) velY = 0;
        if (Math.abs(velX) < 0.0001) velX = 0;
      }

      applyVisualPose(t, s, boost, false);
      renderer.render(scene, camera);
    };

    const ensureRunning = () => {
      if (mounted && inView && !document.hidden && !raf) {
        lastFrameMs = performance.now();
        raf = requestAnimationFrame(animate);
      }
    };

    const io = new IntersectionObserver(
      (entries) => {
        inView = Boolean(entries[0]?.isIntersecting);
        if (inView) ensureRunning();
      },
      { threshold: 0.01 },
    );
    io.observe(container);

    const onVis = () => {
      if (!document.hidden) ensureRunning();
    };
    document.addEventListener('visibilitychange', onVis);
    window.addEventListener('pointermove', onWindowPointerMove, { passive: true });
    container.addEventListener('pointerdown', onPointerDown, { passive: true });
    window.addEventListener('pointerup', onPointerUp, { passive: true });
    window.addEventListener('scroll', onScroll, { passive: true });

    applyVisualPose(elapsed, reducedMotion ? 0.15 : 1, scanBoostSmooth, false);
    renderer.render(scene, camera);
    ensureRunning();

    return () => {
      mounted = false;
      if (raf) cancelAnimationFrame(raf);
      io.disconnect();
      ro.disconnect();
      document.removeEventListener('visibilitychange', onVis);
      window.removeEventListener('pointermove', onWindowPointerMove);
      container.removeEventListener('pointerdown', onPointerDown);
      window.removeEventListener('pointerup', onPointerUp);
      window.removeEventListener('scroll', onScroll);
      renderer.domElement.style.cursor = 'grab';
      if (renderer.domElement.parentNode === container) {
        container.removeChild(renderer.domElement);
      }
    };
  };

  const dispose = () => {
    for (const r of disposables) r.dispose();
    envDarkRT?.dispose();
    envLightRT?.dispose();
    renderer.dispose();
  };

  return {
    get theme() {
      return currentTheme;
    },
    mount,
    setTheme,
    setOnline,
    setScanning,
    triggerPulse,
    dispose,
  };
}

let cachedEngine: HeroEngine | null = null;

function getOrCreateEngine(theme: 'dark' | 'light'): HeroEngine {
  if (!cachedEngine) {
    cachedEngine = createHeroEngine(theme);
  } else if (cachedEngine.theme !== theme) {
    cachedEngine.setTheme(theme);
  }
  return cachedEngine;
}

/**
 * 全幅无边界 3D 机器嗅觉核心装置（跨路由复用单例 WebGL 引擎）
 */
export function HeroOlfactionScene({
  className = '',
  online = false,
  scanning = false,
  scanSeq = 0,
  doneSeq = 0,
  onRequestScan,
  desktopOffsetRatio = 0.21,
}: Props) {
  const hostRef = useRef<HTMLDivElement | null>(null);
  const onlineRef = useRef(online);
  const scanningRef = useRef(scanning);
  const onRequestScanRef = useRef(onRequestScan);
  onRequestScanRef.current = onRequestScan;

  const { theme } = useTheme();
  const [fallback, setFallback] = useState(false);
  const [ready, setReady] = useState(Boolean(cachedEngine));

  useLayoutEffect(() => {
    cachedEngine?.setTheme(theme);
  }, [theme]);

  useEffect(() => {
    onlineRef.current = online;
    cachedEngine?.setOnline(online);
  }, [online]);

  useEffect(() => {
    scanningRef.current = scanning;
    cachedEngine?.setScanning(scanning);
  }, [scanning]);

  useEffect(() => {
    if (scanSeq > 0) cachedEngine?.triggerPulse();
  }, [scanSeq]);

  useEffect(() => {
    if (doneSeq > 0) cachedEngine?.triggerPulse();
  }, [doneSeq]);

  useLayoutEffect(() => {
    const container = hostRef.current;
    if (!container) return undefined;

    let unmount: (() => void) | null = null;
    try {
      const engine = getOrCreateEngine(theme);
      engine.setScanning(scanningRef.current);
      unmount = engine.mount(container, desktopOffsetRatio, onlineRef.current, () => {
        onRequestScanRef.current?.();
      });
      setReady(true);
    } catch {
      setFallback(true);
    }

    return () => {
      unmount?.();
    };
    // 主题热切换已由上方 useLayoutEffect -> setTheme 零开销完成，不重挂 DOM
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [desktopOffsetRatio]);

  if (fallback) {
    return (
      <div className={`relative flex items-center justify-center ${className}`}>
        <div className="css-orb-3d">
          <div className="css-orb-ring css-orb-ring--1" />
          <div className="css-orb-ring css-orb-ring--2" />
          <div className="css-orb-core" />
        </div>
      </div>
    );
  }

  return (
    <div
      ref={hostRef}
      className={`relative select-none transition-opacity duration-300 ease-out ${
        ready ? 'opacity-100' : 'opacity-0'
      } ${className}`}
      aria-label="3D 机器嗅觉传感核心"
    />
  );
}
