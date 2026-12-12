/* 检测圆环的吸入粒子：从圆环外侧向环内汇聚，用于采样中的“吸气”反馈 */

function hexToRgb(hex) {
  const value = String(hex).trim().replace('#', '');
  if (value.length === 3) {
    return `${parseInt(value[0] + value[0], 16)}, ${parseInt(value[1] + value[1], 16)}, ${parseInt(value[2] + value[2], 16)}`;
  }
  if (value.length === 6) {
    return `${parseInt(value.slice(0, 2), 16)}, ${parseInt(value.slice(2, 4), 16)}, ${parseInt(value.slice(4, 6), 16)}`;
  }
  return '52, 199, 89';
}

export function createSuctionField(canvas, { ringRadius = 75 } = {}) {
  if (!canvas || typeof canvas.getContext !== 'function') {
    return { setActive() {}, setProgress() {}, destroy() {} };
  }
  const ctx = canvas.getContext('2d');
  if (!ctx) {
    return { setActive() {}, setProgress() {}, destroy() {} };
  }
  const reduce = window.matchMedia('(prefers-reduced-motion: reduce)').matches;

  let width = 0;
  let height = 0;
  let cx = 0;
  let cy = 0;
  let raf = 0;
  let last = 0;
  let active = false;
  let progress = 0;
  let spawn = 0;
  let primary = '52, 199, 89';
  let accent = '87, 227, 155';
  const particles = [];

  function readColors() {
    const styles = getComputedStyle(document.documentElement);
    primary = hexToRgb(styles.getPropertyValue('--green') || '#34C759');
    accent = hexToRgb(styles.getPropertyValue('--hero-accent') || '#57E39B');
  }

  function resize() {
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
    width = rect.width;
    height = rect.height;
    canvas.width = Math.round(width * dpr);
    canvas.height = Math.round(height * dpr);
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    cx = width / 2;
    cy = height / 2;
  }

  function spawnParticle() {
    const angle = Math.random() * Math.PI * 2;
    particles.push({
      angle,
      start: ringRadius + 12 + Math.random() * 20,
      t: 0,
      life: 0.9 + Math.random() * 0.5,
      swirl: (Math.random() - 0.5) * 1.15,
      size: 1 + Math.random() * 1.5,
      alpha: 0.45 + Math.random() * 0.45,
      color: Math.random() < 0.3 ? accent : primary,
    });
  }

  function drawRipple(angle, strength) {
    if (!ctx) return;
    const spread = 0.22 + strength * 0.12;
    ctx.beginPath();
    ctx.arc(cx, cy, ringRadius + 1.5, angle - spread, angle + spread);
    ctx.strokeStyle = `rgba(${primary}, ${0.1 + strength * 0.38})`;
    ctx.lineWidth = 1.4;
    ctx.stroke();
  }

  function step(now) {
    const delta = last ? Math.min(48, now - last) : 16;
    last = now;
    const dt = delta / 1000;

    if (active && !reduce) {
      spawn += dt * 44;
      while (spawn >= 1) {
        spawnParticle();
        spawn -= 1;
      }
    }

    ctx.clearRect(0, 0, width, height);

    /* 环内的一层呼吸光，采样时才有 */
    if (active) {
      const pulse = 0.5 + 0.5 * Math.sin(now / 420);
      const glow = ctx.createRadialGradient(cx, cy, ringRadius * 0.15, cx, cy, ringRadius);
      glow.addColorStop(0, `rgba(${primary}, ${0.08 + pulse * 0.035})`);
      glow.addColorStop(0.7, `rgba(${accent}, ${0.05 + pulse * 0.025})`);
      glow.addColorStop(1, 'rgba(0, 0, 0, 0)');
      ctx.fillStyle = glow;
      ctx.beginPath();
      ctx.arc(cx, cy, ringRadius, 0, Math.PI * 2);
      ctx.fill();
    }

    const speed = 0.85 + progress * 0.65;
    for (let i = particles.length - 1; i >= 0; i -= 1) {
      const particle = particles[i];
      particle.t += (dt / particle.life) * speed;
      if (particle.t >= 1) {
        if (active) drawRipple(particle.angle + particle.swirl, 1 - Math.random() * 0.35);
        particles.splice(i, 1);
        continue;
      }

      const eased = particle.t * particle.t;
      const radius = particle.start + (ringRadius - particle.start) * eased;
      const angle = particle.angle + particle.swirl * eased;
      const x = cx + Math.cos(angle) * radius;
      const y = cy + Math.sin(angle) * radius;
      const fadeIn = Math.min(1, particle.t / 0.12);
      const fadeOut = particle.t > 0.76 ? Math.max(0, (1 - particle.t) / 0.24) : 1;
      const alpha = particle.alpha * fadeIn * fadeOut;
      if (alpha <= 0.01) continue;

      const size = particle.size * (1 - 0.28 * particle.t);
      const trailRadius = radius + 5 + particle.t * 7;
      const tx = cx + Math.cos(angle) * trailRadius;
      const ty = cy + Math.sin(angle) * trailRadius;
      const trail = ctx.createLinearGradient(tx, ty, x, y);
      trail.addColorStop(0, `rgba(${particle.color}, 0)`);
      trail.addColorStop(1, `rgba(${particle.color}, ${alpha * 0.35})`);
      ctx.strokeStyle = trail;
      ctx.lineWidth = Math.max(0.8, size * 0.9);
      ctx.beginPath();
      ctx.moveTo(tx, ty);
      ctx.lineTo(x, y);
      ctx.stroke();

      ctx.shadowBlur = 6 + size * 2;
      ctx.shadowColor = `rgba(${particle.color}, ${alpha * 0.85})`;
      ctx.fillStyle = `rgba(${particle.color}, ${alpha})`;
      ctx.beginPath();
      ctx.arc(x, y, size, 0, Math.PI * 2);
      ctx.fill();
      ctx.shadowBlur = 0;
    }

    if (active || particles.length) {
      raf = requestAnimationFrame(step);
    } else {
      raf = 0;
      last = 0;
      ctx.clearRect(0, 0, width, height);
    }
  }

  function setActive(value) {
    const next = Boolean(value) && !reduce;
    if (next === active) return;
    active = next;
    if (active) {
      readColors();
      resize();
      if (!raf) {
        last = 0;
        raf = requestAnimationFrame(step);
      }
    }
  }

  function setProgress(value) {
    progress = Math.max(0, Math.min(1, Number(value) || 0));
  }

  function destroy() {
    active = false;
    particles.length = 0;
    if (raf) cancelAnimationFrame(raf);
    raf = 0;
    window.removeEventListener('resize', resize);
    ctx.clearRect(0, 0, width, height);
  }

  resize();
  window.addEventListener('resize', resize);

  return { setActive, setProgress, destroy };
}
