import { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { useTheme } from '../app/ThemeContext';

type Props = {
  className?: string;
  online?: boolean;
  /** 桌面宽屏下将核心向右侧偏移（占可见世界宽度比例，0 为居中，如 0.21 靠右） */
  desktopOffsetRatio?: number;
};

/** 径向光晕贴图 */
function createGlowTexture(inner: string, mid: string): THREE.CanvasTexture {
  const size = 64;
  const canvas = document.createElement('canvas');
  canvas.width = size;
  canvas.height = size;
  const ctx = canvas.getContext('2d');
  if (ctx) {
    const g = ctx.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
    g.addColorStop(0, inner);
    g.addColorStop(0.28, mid);
    g.addColorStop(1, 'rgba(0,0,0,0)');
    ctx.fillStyle = g;
    ctx.fillRect(0, 0, size, size);
  }
  const tex = new THREE.CanvasTexture(canvas);
  tex.needsUpdate = true;
  return tex;
}

type HeroEngine = {
  theme: 'dark' | 'light';
  mount: (container: HTMLDivElement, offsetRatio: number, online: boolean) => () => void;
  setOnline: (online: boolean) => void;
  dispose: () => void;
};

/**
 * 创建可跨路由复用的 WebGL 引擎实例：
 * 离开首页时仅休眠暂停渲染并脱离 DOM，切回首页时毫秒级复挂，避免重复编译 Shader 导致切页卡顿。
 */
function createHeroEngine(theme: 'dark' | 'light'): HeroEngine {
  const isDark = theme === 'dark';
  const renderer = new THREE.WebGLRenderer({
    antialias: true,
    alpha: true,
    powerPreference: 'high-performance',
  });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 1.75));
  renderer.toneMapping = THREE.ACESFilmicToneMapping;
  renderer.toneMappingExposure = isDark ? 1.28 : 1.06;
  renderer.domElement.style.display = 'block';
  renderer.domElement.style.width = '100%';
  renderer.domElement.style.height = '100%';
  renderer.domElement.style.cursor = 'grab';

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(40, 16 / 9, 0.1, 100);
  camera.position.set(0, 0.1, 7.8);

  // 电影级多点布光
  scene.add(new THREE.AmbientLight(isDark ? 0x94a3b8 : 0xe2e8f0, isDark ? 0.62 : 1.02));
  const keyLight = new THREE.PointLight(0x10b981, isDark ? 34 : 24, 28, 1.4);
  keyLight.position.set(4.8, 3.2, 4.8);
  scene.add(keyLight);

  const rimLight = new THREE.PointLight(0x06b6d4, isDark ? 30 : 21, 28, 1.4);
  rimLight.position.set(-4.6, -2.0, 4.0);
  scene.add(rimLight);

  const topLight = new THREE.PointLight(0x818cf8, isDark ? 16 : 11, 24, 1.5);
  topLight.position.set(1.2, 4.8, -2.0);
  scene.add(topLight);

  const stageAnchor = new THREE.Group();
  scene.add(stageAnchor);

  const root = new THREE.Group();
  stageAnchor.add(root);

  // 1) 中央高光微晶能量核
  const coreGroup = new THREE.Group();
  root.add(coreGroup);

  const innerGeo = new THREE.IcosahedronGeometry(0.64, 2);
  const innerMat = new THREE.MeshPhysicalMaterial({
    color: isDark ? 0x064e3b : 0x0f766e,
    emissive: 0x06b6d4,
    emissiveIntensity: isDark ? 1.0 : 0.65,
    roughness: 0.14,
    metalness: 0.72,
    clearcoat: 1,
    clearcoatRoughness: 0.08,
    flatShading: true,
  });
  const innerCore = new THREE.Mesh(innerGeo, innerMat);
  coreGroup.add(innerCore);

  const haloTex = createGlowTexture(
    isDark ? 'rgba(52,211,153,0.75)' : 'rgba(16,185,129,0.44)',
    isDark ? 'rgba(6,182,212,0.28)' : 'rgba(6,182,212,0.16)',
  );
  const haloMat = new THREE.SpriteMaterial({
    map: haloTex,
    transparent: true,
    depthWrite: false,
    blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
  });
  const coreHalo = new THREE.Sprite(haloMat);
  coreHalo.scale.set(3.0, 3.0, 1);
  coreGroup.add(coreHalo);

  const wireGeo = new THREE.IcosahedronGeometry(0.86, 1);
  const wireMat = new THREE.MeshBasicMaterial({
    color: isDark ? 0x5eead4 : 0x059669,
    wireframe: true,
    transparent: true,
    opacity: isDark ? 0.42 : 0.34,
  });
  coreGroup.add(new THREE.Mesh(wireGeo, wireMat));

  // 2) 轻量化光学气室球壳
  const glassGeo = new THREE.SphereGeometry(1.18, 36, 36);
  const glassMat = new THREE.MeshPhysicalMaterial({
    color: isDark ? 0xa7f3d0 : 0x67e8f9,
    roughness: 0.08,
    metalness: 0.12,
    transparent: true,
    opacity: isDark ? 0.19 : 0.24,
    clearcoat: 1,
    clearcoatRoughness: 0.05,
    depthWrite: false,
  });
  coreGroup.add(new THREE.Mesh(glassGeo, glassMat));

  // 3) 精密金属陀螺仪三环 + 呼吸扫描脉冲环
  const ringMatA = new THREE.MeshStandardMaterial({
    color: isDark ? 0x6ee7b7 : 0x0d9488,
    emissive: 0x10b981,
    emissiveIntensity: isDark ? 0.38 : 0.16,
    metalness: 0.92,
    roughness: 0.16,
  });
  const ringMatB = new THREE.MeshStandardMaterial({
    color: isDark ? 0x67e8f9 : 0x0284c7,
    emissive: 0x06b6d4,
    emissiveIntensity: isDark ? 0.34 : 0.14,
    metalness: 0.9,
    roughness: 0.18,
  });
  const ringMatC = new THREE.MeshStandardMaterial({
    color: isDark ? 0xe2e8f0 : 0x475569,
    metalness: 0.94,
    roughness: 0.22,
    transparent: true,
    opacity: isDark ? 0.62 : 0.5,
  });

  const ring1 = new THREE.Mesh(new THREE.TorusGeometry(1.58, 0.025, 14, 96), ringMatA);
  ring1.rotation.x = Math.PI * 0.36;
  ring1.rotation.y = Math.PI * 0.14;
  root.add(ring1);

  const ring2 = new THREE.Mesh(new THREE.TorusGeometry(1.98, 0.02, 14, 96), ringMatB);
  ring2.rotation.x = -Math.PI * 0.28;
  ring2.rotation.z = Math.PI * 0.22;
  root.add(ring2);

  const ring3 = new THREE.Mesh(new THREE.TorusGeometry(2.44, 0.011, 12, 112), ringMatC);
  ring3.rotation.x = Math.PI * 0.46;
  ring3.rotation.y = -Math.PI * 0.18;
  root.add(ring3);

  const pulseGeo = new THREE.TorusGeometry(1.22, 0.012, 10, 72);
  const pulseMat = new THREE.MeshBasicMaterial({
    color: isDark ? 0x34d399 : 0x0891b2,
    transparent: true,
    opacity: 0.5,
  });
  const pulseRing = new THREE.Mesh(pulseGeo, pulseMat);
  pulseRing.rotation.x = Math.PI * 0.42;
  root.add(pulseRing);

  // 48 个刻度合并为 1 个 InstancedMesh
  const tickGeo = new THREE.BoxGeometry(0.02, 0.088, 0.02);
  const tickMat = new THREE.MeshBasicMaterial({
    color: isDark ? 0x34d399 : 0x059669,
    transparent: true,
    opacity: 0.78,
  });
  const ticksMesh = new THREE.InstancedMesh(tickGeo, tickMat, 48);
  const dummy = new THREE.Object3D();
  for (let i = 0; i < 48; i += 1) {
    const a = (i / 48) * Math.PI * 2;
    dummy.position.set(Math.cos(a) * 2.44, Math.sin(a) * 2.44, 0);
    dummy.rotation.set(0, 0, a + Math.PI / 2);
    dummy.scale.set(1, i % 4 === 0 ? 1.5 : 0.75, 1);
    dummy.updateMatrix();
    ticksMesh.setMatrixAt(i, dummy.matrix);
  }
  ticksMesh.instanceMatrix.needsUpdate = true;
  ring3.add(ticksMesh);

  // 4) 36 个舒展特征星座节点与激光互联
  const nodeCount = 36;
  const nodePositions: THREE.Vector3[] = [];
  const nodeGeo = new THREE.SphereGeometry(0.036, 10, 10);
  const nodeMat = new THREE.MeshBasicMaterial({
    color: isDark ? 0x67e8f9 : 0x0d9488,
  });
  const nodesGroup = new THREE.Group();
  const nodesMesh = new THREE.InstancedMesh(nodeGeo, nodeMat, nodeCount);
  const goldenAngle = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < nodeCount; i += 1) {
    const y = 1 - (i / (nodeCount - 1)) * 2;
    const r = Math.sqrt(Math.max(0, 1 - y * y));
    const theta = goldenAngle * i;
    const radius = 2.15 + (i % 4) * 0.34;
    const pos = new THREE.Vector3(
      Math.cos(theta) * r * radius,
      y * radius * 0.86,
      Math.sin(theta) * r * radius,
    );
    nodePositions.push(pos);
    dummy.position.copy(pos);
    dummy.rotation.set(0, 0, 0);
    dummy.scale.setScalar(1);
    dummy.updateMatrix();
    nodesMesh.setMatrixAt(i, dummy.matrix);
  }
  nodesMesh.instanceMatrix.needsUpdate = true;
  nodesGroup.add(nodesMesh);
  root.add(nodesGroup);

  const lineCoords: number[] = [];
  for (let i = 0; i < nodePositions.length; i += 1) {
    const a = nodePositions[i];
    if (i % 4 === 0) lineCoords.push(0, 0, 0, a.x, a.y, a.z);
    for (let j = i + 1; j < nodePositions.length; j += 1) {
      if (a.distanceTo(nodePositions[j]) < 1.62) {
        lineCoords.push(a.x, a.y, a.z, nodePositions[j].x, nodePositions[j].y, nodePositions[j].z);
      }
    }
  }
  const lineGeo = new THREE.BufferGeometry();
  lineGeo.setAttribute('position', new THREE.Float32BufferAttribute(lineCoords, 3));
  const lineMat = new THREE.LineBasicMaterial({
    color: isDark ? 0x2dd4bf : 0x0891b2,
    transparent: true,
    opacity: isDark ? 0.17 : 0.19,
  });
  nodesGroup.add(new THREE.LineSegments(lineGeo, lineMat));

  // 5) 双层广阔三维螺旋分子星云
  const buildParticleLayer = (
    count: number,
    minR: number,
    maxR: number,
    size: number,
    ySpread: number,
  ) => {
    const pPositions = new Float32Array(count * 3);
    const pColors = new Float32Array(count * 3);
    const cEmerald = new THREE.Color(isDark ? 0x10b981 : 0x059669);
    const cCyan = new THREE.Color(isDark ? 0x22d3ee : 0x0284c7);
    const cViolet = new THREE.Color(isDark ? 0xa78bfa : 0x6366f1);

    for (let i = 0; i < count; i += 1) {
      const arm = i % 3;
      const dist = minR + Math.pow(Math.random(), 0.78) * (maxR - minR);
      const angle = (arm * Math.PI * 2) / 3 + dist * 1.05 + (Math.random() - 0.5) * 1.15;
      const y = (Math.random() - 0.5) * (ySpread + dist * 0.36);
      pPositions[i * 3] = Math.cos(angle) * dist;
      pPositions[i * 3 + 1] = y;
      pPositions[i * 3 + 2] = Math.sin(angle) * dist;

      const pick = Math.random();
      const col = pick < 0.5 ? cEmerald : pick < 0.85 ? cCyan : cViolet;
      pColors[i * 3] = col.r;
      pColors[i * 3 + 1] = col.g;
      pColors[i * 3 + 2] = col.b;
    }

    const geo = new THREE.BufferGeometry();
    geo.setAttribute('position', new THREE.BufferAttribute(pPositions, 3));
    geo.setAttribute('color', new THREE.BufferAttribute(pColors, 3));
    const tex = createGlowTexture(
      isDark ? 'rgba(255,255,255,1)' : 'rgba(255,255,255,0.95)',
      isDark ? 'rgba(52,211,153,0.45)' : 'rgba(6,182,212,0.4)',
    );
    const mat = new THREE.PointsMaterial({
      size,
      map: tex,
      vertexColors: true,
      transparent: true,
      opacity: isDark ? 0.88 : 0.7,
      depthWrite: false,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    });
    return { points: new THREE.Points(geo, mat), geo, mat, tex };
  };

  const innerCloud = buildParticleLayer(580, 1.25, 2.95, isDark ? 0.095 : 0.084, 1.1);
  const outerCloud = buildParticleLayer(640, 2.5, 6.8, isDark ? 0.078 : 0.068, 2.1);
  root.add(innerCloud.points);
  root.add(outerCloud.points);

  // 持久化的旋转状态，切回首页时无缝衔接
  let dragRotY = 0;
  let dragRotX = 0;
  let velY = 0;
  let velX = 0;
  let elapsed = 0;

  const setOnline = (online: boolean) => {
    innerMat.emissive.setHex(online ? 0x10b981 : 0x06b6d4);
  };

  const mount = (container: HTMLDivElement, offsetRatio: number, online: boolean) => {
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

      const vFovRad = THREE.MathUtils.degToRad(camera.fov);
      const visibleHeight = 2 * Math.tan(vFovRad / 2) * 7.8;
      const visibleWidth = visibleHeight * (w / h);
      if (w >= 1024) {
        stageAnchor.position.set(Math.min(2.75, visibleWidth * offsetRatio), 0.06, 0);
        stageAnchor.scale.setScalar(Math.max(0.78, Math.min(0.92, (w / 1280) * 0.85)));
      } else {
        stageAnchor.position.set(0, -0.3, 0);
        stageAnchor.scale.setScalar(0.74);
      }
    };

    const { w, h } = getSize();
    updateLayout(w, h);
    container.innerHTML = '';
    container.appendChild(renderer.domElement);

    let pointerX = 0;
    let pointerY = 0;
    let dragging = false;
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
      lastX = e.clientX;
      lastY = e.clientY;
      renderer.domElement.style.cursor = 'grabbing';
    };

    const onPointerUp = () => {
      if (!dragging) return;
      dragging = false;
      renderer.domElement.style.cursor = 'grab';
    };

    const onScroll = () => {
      scrollFactor = Math.min(1, window.scrollY / 680);
    };

    const ro = new ResizeObserver(() => {
      const sz = getSize();
      updateLayout(sz.w, sz.h);
    });
    ro.observe(container);

    const animate = (now: number) => {
      if (!mounted || !inView || document.hidden) {
        raf = 0;
        return;
      }
      raf = requestAnimationFrame(animate);
      const dt = Math.min(0.05, Math.max(0, (now - lastFrameMs) / 1000));
      lastFrameMs = now;
      elapsed += dt;
      const t = elapsed;
      const s = reducedMotion ? 0.15 : 1;

      if (!dragging) {
        dragRotY += velY;
        dragRotX += velX;
        velY *= 0.935;
        velX *= 0.935;
        if (Math.abs(velY) < 0.0001) velY = 0;
        if (Math.abs(velX) < 0.0001) velX = 0;
      }

      const pulse = 0.5 + 0.5 * Math.sin(t * 2.3);
      innerMat.emissiveIntensity = (isDark ? 0.82 : 0.5) + pulse * 0.52;
      innerCore.scale.setScalar(1 + pulse * 0.045);
      coreHalo.scale.setScalar(2.75 + pulse * 0.55);

      const wavePhase = (t * 0.42) % 1;
      pulseRing.scale.setScalar(0.95 + wavePhase * 1.55);
      pulseMat.opacity = (1 - wavePhase) * (isDark ? 0.55 : 0.38);

      coreGroup.rotation.y = t * 0.36 * s;
      coreGroup.rotation.x = Math.sin(t * 0.42) * 0.2;

      ring1.rotation.z = t * 0.45 * s;
      ring1.rotation.y = Math.PI * 0.14 + Math.sin(t * 0.32) * 0.22;

      ring2.rotation.z = -t * 0.34 * s;
      ring2.rotation.x = -Math.PI * 0.28 + Math.cos(t * 0.28) * 0.2;

      ring3.rotation.z = t * 0.14 * s;
      nodesGroup.rotation.y = -t * 0.13 * s;

      innerCloud.points.rotation.y = t * 0.22 * s;
      innerCloud.points.rotation.x = Math.sin(t * 0.24) * 0.08 * s;
      outerCloud.points.rotation.y = -t * 0.1 * s;
      outerCloud.points.rotation.z = Math.cos(t * 0.16) * 0.05 * s;

      const targetY = dragRotY + pointerX * 0.32 + t * 0.09 * s + scrollFactor * 0.55;
      const targetX = dragRotX + pointerY * 0.2 - scrollFactor * 0.22;
      root.rotation.y += (targetY - root.rotation.y) * 0.08;
      root.rotation.x += (targetX - root.rotation.x) * 0.08;

      const targetZ = 7.8 - scrollFactor * 0.8;
      camera.position.z += (targetZ - camera.position.z) * 0.06;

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
    innerGeo.dispose();
    innerMat.dispose();
    haloTex.dispose();
    haloMat.dispose();
    wireGeo.dispose();
    wireMat.dispose();
    glassGeo.dispose();
    glassMat.dispose();
    ring1.geometry.dispose();
    ring2.geometry.dispose();
    ring3.geometry.dispose();
    ringMatA.dispose();
    ringMatB.dispose();
    ringMatC.dispose();
    pulseGeo.dispose();
    pulseMat.dispose();
    tickGeo.dispose();
    tickMat.dispose();
    nodeGeo.dispose();
    nodeMat.dispose();
    lineGeo.dispose();
    lineMat.dispose();
    innerCloud.geo.dispose();
    innerCloud.mat.dispose();
    innerCloud.tex.dispose();
    outerCloud.geo.dispose();
    outerCloud.mat.dispose();
    outerCloud.tex.dispose();
    renderer.dispose();
  };

  return { theme, mount, setOnline, dispose };
}

let cachedEngine: HeroEngine | null = null;

function getOrCreateEngine(theme: 'dark' | 'light'): HeroEngine {
  if (cachedEngine && cachedEngine.theme === theme) {
    return cachedEngine;
  }
  cachedEngine?.dispose();
  cachedEngine = createHeroEngine(theme);
  return cachedEngine;
}

/**
 * 全幅无边界 3D 机器嗅觉核心装置（跨路由复用单例 WebGL 引擎）
 */
export function HeroOlfactionScene({
  className = '',
  online = false,
  desktopOffsetRatio = 0.21,
}: Props) {
  const hostRef = useRef<HTMLDivElement | null>(null);
  const onlineRef = useRef(online);
  const { theme } = useTheme();
  const [fallback, setFallback] = useState(false);
  const [ready, setReady] = useState(Boolean(cachedEngine && cachedEngine.theme === theme));

  useEffect(() => {
    onlineRef.current = online;
    cachedEngine?.setOnline(online);
  }, [online]);

  useEffect(() => {
    const container = hostRef.current;
    if (!container) return undefined;

    let unmount: (() => void) | null = null;
    let cancelled = false;

    const attach = () => {
      if (cancelled || !container) return;
      try {
        const engine = getOrCreateEngine(theme);
        unmount = engine.mount(container, desktopOffsetRatio, onlineRef.current);
        setReady(true);
      } catch {
        setFallback(true);
      }
    };

    // 如果已缓存同主题引擎，立即同步复挂（<1ms 无延迟）；首次创建才延后 1 帧避免阻塞首帧动画
    if (cachedEngine && cachedEngine.theme === theme) {
      attach();
      return () => {
        cancelled = true;
        unmount?.();
      };
    }

    setReady(false);
    const rafId = requestAnimationFrame(attach);
    return () => {
      cancelled = true;
      cancelAnimationFrame(rafId);
      unmount?.();
    };
  }, [theme, desktopOffsetRatio]);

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
