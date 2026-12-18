#!/usr/bin/env python3
"""
アイコン（packaging/icon/kakupad.svg）から各 OS 用の画像を作る。作ったものはリポジトリに入れる（ビルドには Inkscape も Pillow も要らない）。

    python tools/make_icons.py

  packaging/icon/kakupad.ico   Windows（実行ファイルの資源・インストーラ）。16〜256 の 7 サイズ
  packaging/icon/kakupad.icns  macOS（kakupad.app/Contents/Resources）
  packaging/icon/kakupad.png   Linux（.desktop・窓のアイコン）。256x256

小さいサイズも縮小ではなく SVG からそのサイズで描く（Inkscape）。ico / icns への詰め込みは Pillow。
"""
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICON = os.path.join(ROOT, "packaging", "icon")
SVG = os.path.join(ICON, "kakupad.svg")


def render(size, out):
    inkscape = shutil.which("inkscape")
    if not inkscape:
        sys.exit("make_icons: inkscape が見つからない")
    subprocess.run([inkscape, SVG, "--export-type=png", f"--export-filename={out}", "-w", str(size), "-h", str(size)],
                   check=True, capture_output=True)
    return Image.open(out).convert("RGBA")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        imgs = {s: render(s, os.path.join(tmp, f"{s}.png")) for s in (16, 24, 32, 48, 64, 128, 256, 512, 1024)}
        ico = [imgs[s] for s in (16, 24, 32, 48, 64, 128, 256)]
        ico[-1].save(os.path.join(ICON, "kakupad.ico"), format="ICO", sizes=[(i.width, i.height) for i in ico],
                     append_images=ico[:-1])
        imgs[1024].save(os.path.join(ICON, "kakupad.icns"), format="ICNS",
                        append_images=[imgs[s] for s in (16, 32, 64, 128, 256, 512)])
        imgs[256].save(os.path.join(ICON, "kakupad.png"), optimize=True)
    for n in ("kakupad.ico", "kakupad.icns", "kakupad.png"):
        print(f"make_icons: {n} {os.path.getsize(os.path.join(ICON, n)):,} bytes")


if __name__ == "__main__":
    main()
