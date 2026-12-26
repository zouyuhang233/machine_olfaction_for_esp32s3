"""
Olfaction Clarity — Wallpaper-Engine 风格动态壁纸生成器
------------------------------------------------------
基于静态高清原图，生成无缝循环的 Animated WebP 动态壁纸（严格 <= 4 MiB）：
1. 指尖主蝴蝶 & 右上发饰蝴蝶局部锚定透视振翅 + 核心呼吸脉冲光晕
2. 左右飘逸发丝 & 左侧樱花散景夜风波浪（严格保护面部双眸与手指区域）
3. 近百颗青绿 / 冰蓝 / 暖金萤火粒子、四芒星芒与上空柔光散景（周期闭环无缝衔接）

用法：
    python make_animated_wallpaper.py [原图路径] [输出webp路径]
"""

import math
import os
import sys
import cv2
import numpy as np
from PIL import Image

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SRC = os.path.normpath(
    os.path.join(SCRIPT_DIR, "..", "olfaction-clarity-theme", "assets", "home-wallpaper.jpg")
)
DEFAULT_OUT = os.path.normpath(
    os.path.join(SCRIPT_DIR, "..", "olfaction-clarity-theme", "assets", "home-wallpaper.webp")
)
LIVE_PLUGIN_OUT = r"C:\Users\zyh\.gemini\config\plugins\olfaction-clarity-theme\assets\home-wallpaper.webp"
LIVE_PLUGIN_SRC = r"C:\Users\zyh\.gemini\config\plugins\olfaction-clarity-theme\assets\home-wallpaper.jpg"

# 可调核心参数（分辨率、帧数、单帧时长、体积上限）
W, H = 1440, 810
N_FRAMES = 56
FRAME_MS = 72  # 56 * 72ms = 4.03s 无缝舒缓循环
MAX_BYTES = int(3.85 * 1024 * 1024)  # 留余量，严格低于 Antigravity 4 MiB 上限

# 特效强度倍率（调大/调小可直接改这里）
FLAP_SCALE = 1.85       # 蝴蝶振翅幅度
HAIR_WAVE_SCALE = 1.65  # 发丝与背景微风幅度
GLOW_SCALE = 1.45       # 核心脉冲与星芒亮度


def smooth_ellipse(u, v, cx, cy, rx, ry, angle_deg=0.0, power=2.0):
    a = math.radians(angle_deg)
    ca, sa = math.cos(a), math.sin(a)
    du = u - cx
    dv = v - cy
    xr = (du * ca + dv * sa) / rx
    yr = (-du * sa + dv * ca) / ry
    d = np.sqrt(xr * xr + yr * yr)
    m = np.clip(1.0 - d, 0.0, 1.0)
    return (m * m * (3.0 - 2.0 * m)) ** (power * 0.5)


def add_glow_circle(layer, x, y, radius, color_bgr, alpha):
    if alpha <= 0.002 or radius < 0.8:
        return
    h, w, _ = layer.shape
    r_int = int(math.ceil(radius * 2.6))
    x0 = max(0, int(x) - r_int)
    x1 = min(w, int(x) + r_int + 1)
    y0 = max(0, int(y) - r_int)
    y1 = min(h, int(y) + r_int + 1)
    if x0 >= x1 or y0 >= y1:
        return
    yy, xx = np.mgrid[y0:y1, x0:x1]
    d2 = ((xx - x) ** 2 + (yy - y) ** 2) / (radius * radius)
    g = np.exp(-d2 * 1.45) * 0.72 + np.exp(-d2 * 0.30) * 0.28
    g = (g * alpha)[..., None]
    layer[y0:y1, x0:x1] += g * color_bgr


def add_star_glint(layer, x, y, radius, color_bgr, alpha):
    if alpha <= 0.004 or radius < 0.8:
        return
    h, w, _ = layer.shape
    r_int = int(math.ceil(radius * 3.1))
    x0 = max(0, int(x) - r_int)
    x1 = min(w, int(x) + r_int + 1)
    y0 = max(0, int(y) - r_int)
    y1 = min(h, int(y) + r_int + 1)
    if x0 >= x1 or y0 >= y1:
        return
    yy, xx = np.mgrid[y0:y1, x0:x1]
    dx = (xx - x) / radius
    dy = (yy - y) / radius
    core = np.exp(-(dx * dx + dy * dy) * 2.1)
    cross = (
        np.exp(-(dx * dx * 16.0 + dy * dy * 0.50))
        + np.exp(-(dy * dy * 16.0 + dx * dx * 0.50))
    ) * 0.48
    g = np.clip(core + cross, 0.0, 1.45) * alpha
    layer[y0:y1, x0:x1] += g[..., None] * color_bgr


def generate_wallpaper(src_path, out_path, preview_path=None):
    # cv2.imread on Windows with Unicode paths: read via numpy.fromfile + imdecode
    raw_bytes = np.fromfile(src_path, dtype=np.uint8)
    raw_bgr = cv2.imdecode(raw_bytes, cv2.IMREAD_COLOR)
    assert raw_bgr is not None, f"Cannot read image: {src_path}"
    base_bgr = cv2.resize(raw_bgr, (W, H), interpolation=cv2.INTER_AREA).astype(np.float32) / 255.0

    y_grid, x_grid = np.mgrid[0:H, 0:W].astype(np.float32)
    u = x_grid / float(W)
    v = y_grid / float(H)

    # --- 1. 区域保护与动态权重遮罩 ---
    face_protect = np.clip(
        smooth_ellipse(u, v, 0.545, 0.415, 0.165, 0.145, angle_deg=6.0, power=1.5)
        + smooth_ellipse(u, v, 0.455, 0.390, 0.075, 0.065, power=1.2)
        + smooth_ellipse(u, v, 0.635, 0.415, 0.085, 0.070, power=1.2),
        0.0,
        1.0,
    )
    hand_protect = smooth_ellipse(u, v, 0.690, 0.785, 0.255, 0.220, angle_deg=-8.0, power=1.6)
    protect_all = np.clip(np.maximum(face_protect, hand_protect), 0.0, 1.0)

    # 指尖主蝴蝶（锚定在指尖光核 0.405, 0.655，翅尖摆动最大）
    bf1_upper = smooth_ellipse(u, v, 0.338, 0.505, 0.125, 0.185, angle_deg=-34.0, power=1.35)
    bf1_lower = smooth_ellipse(u, v, 0.310, 0.695, 0.125, 0.105, angle_deg=-22.0, power=1.35)
    bf1_mask = np.clip((bf1_upper + bf1_lower) * (1.0 - 0.88 * hand_protect), 0.0, 1.0)
    bf1_du = u - 0.405
    bf1_dv = v - 0.655
    bf1_r = np.clip(np.sqrt(bf1_du * bf1_du + bf1_dv * bf1_dv) / 0.22, 0.0, 1.45)

    # 右上发饰蝴蝶（锚定在 0.875, 0.245）
    bf2_mask = smooth_ellipse(u, v, 0.905, 0.150, 0.115, 0.165, angle_deg=26.0, power=1.35)
    bf2_du = u - 0.875
    bf2_dv = v - 0.245
    bf2_r = np.clip(np.sqrt(bf2_du * bf2_du + bf2_dv * bf2_dv) / 0.17, 0.0, 1.45)

    # 飘逸发丝遮罩（严格避开面部、眼睛与手部）
    hair_left = smooth_ellipse(u, v, 0.285, 0.330, 0.185, 0.270, angle_deg=-18.0, power=1.65)
    hair_top = smooth_ellipse(u, v, 0.550, 0.125, 0.295, 0.150, power=1.65)
    hair_right = smooth_ellipse(u, v, 0.855, 0.500, 0.170, 0.345, angle_deg=8.0, power=1.65)
    hair_mask = np.clip((hair_left + hair_top * 0.72 + hair_right * 0.88) * (1.0 - protect_all), 0.0, 1.0)
    hair_mask = hair_mask * (1.0 - 0.82 * bf1_mask)

    # 左侧背景樱花与虚化微风
    bg_left = smooth_ellipse(u, v, 0.105, 0.540, 0.140, 0.390, power=1.5) * (1.0 - bf1_mask)

    # --- 2. 强化版周期闭环萤火粒子系统（共 96 颗，首尾 100% 无缝） ---
    rng = np.random.default_rng(202612262)
    particles = []
    palette_bgr = [
        np.array([0.82, 0.99, 0.52], dtype=np.float32),  # 荧光翡翠青
        np.array([0.98, 0.93, 0.42], dtype=np.float32),  # 冰透水蓝
        np.array([0.58, 0.93, 1.00], dtype=np.float32),  # 萤火暖金
        np.array([0.99, 1.00, 0.90], dtype=np.float32),  # 星光冷白
    ]

    # 集群 A：主蝴蝶羽翼与尾光升腾流光（44 颗）
    for i in range(44):
        particles.append({
            "kind": "rise",
            "x0": float(rng.uniform(0.05, 0.48) * W),
            "y0": float(rng.uniform(0.32, 0.94) * H),
            "dx": float(rng.uniform(-62, 38)),
            "dy": float(rng.uniform(-130, -52)),
            "sway": float(rng.uniform(9, 24)),
            "phase": float(rng.uniform(0.0, 1.0)),
            "radius": float(rng.uniform(2.2, 7.8)),
            "alpha": float(rng.uniform(0.42, 0.90)),
            "color": palette_bgr[i % len(palette_bgr)],
            "star": (i % 3 == 0),
        })

    # 集群 B：右上发饰蝴蝶流光星尘（20 颗）
    for i in range(20):
        particles.append({
            "kind": "rise",
            "x0": float(rng.uniform(0.72, 0.98) * W),
            "y0": float(rng.uniform(0.05, 0.46) * H),
            "dx": float(rng.uniform(-34, 38)),
            "dy": float(rng.uniform(-78, -32)),
            "sway": float(rng.uniform(6, 16)),
            "phase": float(rng.uniform(0.0, 1.0)),
            "radius": float(rng.uniform(2.0, 6.4)),
            "alpha": float(rng.uniform(0.36, 0.82)),
            "color": palette_bgr[(i + 1) % len(palette_bgr)],
            "star": (i % 3 == 0),
        })

    # 集群 C：顶部可视区与全屏梦幻萤火散景（32 颗，含大号柔光散景球 + 锐利星芒）
    for i in range(32):
        is_bokeh = (i % 4 == 0)
        particles.append({
            "kind": "orbit",
            "cx": float(rng.uniform(0.03, 0.96) * W),
            "cy": float(rng.uniform(0.03, 0.56) * H),
            "rx": float(rng.uniform(14, 40)),
            "ry": float(rng.uniform(9, 25)),
            "phase": float(rng.uniform(0.0, 2.0 * math.pi)),
            "twinkle_freq": int(rng.choice([1, 2])),
            "radius": float(rng.uniform(7.5, 14.0) if is_bokeh else rng.uniform(2.4, 6.8)),
            "alpha": float(rng.uniform(0.18, 0.38) if is_bokeh else rng.uniform(0.35, 0.78)),
            "color": palette_bgr[i % len(palette_bgr)],
            "star": (not is_bokeh and i % 3 == 1),
        })

    frames_pil = []
    preview_idxs = {0, N_FRAMES // 4, N_FRAMES // 2, (3 * N_FRAMES) // 4}
    preview_frames = []

    for fi in range(N_FRAMES):
        t = fi / float(N_FRAMES)
        ang = 2.0 * math.pi * t

        # 主蝴蝶振翅（幅度增强 1.85x，带轻快双谐波振翅节律）
        flap1 = math.sin(ang) + 0.28 * math.sin(2.0 * ang + 0.35)
        dx_bf1 = bf1_mask * bf1_r * (-bf1_du * 36.0 * FLAP_SCALE * flap1 + 5.0 * FLAP_SCALE * flap1)
        dy_bf1 = bf1_mask * bf1_r * (-bf1_dv * 18.0 * FLAP_SCALE * flap1 - 8.2 * FLAP_SCALE * flap1)

        # 发饰蝴蝶振翅（错相 +1.35 rad）
        flap2 = math.sin(ang + 1.35) + 0.24 * math.sin(2.0 * ang + 1.05)
        dx_bf2 = bf2_mask * bf2_r * (-bf2_du * 30.0 * FLAP_SCALE * flap2)
        dy_bf2 = bf2_mask * bf2_r * (-bf2_dv * 16.0 * FLAP_SCALE * flap2 - 6.0 * FLAP_SCALE * flap2)

        # 发丝夜风行波
        wave_h = np.sin(ang - 7.5 * u + 4.2 * v)
        wave_v = np.cos(ang - 5.2 * u + 6.5 * v)
        dx_hair = hair_mask * (3.6 * HAIR_WAVE_SCALE * wave_h)
        dy_hair = hair_mask * (2.2 * HAIR_WAVE_SCALE * wave_v)

        # 左侧樱花散景轻摆
        dx_bg = bg_left * (3.2 * HAIR_WAVE_SCALE * math.sin(ang + 0.7))
        dy_bg = bg_left * (1.8 * HAIR_WAVE_SCALE * math.cos(ang + 0.7))

        # 柔和镜头呼吸
        breath = 0.0052 * math.sin(ang)
        dx_cam = (u - 0.54) * W * breath
        dy_cam = (v - 0.40) * H * breath

        map_x = (x_grid + dx_bf1 + dx_bf2 + dx_hair + dx_bg + dx_cam).astype(np.float32)
        map_y = (y_grid + dy_bf1 + dy_bf2 + dy_hair + dy_bg + dy_cam).astype(np.float32)

        warped = cv2.remap(
            base_bgr,
            map_x,
            map_y,
            interpolation=cv2.INTER_LINEAR,
            borderMode=cv2.BORDER_REFLECT_101,
        )

        # --- Screen 滤色荧光叠加层 ---
        fx = np.zeros_like(warped)

        # 主蝴蝶核心强脉动光晕 + 羽翼辉光
        pulse1 = 0.5 + 0.5 * math.sin(ang - 0.35)
        add_glow_circle(
            fx, 0.404 * W, 0.654 * H,
            radius=46.0 + 22.0 * pulse1,
            color_bgr=np.array([0.82, 0.99, 0.64], dtype=np.float32),
            alpha=(0.18 + 0.22 * pulse1) * GLOW_SCALE * 0.85,
        )
        add_glow_circle(
            fx, 0.340 * W, 0.545 * H,
            radius=68.0 + 24.0 * pulse1,
            color_bgr=np.array([0.92, 0.96, 0.46], dtype=np.float32),
            alpha=(0.06 + 0.10 * pulse1) * GLOW_SCALE * 0.85,
        )
        add_star_glint(
            fx, 0.404 * W, 0.654 * H,
            radius=18.0 + 8.5 * pulse1,
            color_bgr=np.array([0.86, 1.00, 0.92], dtype=np.float32),
            alpha=(0.24 + 0.30 * pulse1) * GLOW_SCALE * 0.85,
        )

        # 发饰蝴蝶脉动光晕
        pulse2 = 0.5 + 0.5 * math.sin(ang + 1.1)
        add_glow_circle(
            fx, 0.876 * W, 0.240 * H,
            radius=40.0 + 18.0 * pulse2,
            color_bgr=np.array([0.84, 0.99, 0.72], dtype=np.float32),
            alpha=(0.16 + 0.20 * pulse2) * GLOW_SCALE * 0.85,
        )
        add_star_glint(
            fx, 0.876 * W, 0.240 * H,
            radius=15.0 + 6.5 * pulse2,
            color_bgr=np.array([0.90, 1.00, 0.94], dtype=np.float32),
            alpha=(0.22 + 0.26 * pulse2) * GLOW_SCALE * 0.85,
        )

        # 双眸宝石星芒闪烁
        eye_p = 0.5 + 0.5 * math.sin(ang + 2.2)
        add_star_glint(
            fx, 0.448 * W, 0.382 * H,
            radius=6.8 + 2.2 * eye_p,
            color_bgr=np.array([0.96, 0.99, 0.82], dtype=np.float32),
            alpha=0.18 + 0.24 * eye_p,
        )
        add_star_glint(
            fx, 0.632 * W, 0.408 * H,
            radius=7.6 + 2.5 * eye_p,
            color_bgr=np.array([0.96, 0.99, 0.82], dtype=np.float32),
            alpha=0.20 + 0.26 * eye_p,
        )

        # 96 颗萤火虫、流光与星芒
        for p in particles:
            if p["kind"] == "rise":
                life = (t + p["phase"]) % 1.0
                env = math.sin(math.pi * life) ** 1.25
                px = p["x0"] + p["dx"] * life + p["sway"] * math.sin(2.0 * math.pi * life + p["phase"] * 6.28)
                py = p["y0"] + p["dy"] * life
                a = p["alpha"] * env
            else:
                px = p["cx"] + p["rx"] * math.cos(ang + p["phase"])
                py = p["cy"] + p["ry"] * math.sin(ang + p["phase"])
                tw = 0.30 + 0.70 * (0.5 + 0.5 * math.sin(p["twinkle_freq"] * ang + p["phase"] * 2.0))
                a = p["alpha"] * tw

            if p["star"]:
                add_star_glint(fx, px, py, p["radius"], p["color"], a)
            else:
                add_glow_circle(fx, px, py, p["radius"], p["color"], a)

        fx_clamped = np.clip(fx, 0.0, 0.94)
        comp = 1.0 - (1.0 - warped) * (1.0 - fx_clamped)
        rgb8 = np.clip(comp[:, :, ::-1] * 255.0, 0, 255).astype(np.uint8)
        frames_pil.append(Image.fromarray(rgb8))

        if preview_path and fi in preview_idxs:
            preview_frames.append(cv2.resize(rgb8[:, :, ::-1], (720, 405), interpolation=cv2.INTER_AREA))

    if preview_path and len(preview_frames) == 4:
        top = np.hstack([preview_frames[0], preview_frames[1]])
        bot = np.hstack([preview_frames[2], preview_frames[3]])
        ok, buf = cv2.imencode(".jpg", np.vstack([top, bot]), [cv2.IMWRITE_JPEG_QUALITY, 90])
        if ok:
            buf.tofile(preview_path)

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    for q in (80, 74, 70, 66, 62, 58, 52):
        frames_pil[0].save(
            out_path,
            format="WEBP",
            save_all=True,
            append_images=frames_pil[1:],
            duration=FRAME_MS,
            loop=0,
            quality=q,
            method=4,
        )
        sz = os.path.getsize(out_path)
        print(f"Encoded WebP q={q}: {sz / (1024*1024):.2f} MiB ({sz} bytes)")
        if sz <= MAX_BYTES:
            print(f"SELECTED q={q} -> {out_path}")
            return sz
    return os.path.getsize(out_path)


if __name__ == "__main__":
    src = sys.argv[1] if len(sys.argv) > 1 else (DEFAULT_SRC if os.path.isfile(DEFAULT_SRC) else LIVE_PLUGIN_SRC)
    out = sys.argv[2] if len(sys.argv) > 2 else LIVE_PLUGIN_OUT
    preview = sys.argv[3] if len(sys.argv) > 3 else None
    generate_wallpaper(src, out, preview)
