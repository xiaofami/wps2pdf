#!/bin/bash
# wps2pdf 便携包安装脚本
# 用法: ./install.sh [--prefix ~/.local]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")" && pwd)
PREFIX="$HOME/.local"
for a in "$@"; do
    case "$a" in
        --prefix) PREFIX="${2:-$PREFIX}"; shift 2 ;;
        --prefix=*) PREFIX="${a#--prefix=}" ;;
    esac
done

echo "== 检查 WPS"
WPS=/opt/kingsoft/wps-office/office6
[ -d "$WPS" ] || { echo "错误：未找到 WPS Office（$WPS）"; exit 1; }
[ -x "$WPS/wps" ] || { echo "错误：缺少 $WPS/wps"; exit 1; }

echo "== 检查依赖"
miss=0
for t in g++ pkg-config unzip fc-match xvfb-run gs pdfunite pdfseparate pdfinfo; do
    command -v "$t" >/dev/null 2>&1 || { echo "  缺少 $t"; miss=1; }
done
if [ "$miss" = 1 ]; then
    cat <<'EOF'
请安装缺失依赖：
  sudo apt install build-essential pkg-config unzip fontconfig xvfb \
                   poppler-utils ghostscript qtbase5-dev
EOF
    exit 1
fi
pkg-config --exists Qt5Core || { echo "缺少 qtbase5-dev"; exit 1; }

echo "== 准备 WPS SDK（头文件 + 运行库）"
"$ROOT/scripts/setup-sdk.sh"

echo "== 编译 C++ 工具"
mkdir -p "$PREFIX/bin" "$PREFIX/libexec/wps2pdf"
cd "$ROOT/cpp"
CFLAGS="$(pkg-config --cflags Qt5Core)"
LIBS="$(pkg-config --libs Qt5Core)"
COMMON=(-std=c++14 -fPIC -I sdk-include -I sdk-include/common $CFLAGS)

g++ "${COMMON[@]}" wpsfont.cpp -o "$PREFIX/libexec/wps2pdf/wpsfont"
g++ "${COMMON[@]}" wps2pdf_cpp_batch.cpp -o "$PREFIX/bin/wps2pdf-cpp" \
    -L lib -lrpcwpsapi_wpsqt -L "$WPS" -l:libQt5CoreKso.so.5 \
    -Wl,--allow-shlib-undefined $LIBS
g++ "${COMMON[@]}" et_batch.cpp -o "$PREFIX/libexec/wps2pdf/wps2pdf-et" \
    -L lib -lrpcetapi_wpsqt -L "$WPS" -l:libQt5CoreKso.so.5 \
    -Wl,--allow-shlib-undefined $LIBS
g++ "${COMMON[@]}" ppt_batch.cpp -o "$PREFIX/libexec/wps2pdf/wps2pdf-ppt" \
    -L lib -lrpcwppapi_wpsqt -L "$WPS" -l:libQt5CoreKso.so.5 \
    -Wl,--allow-shlib-undefined $LIBS

echo "== 安装调度脚本"
install -m 755 "$ROOT/wps2pdf" "$PREFIX/bin/wps2pdf"

echo "== 安装文档"
mkdir -p "$PREFIX/share/wps2pdf/cpp"
cp -r "$ROOT/cpp/sdk-include" "$PREFIX/share/wps2pdf/cpp/" 2>/dev/null || true
cp -r "$ROOT/cpp/lib" "$PREFIX/share/wps2pdf/cpp/" 2>/dev/null || true
cp "$ROOT/cpp"/*.cpp "$PREFIX/share/wps2pdf/cpp/" 2>/dev/null || true
cp "$ROOT/README.md" "$ROOT/DEPLOY.md" \
   "$PREFIX/share/wps2pdf/" 2>/dev/null || true

echo "== 配置"
mkdir -p "$HOME/.config/wps2pdf"
if [ ! -f "$HOME/.config/wps2pdf/config" ]; then
    cat > "$HOME/.config/wps2pdf/config" <<'CFG'
WPS2PDF_JOBS=1
WPS2PDF_FONT_FIX=auto
WPS2PDF_RETRY=1
WPS2PDF_USE_XVFB=1
CFG
fi
mkdir -p "$HOME/.local/share/wps2pdf"

echo ""
echo "安装完成。命令：$PREFIX/bin/wps2pdf"
case ":$PATH:" in
    *":$PREFIX/bin:"*) echo "PATH 已包含 $PREFIX/bin" ;;
    *) echo "请把 $PREFIX/bin 加入 PATH" ;;
esac
