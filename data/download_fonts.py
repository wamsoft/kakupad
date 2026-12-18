#!/usr/bin/env python3
"""
kakupad が使う Noto フォント（編集画面・UI・プレビュー・ページ・絵文字）をダウンロードして data/ に配置する。

使い方:
    python3 data/download_fonts.py
"""

import io
import os
import sys
import zipfile
import urllib.request
import urllib.error

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DATA_DIR = SCRIPT_DIR

# (出力ファイル名, URL, zip内のパス or None(直接ダウンロード))
FONTS = [
    # 編集画面・UI（ゴシック）と文章のプレビュー・ページ（明朝）
    ("NotoSansJP-Regular.otf",
     "https://github.com/notofonts/noto-cjk/releases/download/Sans2.004/16_NotoSansJP.zip",
     "NotoSansJP-Regular.otf"),
    # Markdown の見出しの太字（無いと OS のフォントや擬似太字になり、OS ごとに見た目が変わる）
    ("NotoSansJP-Bold.otf",
     "https://github.com/notofonts/noto-cjk/releases/download/Sans2.004/16_NotoSansJP.zip",
     "NotoSansJP-Bold.otf"),
    ("NotoSerifJP-Regular.otf",
     "https://github.com/notofonts/noto-cjk/releases/download/Serif2.003/07_NotoSerifCJKjp.zip",
     "OTF/Japanese/NotoSerifCJKjp-Regular.otf"),
    ("NotoSerifJP-Bold.otf",
     "https://github.com/notofonts/noto-cjk/releases/download/Serif2.003/07_NotoSerifCJKjp.zip",
     "OTF/Japanese/NotoSerifCJKjp-Bold.otf"),
    # 欧文（ラテン・ギリシャ・キリル）
    ("NotoSans-Regular.ttf",
     "https://github.com/notofonts/latin-greek-cyrillic/releases/download/NotoSans-v2.015/NotoSans-v2.015.zip",
     "NotoSans/unhinted/ttf/NotoSans-Regular.ttf"),
    ("NotoSerif-Regular.ttf",
     "https://github.com/notofonts/latin-greek-cyrillic/releases/download/NotoSerif-v2.015/NotoSerif-v2.015.zip",
     "NotoSerif/unhinted/ttf/NotoSerif-Regular.ttf"),
    # 右から左の文字
    ("NotoSansArabic-Regular.ttf",
     "https://github.com/notofonts/arabic/releases/download/NotoSansArabic-v2.013/NotoSansArabic-v2.013.zip",
     "NotoSansArabic/unhinted/ttf/NotoSansArabic-Regular.ttf"),
    ("NotoSansHebrew-Regular.ttf",
     "https://github.com/notofonts/hebrew/releases/download/NotoSansHebrew-v3.001/NotoSansHebrew-v3.001.zip",
     "NotoSansHebrew/unhinted/ttf/NotoSansHebrew-Regular.ttf"),
    # カラー絵文字
    ("NotoColorEmoji.ttf",
     "https://github.com/googlefonts/noto-emoji/raw/v2026-09-24-unicode18_0/2D/fonts/NotoColorEmoji.ttf",
     None),
]


# フォントの使用許諾（配布物に同梱する。data/licenses/ に置く）
LICENSES = [
    ("NotoSansCJK-OFL.txt", "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/LICENSE"),
    ("NotoSerifCJK-OFL.txt", "https://raw.githubusercontent.com/notofonts/noto-cjk/main/Serif/LICENSE"),
    ("NotoLatinGreekCyrillic-OFL.txt", "https://raw.githubusercontent.com/notofonts/latin-greek-cyrillic/NotoSans-v2.015/OFL.txt"),
    ("NotoSansArabic-OFL.txt", "https://raw.githubusercontent.com/notofonts/arabic/NotoSansArabic-v2.013/OFL.txt"),
    ("NotoSansHebrew-OFL.txt", "https://raw.githubusercontent.com/notofonts/hebrew/NotoSansHebrew-v3.001/OFL.txt"),
    ("NotoEmoji-OFL.txt", "https://raw.githubusercontent.com/googlefonts/noto-emoji/v2026-09-24-unicode18_0/LICENSE"),
]

_DOWNLOAD_CACHE: dict = {}


def download_url(url: str) -> bytes:
    """URL からデータをダウンロードする（同じ zip は 1 回だけ）"""
    if url in _DOWNLOAD_CACHE:
        return _DOWNLOAD_CACHE[url]
    print(f"  Downloading: {url}")
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(req, timeout=120) as resp:
        data = resp.read()
    _DOWNLOAD_CACHE[url] = data
    return data


def extract_from_zip(data: bytes, inner_path: str) -> bytes:
    """zip データ内の指定パスのファイルを取得する"""
    with zipfile.ZipFile(io.BytesIO(data)) as zf:
        # 完全一致を試す
        names = zf.namelist()
        if inner_path in names:
            return zf.read(inner_path)
        # ファイル名のみで検索（zip内のディレクトリ構造が異なる場合）
        basename = os.path.basename(inner_path)
        candidates = [n for n in names if n.endswith("/" + basename) or n == basename]
        if candidates:
            # 最短パスを優先
            candidates.sort(key=len)
            print(f"  Found in zip: {candidates[0]}")
            return zf.read(candidates[0])
        raise FileNotFoundError(
            f"'{inner_path}' (or '{basename}') not found in zip. "
            f"Available: {[n for n in names if n.endswith('.ttf') or n.endswith('.otf')]}"
        )


def main():
    os.makedirs(DATA_DIR, exist_ok=True)

    success = 0
    failed = 0

    for out_name, url, zip_path in FONTS:
        out_file = os.path.join(DATA_DIR, out_name)
        if os.path.exists(out_file):
            size_mb = os.path.getsize(out_file) / (1024 * 1024)
            print(f"[SKIP] {out_name} (already exists, {size_mb:.1f} MB)")
            success += 1
            continue

        print(f"[GET]  {out_name}")
        try:
            data = download_url(url)
            if zip_path is not None:
                font_data = extract_from_zip(data, zip_path)
            else:
                font_data = data
            with open(out_file, "wb") as f:
                f.write(font_data)
            size_mb = len(font_data) / (1024 * 1024)
            print(f"  -> Saved {out_name} ({size_mb:.1f} MB)")
            success += 1
        except Exception as e:
            print(f"  ERROR: {e}", file=sys.stderr)
            failed += 1

    lic_dir = os.path.join(DATA_DIR, "licenses")
    os.makedirs(lic_dir, exist_ok=True)
    for out_name, url in LICENSES:
        out_file = os.path.join(lic_dir, out_name)
        if os.path.exists(out_file):
            print(f"[SKIP] licenses/{out_name}")
            success += 1
            continue
        print(f"[GET]  licenses/{out_name}")
        try:
            with open(out_file, "wb") as f:
                f.write(download_url(url))
            success += 1
        except Exception as e:
            print(f"  ERROR: {e}", file=sys.stderr)
            failed += 1

    print(f"\nDone: {success} succeeded, {failed} failed")
    return 1 if failed > 0 else 0


if __name__ == "__main__":
    sys.exit(main())
