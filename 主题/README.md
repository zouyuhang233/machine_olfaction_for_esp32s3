# Olfaction Clarity — Antigravity 双模式主题与动态壁纸包

一套专为 Google Antigravity 打造的 **iOS 级极简黑白灰 + Olfaction 翡翠青点缀** 双模式（Dark / Light）UI 主题插件，配套 **Wallpaper Engine 风格无缝循环动态 WebP 首页壁纸** 以及纯矢量微动效 SVG 备选壁纸，并附带完整可二次调参的 Python 特效生成脚本。

![动态壁纸四分位关键帧预览](preview/wallpaper_frames_preview.jpg)

---

## 目录结构

```text
主题/
├── README.md                                  # 本说明文档
├── preview/
│   └── wallpaper_frames_preview.jpg           # 动态壁纸 4 关键帧对比预览（t=0/25%/50%/75%）
├── scripts/
│   └── make_animated_wallpaper.py             # Wallpaper-Engine 风格动态 WebP 特效生成脚本
└── olfaction-clarity-theme/                   # 完整即拷即用的 Antigravity 主题插件包
    ├── plugin.json                            # 插件清单
    ├── themes/
    │   ├── olfaction-clarity-dark.json        # 深色主题（曜石中性灰 + 翡翠青）
    │   └── olfaction-clarity-light.json       # 浅色主题（瓷白极简 + 深翠玉）
    └── assets/
        ├── logo.svg                           # 插件矢量图标（128×128，深浅双底高对比）
        ├── home-wallpaper.webp                # 当前启用的强化版动态首页壁纸（1440×810, 56 帧, 3.71 MiB）
        ├── home-wallpaper.jpg                 # 原始高清静态底图（2000×1125）
        ├── home-dark.svg                      # 备选：纯矢量微动效深色首页壁纸（10 KB）
        └── home-light.svg                     # 备选：纯矢量微动效浅色首页壁纸（10 KB）
```

---

## 一、配色体系（全量通过 WCAG AA 对比度校验）

| 视觉层级 | 深色模式（Dark） | 浅色模式（Light） | 设计说明 |
| --- | --- | --- | --- |
| 主背景 `background` | `#0E1012` | `#FAFAFB` | 中性曜石黑 / iOS 级瓷白，长时间编码零色偏 |
| 侧边栏 `sidebar` | `#0A0B0D` | `#F3F5F7` | 克制的层级明暗差，突出主阅读区 |
| 卡片 / 输入框 `card` | `#15181C` | `#FFFFFF` | 轻抬升表面 + 极细玻璃描边 |
| 正文 `foreground` | `#EEF1F4`（16.8:1） | `#111418`（17.7:1） | 高锐度阅读体验 |
| 主强调色 `primary` | `#1EC98F`（按钮字 `#04150F`） | `#047857`（按钮字 `#FFFFFF`） | 呼应 Olfaction 视觉体系与壁纸青绿荧光蝶 |
| 链接 `link` | `#38D6A4` | `#047857` | 清晰易辨，避免高饱和刺眼 |
| 代码注释 `syntax.comment` | `#7B8691`（4.80:1） | `#68737E`（4.84:1） | 柔和不喧宾夺主，同时满足 AA 级可读性 |

> 聊天区（Chat）刻意保持纯色无壁纸叠加，确保大段代码、终端输出与思考过程始终保持最高清晰度；动态壁纸仅作用于 **Home 首页** 并通过系统原生渐变蒙版自然融入背景色。

---

## 二、动态壁纸特效说明（`home-wallpaper.webp`）

由 [make_animated_wallpaper.py](scripts/make_animated_wallpaper.py) 基于 OpenCV + NumPy + Pillow 逐帧合成：

- **规格**：`1440 × 810`（16:9）、`56 帧`、`72 ms/帧`（`4.03 秒` 首尾 100% 数学周期无缝循环）、WebP `q=74`、`3.71 MiB`（严格控制在 Antigravity `4 MiB` 上限内）。
- **四层动态效果**：
  1. **双蝶锚定振翅（`FLAP_SCALE = 1.85`）**：以指尖接触光核与右上发夹为旋转/收缩锚点，配合双谐波节律实现自然开合振翅，同时用遮罩保护手指与脸部不发生畸变。
  2. **夜风发丝与樱花微摆（`HAIR_WAVE_SCALE = 1.65`）**：左右及顶部飘逸发丝采用连续正弦行波轻拂，左侧背景樱花散景柔和摆动，眼眸与五官区域完全锁定保持锐利。
  3. **96 颗闭环流光萤火与星芒**：
     - 44 颗升腾萤火围绕主蝴蝶羽翼与尾光缓缓飘散；
     - 20 颗流光星尘环绕右上发饰蝴蝶；
     - 32 颗上空梦幻萤火与大号柔光散景球悬浮在 Home 顶部 100% 可视区。
  4. **Screen 滤色呼吸光晕（`GLOW_SCALE = 1.45`）**：两处蝴蝶光核同步呼吸脉动，双眸高光处点缀克制的四芒星芒闪烁。

---

## 三、安装与使用

### 1. 一键安装 / 覆盖到 Antigravity 插件目录（Windows PowerShell）

```powershell
$dst = "$env:USERPROFILE\.gemini\config\plugins\olfaction-clarity-theme"
New-Item -ItemType Directory -Force -Path $dst | Out-Null
Copy-Item -Path ".\主题\olfaction-clarity-theme\*" -Destination $dst -Recurse -Force
```

### 2. 在 Antigravity 中启用

1. 打开 **Plugins / Customizations** 中的 **Olfaction Clarity** 插件页，在 **Themes** 卡片点击 **Apply**（若新建目录后界面缓存尚未刷新，重启一次应用即可看到）。
2. 新建对话（**New chat**）回到首页即可看到动态壁纸效果。
3. 随时可在 **Settings > Appearance > Preset** 中切换明暗模式、换回 `Default` 或其他主题预设。

### 3. 切换备选纯矢量微动效 SVG 壁纸

若某台设备想追求极低内存占用，只需将 `themes/olfaction-clarity-dark.json` 和 `themes/olfaction-clarity-light.json` 中的 `wallpapers.home.src` 分别改回：
- 深色：`"assets/home-dark.svg"`
- 浅色：`"assets/home-light.svg"`

---

## 四、二次调参重新生成动态壁纸

安装依赖（`pillow`、`numpy`、`opencv-python`）后，直接编辑 [make_animated_wallpaper.py](scripts/make_animated_wallpaper.py) 顶部的倍率参数即可微调动效：

- `FLAP_SCALE`：蝴蝶振翅幅度（默认 `1.85`）
- `HAIR_WAVE_SCALE`：发丝与背景微风幅度（默认 `1.65`）
- `GLOW_SCALE`：核心荧光与星芒亮度（默认 `1.45`）
- `N_FRAMES` / `FRAME_MS`：总帧数与单帧时长（调大 `FRAME_MS` 更慢更舒缓，调小更轻快）

重新渲染并同步到仓库与已安装插件：

```powershell
python .\主题\scripts\make_animated_wallpaper.py .\主题\olfaction-clarity-theme\assets\home-wallpaper.jpg .\主题\olfaction-clarity-theme\assets\home-wallpaper.webp .\主题\preview\wallpaper_frames_preview.jpg
Copy-Item -Force .\主题\olfaction-clarity-theme\assets\home-wallpaper.webp "$env:USERPROFILE\.gemini\config\plugins\olfaction-clarity-theme\assets\home-wallpaper.webp"
```
