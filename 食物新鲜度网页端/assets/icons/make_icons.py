"""从 logo.png 生成 PWA / iOS 图标。

logo.png 是透明底的边牧插画；这里把狗居中放到浅色底上，
保证 iOS、Android 自适应图标和 favicon 都有足够留白。
"""

from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent
SRC = OUT / "logo.png"
BG = (247, 247, 250, 255)


def trimmed(image: Image.Image) -> Image.Image:
    box = image.getbbox()
    return image.crop(box) if box else image


def compose(size: int, padding_ratio: float) -> Image.Image:
    dog = trimmed(Image.open(SRC).convert("RGBA"))
    canvas = Image.new("RGBA", (size, size), BG)
    pad = int(size * padding_ratio)
    area = size - pad * 2
    scale = min(area / dog.width, area / dog.height)
    dog = dog.resize(
        (max(1, round(dog.width * scale)), max(1, round(dog.height * scale))),
        Image.LANCZOS,
    )
    x = (size - dog.width) // 2
    y = (size - dog.height) // 2
    canvas.alpha_composite(dog, (x, y))
    return canvas.convert("RGB")


def main():
    compose(192, 0.13).save(OUT / "icon-192.png")
    compose(512, 0.13).save(OUT / "icon-512.png")
    compose(180, 0.13).save(OUT / "apple-touch-icon.png")
    compose(32, 0.04).save(OUT / "favicon-32.png")
    compose(512, 0.24).save(OUT / "maskable-512.png")
    print("icons updated")


if __name__ == "__main__":
    main()
