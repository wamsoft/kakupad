#!/bin/sh
# Linux の配布物を Debian 11 / glibc 2.31 のコンテナで作る（README の「Linux の配布物と glibc」）。
#
#   準備: make deb-image      （packaging/linux/Dockerfile から kakupad-build を作る）
#   使う: make deb            （成果物は dist-sniper/）
#
# 引数はそのまま tools/package.py に渡す（例: --version 0.1.0）。
#
# 環境変数:
#   KAKUPAD_BUILD_IMAGE  使うイメージ（既定 kakupad-build）
#   KAKUPAD_DEB_OUT      出力先（既定 dist-sniper。CI は dist）
#   KAKUPAD_CACHE_DIR    vcpkg のバイナリキャッシュを置くホスト側のフォルダ。
#                       指定が無ければ named volume を使う（CI は actions/cache で持ち回るので指定する）
#   KAKUPAD_BUILD_DIR    cmake のビルドツリーを置くホスト側のフォルダ。
#                       指定が無ければ named volume（bind mount の遅い I/O を避ける）
#
# ソースはホストと同じ絶対パスでマウントする（生成物のパスがそのまま通る）。
set -e

SRC=$(cd "$(dirname "$0")/../.." && pwd)
IMAGE=${KAKUPAD_BUILD_IMAGE:-kakupad-build}
OUT=${KAKUPAD_DEB_OUT:-dist-sniper}
UID_GID="$(id -u):$(id -g)"

if [ -n "$KAKUPAD_BUILD_DIR" ]; then
    mkdir -p "$KAKUPAD_BUILD_DIR"
    BUILD_MOUNT="$KAKUPAD_BUILD_DIR"
else
    BUILD_MOUNT=kakupad-sniper-build
    docker volume create "$BUILD_MOUNT" >/dev/null
fi

if [ -n "$KAKUPAD_CACHE_DIR" ]; then
    mkdir -p "$KAKUPAD_CACHE_DIR"
    CACHE_MOUNT="$KAKUPAD_CACHE_DIR"
else
    CACHE_MOUNT=kakupad-sniper-cache
    docker volume create "$CACHE_MOUNT" >/dev/null
fi

docker run --rm \
    -v "$SRC:$SRC" \
    -v "$BUILD_MOUNT:$SRC/build/x64-linux" \
    -v "$CACHE_MOUNT:/cache" \
    -e VCPKG_DEFAULT_BINARY_CACHE=/cache/vcpkg-bincache \
    -w "$SRC" \
    "$IMAGE" bash -lc "
        set -e
        mkdir -p /cache/vcpkg-bincache
        cmake --preset x64-linux
        cmake --build build/x64-linux --config Release -j\"\$(nproc)\"
        python3 tools/package.py build/x64-linux --out '$OUT' $*
        # コンテナは root で動くので、ホスト側に出たものの所有者を戻す
        chown -R $UID_GID '$OUT' /cache
    "

echo "できたもの: $SRC/$OUT"
