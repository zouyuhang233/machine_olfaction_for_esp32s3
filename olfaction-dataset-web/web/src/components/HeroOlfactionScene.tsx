import { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { useTheme } from '../app/ThemeContext';

type Props = {
  className?: string;
  online?: boolean;
};

/** 径向光晕贴图 */
function createGlowTexture(inner: string, mid: string): THREE.CanvasTexture {
  const size = 96;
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

/**
 * 旗舰级 3D 机器嗅觉核心装置（Three.js WebGL）
 *  - 多层嵌套高光能量晶核 + 透明折射气室球壳 + 3 轴精密金属陀螺仪传感环
 *  - 动态赤道脉冲光波环 + 32 特征星座互联网络 + 1800 分子三维螺旋星云流场
 *  - 交互：指针阻尼镜头视差 + 360° 拖拽自由旋转 + 页面滚动 3D 推拉景深
 */
export function HeroOlfactionScene({ className = '', online = false }: Props) {
  const hostRef = useRef<HTMLDivElement | null>(null);
  const { theme } = useTheme();
  const [fallback, setFallback] = useState(false);

  useEffect(() => {
    const container = hostRef.current;
    if (!container) return undefined;

    const reducedMotion = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    const isDark = theme === 'dark';

    let renderer: THREE.WebGLRenderer;
    try {
      renderer = new THREE.WebGLRenderer({
        antialias: true,
        alpha: true,
        powerPreference: 'high-performance',
      });
    } catch {
      setFallback(true);
      return undefined;
    }

    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    renderer.setPixelRatio(dpr);
    renderer.setSize(container.clientWidth || 680, container.clientHeight || 580);
    renderer.toneMapping = THREE.ACESFilmicToneMapping;
    renderer.toneMappingExposure = isDark ? 1.32 : 1.08;
    container.innerHTML = '';
    container.appendChild(renderer.domElement);
    renderer.domElement.style.display = 'block';
    renderer.domElement.style.width = '100%';
    renderer.domElement.style.height = '100%';
    renderer.domElement.style.cursor = 'grab';

    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera(
      38,
      (container.clientWidth || 680) / (container.clientHeight || 580),
      0.1,
      100,
    );
    camera.position.set(0, 0.25, 6.7);

    // 电影级多点布光
    const ambient = new THREE.AmbientLight(isDark ? 0x94a3b8 : 0xe2e8f0, isDark ? 0.55 : 0.95);
    scene.add(ambient);

    const keyLight = new THREE.PointLight(0x10b981, isDark ? 34 : 22, 24, 1.45);
    keyLight.position.set(3.6, 3.0, 4.4);
    scene.add(keyLight);

    const rimLight = new THREE.PointLight(0x06b6d4, isDark ? 30 : 20, 24, 1.45);
    rimLight.position.set(-4.2, -2.0, 3.6);
    scene.add(rimLight);

    const topLight = new THREE.PointLight(0x818cf8, isDark ? 16 : 10, 20, 1.5);
    topLight.position.set(0, 4.5, -2.0);
    scene.add(topLight);

    const root = new THREE.Group();
    scene.add(root);

    // 1) 中央高光微晶能量核（双层折射嵌套）
    const coreGroup = new THREE.Group();
    root.add(coreGroup);

    const innerGeo = new THREE.IcosahedronGeometry(0.62, 2);
    const innerMat = new THREE.MeshPhysicalMaterial({
      color: isDark ? 0x064e3b : 0x0f766e,
      emissive: online ? 0x10b981 : 0x06b6d4,
      emissiveIntensity: isDark ? 1.0 : 0.65,
      roughness: 0.14,
      metalness: 0.72,
      clearcoat: 1,
      clearcoatRoughness: 0.08,
      flatShading: true,
    });
    const innerCore = new THREE.Mesh(innerGeo, innerMat);
    coreGroup.add(innerCore);

    // 核心体积光晕精灵
    const haloTex = createGlowTexture(
      isDark ? 'rgba(52,211,153,0.75)' : 'rgba(16,185,129,0.45)',
      isDark ? 'rgba(6,182,212,0.28)' : 'rgba(6,182,212,0.16)',
    );
    const haloMat = new THREE.SpriteMaterial({
      map: haloTex,
      transparent: true,
      depthWrite: false,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    });
    const coreHalo = new THREE.Sprite(haloMat);
    coreHalo.scale.set(2.9, 2.9, 1);
    coreGroup.add(coreHalo);

    const wireGeo = new THREE.IcosahedronGeometry(0.84, 1);
    const wireMat = new THREE.MeshBasicMaterial({
      color: isDark ? 0x5eead4 : 0x059669,
      wireframe: true,
      transparent: true,
      opacity: isDark ? 0.45 : 0.35,
    });
    const wireShell = new THREE.Mesh(wireGeo, wireMat);
    coreGroup.add(wireShell);

    // 2) 透明光学气室球壳
    const glassGeo = new THREE.SphereGeometry(1.16, 48, 48);
    const glassMat = new THREE.MeshPhysicalMaterial({
      color: isDark ? 0xa7f3d0 : 0x67e8f9,
      roughness: 0.06,
      metalness: 0.08,
      transmission: 0.68,
      transparent: true,
      opacity: isDark ? 0.24 : 0.3,
      ior: 1.48,
      thickness: 0.7,
      clearcoat: 1,
    });
    const glassShell = new THREE.Mesh(glassGeo, glassMat);
    coreGroup.add(glassShell);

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

    const ring1 = new THREE.Mesh(new THREE.TorusGeometry(1.56, 0.025, 18, 128), ringMatA);
    ring1.rotation.x = Math.PI * 0.36;
    ring1.rotation.y = Math.PI * 0.14;
    root.add(ring1);

    const ring2 = new THREE.Mesh(new THREE.TorusGeometry(1.94, 0.02, 18, 128), ringMatB);
    ring2.rotation.x = -Math.PI * 0.28;
    ring2.rotation.z = Math.PI * 0.22;
    root.add(ring2);

    const ring3 = new THREE.Mesh(new THREE.TorusGeometry(2.36, 0.011, 14, 160), ringMatC);
    ring3.rotation.x = Math.PI * 0.46;
    ring3.rotation.y = -Math.PI * 0.18;
    root.add(ring3);

    // 脉冲扫描波环（循环向外扩散消散）
    const pulseGeo = new THREE.TorusGeometry(1.2, 0.012, 12, 96);
    const pulseMat = new THREE.MeshBasicMaterial({
      color: isDark ? 0x34d399 : 0x0891b2,
      transparent: true,
      opacity: 0.5,
    });
    const pulseRing = new THREE.Mesh(pulseGeo, pulseMat);
    pulseRing.rotation.x = Math.PI * 0.42;
    root.add(pulseRing);

    // 刻度节点附着在外环
    const tickGeo = new THREE.BoxGeometry(0.02, 0.085, 0.02);
    const tickMat = new THREE.MeshBasicMaterial({
      color: isDark ? 0x34d399 : 0x059669,
      transparent: true,
      opacity: 0.78,
    });
    for (let i = 0; i < 48; i += 1) {
      const a = (i / 48) * Math.PI * 2;
      const tick = new THREE.Mesh(tickGeo, tickMat);
      tick.position.set(Math.cos(a) * 2.36, Math.sin(a) * 2.36, 0);
      tick.rotation.z = a + Math.PI / 2;
      tick.scale.y = i % 4 === 0 ? 1.5 : 0.75;
      ring3.add(tick);
    }

    // 4) 特征星座节点与激光互联
    const nodeCount = 32;
    const nodePositions: THREE.Vector3[] = [];
    const nodeGeo = new THREE.SphereGeometry(0.036, 12, 12);
    const nodeMat = new THREE.MeshBasicMaterial({
      color: isDark ? 0x67e8f9 : 0x0d9488,
    });
    const nodesGroup = new THREE.Group();
    const goldenAngle = Math.PI * (3 - Math.sqrt(5));
    for (let i = 0; i < nodeCount; i += 1) {
      const y = 1 - (i / (nodeCount - 1)) * 2;
      const r = Math.sqrt(Math.max(0, 1 - y * y));
      const theta = goldenAngle * i;
      const radius = 2.02 + (i % 3) * 0.25;
      const pos = new THREE.Vector3(Math.cos(theta) * r * radius, y * radius * 0.88, Math.sin(theta) * r * radius);
      nodePositions.push(pos);
      const m = new THREE.Mesh(nodeGeo, nodeMat);
      m.position.copy(pos);
      nodesGroup.add(m);
    }
    root.add(nodesGroup);

    const lineCoords: number[] = [];
    for (let i = 0; i < nodePositions.length; i += 1) {
      const a = nodePositions[i];
      if (i % 4 === 0) lineCoords.push(0, 0, 0, a.x, a.y, a.z);
      for (let j = i + 1; j < nodePositions.length; j += 1) {
        if (a.distanceTo(nodePositions[j]) < 1.48) {
          lineCoords.push(a.x, a.y, a.z, nodePositions[j].x, nodePositions[j].y, nodePositions[j].z);
        }
      }
    }
    const lineGeo = new THREE.BufferGeometry();
    lineGeo.setAttribute('position', new THREE.Float32BufferAttribute(lineCoords, 3));
    const lineMat = new THREE.LineBasicMaterial({
      color: isDark ? 0x2dd4bf : 0x0891b2,
      transparent: true,
      opacity: isDark ? 0.18 : 0.2,
    });
    nodesGroup.add(new THREE.LineSegments(lineGeo, lineMat));

    // 5) 1800 分子三维螺旋气旋粒子场
    const particleCount = 1800;
    const pPositions = new Float32Array(particleCount * 3);
    const pColors = new Float32Array(particleCount * 3);
    const pMeta = new Float32Array(particleCount * 3);

    const cEmerald = new THREE.Color(isDark ? 0x10b981 : 0x059669);
    const cCyan = new THREE.Color(isDark ? 0x22d3ee : 0x0284c7);
    const cViolet = new THREE.Color(isDark ? 0xa78bfa : 0x6366f1);

    for (let i = 0; i < particleCount; i += 1) {
      const arm = i % 3;
      const dist = 1.18 + Math.pow(Math.random(), 0.7) * 3.3;
      const angle = (arm * Math.PI * 2) / 3 + dist * 1.2 + (Math.random() - 0.5) * 0.95;
      const y = (Math.random() - 0.5) * (1.1 + dist * 0.45);
      pPositions[i * 3] = Math.cos(angle) * dist;
      pPositions[i * 3 + 1] = y;
      pPositions[i * 3 + 2] = Math.sin(angle) * dist;

      pMeta[i * 3] = dist;
      pMeta[i * 3 + 1] = angle;
      pMeta[i * 3 + 2] = 0.15 + Math.random() * 0.26;

      const pick = Math.random();
      const col = pick < 0.5 ? cEmerald : pick < 0.85 ? cCyan : cViolet;
      pColors[i * 3] = col.r;
      pColors[i * 3 + 1] = col.g;
      pColors[i * 3 + 2] = col.b;
    }

    const pGeo = new THREE.BufferGeometry();
    pGeo.setAttribute('position', new THREE.BufferAttribute(pPositions, 3));
    pGeo.setAttribute('color', new THREE.BufferAttribute(pColors, 3));

    const glowTex = createGlowTexture(
      isDark ? 'rgba(255,255,255,1)' : 'rgba(255,255,255,0.95)',
      isDark ? 'rgba(52,211,153,0.45)' : 'rgba(6,182,212,0.4)',
    );
    const pMat = new THREE.PointsMaterial({
      size: isDark ? 0.092 : 0.082,
      map: glowTex,
      vertexColors: true,
      transparent: true,
      opacity: isDark ? 0.9 : 0.72,
      depthWrite: false,
      blending: isDark ? THREE.AdditiveBlending : THREE.NormalBlending,
    });
    root.add(new THREE.Points(pGeo, pMat));

    // 指针视差 + 拖拽旋转 + 页面滚动景深
    let pointerX = 0;
    let pointerY = 0;
    let dragging = false;
    let lastX = 0;
    let lastY = 0;
    let dragRotY = 0;
    let dragRotX = 0;
    let scrollFactor = 0;

    const onPointerMove = (e: PointerEvent) => {
      const rect = container.getBoundingClientRect();
      pointerX = ((e.clientX - rect.left) / Math.max(1, rect.width) - 0.5) * 2;
      pointerY = ((e.clientY - rect.top) / Math.max(1, rect.height) - 0.5) * 2;
      if (dragging) {
        dragRotY += (e.clientX - lastX) * 0.0085;
        dragRotX = Math.max(-0.95, Math.min(0.95, dragRotX + (e.clientY - lastY) * 0.0075));
        lastX = e.clientX;
        lastY = e.clientY;
      }
    };
    const onPointerDown = (e: PointerEvent) => {
      dragging = true;
      lastX = e.clientX;
      lastY = e.clientY;
      renderer.domElement.style.cursor = 'grabbing';
    };
    const onPointerUp = () => {
      dragging = false;
      renderer.domElement.style.cursor = 'grab';
    };
    const onScroll = () => {
      scrollFactor = Math.min(1, window.scrollY / 680);
    };

    container.addEventListener('pointermove', onPointerMove);
    container.addEventListener('pointerdown', onPointerDown);
    window.addEventListener('pointerup', onPointerUp);
    window.addEventListener('scroll', onScroll, { passive: true });

    const onResize = () => {
      const w = container.clientWidth || 680;
      const h = container.clientHeight || 580;
      camera.aspect = w / h;
      camera.updateProjectionMatrix();
      renderer.setSize(w, h);
    };
    const ro = new ResizeObserver(onResize);
    ro.observe(container);

    let raf = 0;
    const clock = new THREE.Clock();

    const animate = () => {
      raf = requestAnimationFrame(animate);
      const t = clock.getElapsedTime();
      const s = reducedMotion ? 0.15 : 1;

      const pulse = 0.5 + 0.5 * Math.sin(t * 2.3);
      innerMat.emissiveIntensity = (isDark ? 0.82 : 0.5) + pulse * 0.52;
      innerCore.scale.setScalar(1 + pulse * 0.045);
      coreHalo.scale.setScalar(2.7 + pulse * 0.55);

      // 赤道脉冲扫描波循环扩散
      const wavePhase = (t * 0.42) % 1;
      pulseRing.scale.setScalar(0.95 + wavePhase * 1.45);
      pulseMat.opacity = (1 - wavePhase) * (isDark ? 0.55 : 0.38);

      coreGroup.rotation.y = t * 0.36 * s;
      coreGroup.rotation.x = Math.sin(t * 0.42) * 0.2;

      ring1.rotation.z = t * 0.45 * s;
      ring1.rotation.y = Math.PI * 0.14 + Math.sin(t * 0.32) * 0.22;

      ring2.rotation.z = -t * 0.34 * s;
      ring2.rotation.x = -Math.PI * 0.28 + Math.cos(t * 0.28) * 0.2;

      ring3.rotation.z = t * 0.14 * s;
      nodesGroup.rotation.y = -t * 0.13 * s;

      if (!reducedMotion) {
        const posAttr = pGeo.getAttribute('position') as THREE.BufferAttribute;
        const arr = posAttr.array as Float32Array;
        for (let i = 0; i < particleCount; i += 1) {
          const dist = pMeta[i * 3];
          const baseAngle = pMeta[i * 3 + 1];
          const spd = pMeta[i * 3 + 2];
          const a = baseAngle + t * spd * (1.85 / Math.max(1.05, dist));
          const wave = Math.sin(t * 1.15 + dist * 2.3 + baseAngle) * 0.12;
          arr[i * 3] = Math.cos(a) * dist;
          arr[i * 3 + 1] += wave * 0.006;
          arr[i * 3 + 2] = Math.sin(a) * dist;
        }
        posAttr.needsUpdate = true;
      }

      const targetY = dragRotY + pointerX * 0.36 + t * 0.09 * s + scrollFactor * 0.6;
      const targetX = dragRotX + pointerY * 0.24 - scrollFactor * 0.25;
      root.rotation.y += (targetY - root.rotation.y) * 0.065;
      root.rotation.x += (targetX - root.rotation.x) * 0.065;

      // 滚动时轻微推近镜头增加空间沉浸感
      const targetZ = 6.7 - scrollFactor * 0.9;
      camera.position.z += (targetZ - camera.position.z) * 0.06;

      renderer.render(scene, camera);
    };

    animate();

    return () => {
      cancelAnimationFrame(raf);
      ro.disconnect();
      container.removeEventListener('pointermove', onPointerMove);
      container.removeEventListener('pointerdown', onPointerDown);
      window.removeEventListener('pointerup', onPointerUp);
      window.removeEventListener('scroll', onScroll);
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
      pGeo.dispose();
      pMat.dispose();
      glowTex.dispose();
      renderer.dispose();
    };
  }, [theme, online]);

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

  return <div ref={hostRef} className={`relative select-none ${className}`} aria-label="3D 机器嗅觉传感核心" />;
}
