#!/bin/bash
# 获取 WPS RPC SDK（头文件 + 运行库），不随项目分发。
# 头文件必须下载；运行库优先用系统 WPS 12.1，否则从下载包中取。
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
WPS=/opt/kingsoft/wps-office/office6
INC="$ROOT/cpp/sdk-include"
LIB="$ROOT/cpp/lib"
LIBS="librpcwpsapi_wpsqt.so librpcetapi_wpsqt.so librpcwppapi_wpsqt.so"
TARBALL_URL="https://codeload.github.com/timxx/wpsrpc-sdk/tar.gz/refs/heads/main"
CACHE="${XDG_CACHE_HOME:-$HOME/.cache}/wps2pdf"

need_inc=0
[ -d "$INC" ] && [ -n "$(ls -A "$INC" 2>/dev/null)" ] || need_inc=1

need_lib=0
for l in $LIBS; do
    [ -f "$LIB/$l" ] || need_lib=1
done

if [ "$need_inc" = 0 ] && [ "$need_lib" = 0 ]; then
    echo "== SDK 已就绪"
    exit 0
fi

mkdir -p "$LIB"

# 运行库：系统 WPS 是 12.1 系列时直接复制
ver=""
if command -v dpkg-query >/dev/null 2>&1; then
    ver=$(dpkg-query -W -f='${Version}' wps-office 2>/dev/null || true)
fi
if [ "$need_lib" = 1 ] && [ "${ver#12.1.}" != "$ver" ]; then
    ok=1
    for l in $LIBS; do [ -f "$WPS/$l" ] || ok=0; done
    if [ "$ok" = 1 ]; then
        echo "== 从系统 WPS 复制运行库（${ver}）"
        for l in $LIBS; do cp "$WPS/$l" "$LIB/"; done
        need_lib=0
    fi
fi

if [ "$need_inc" = 1 ] || [ "$need_lib" = 1 ]; then
    mkdir -p "$CACHE"
    tarball="$CACHE/wpsrpc-sdk.tar.gz"
    if [ ! -s "$tarball" ]; then
        echo "== 下载 WPS SDK 包（头文件 + 12.1 运行库）"
        echo "   $TARBALL_URL"
        curl -fSL -o "$tarball.part" "$TARBALL_URL"
        mv "$tarball.part" "$tarball"
    fi
    tmp=$(mktemp -d -t wps2pdf-sdk.XXXXXX)
    tar xzf "$tarball" -C "$tmp"
    src=$(find "$tmp" -maxdepth 1 -type d -name 'wpsrpc-sdk-*' | head -1)
    if [ -z "$src" ]; then
        echo "SDK 包结构异常" >&2
        rm -rf "$tmp"
        exit 1
    fi
    if [ "$need_inc" = 1 ]; then
        echo "== 安装 SDK 头文件"
        rm -rf "$INC"
        cp -r "$src/include" "$INC"
    fi
    if [ "$need_lib" = 1 ]; then
        echo "== 安装 12.1 运行库"
        cp "$src/lib/x86_64/"*.so "$LIB/"
    fi
    rm -rf "$tmp"
fi

# 版权头检查
if ! head -3 "$INC/common/wpsrpcsdk.h" 2>/dev/null | grep -q 'Kingsoft'; then
    echo "警告：头文件缺少 Kingsoft 版权头，请检查来源" >&2
fi

echo "== SDK 准备完成"
