#!/bin/bash
# 给 WPS 打崩溃补丁，或回滚。
#
#   patch-qtfix.sh            打全部补丁（需 sudo）
#   patch-qtfix.sh --rollback 回滚
#   patch-qtfix.sh --check    查看状态
#
# 补丁内容：
#   libQt5GuiKso.so
#     1) QGuiApplicationPrivate::createEventDispatcher  (0x12113e)
#     2) QGuiApplicationPrivate::eventDispatcherReady   (0x12116e)
#     3) QGuiApplicationPrivate::init 的 platform_theme (0x11d468)
#     4) QGuiApplicationPrivate::init 的 themeHint 段 (0x11d4f1)
#     5) QSessionManager 构造的 platform_integration (0x11aef4)
#   libQt5WidgetsKso.so
#     6) QApplicationPrivate::init 的 platform_theme (0x199c4b)
#     7) QApplicationPrivate::desktopStyleKey 的 platform_theme (0x19bc80)
#     8) QApplicationPrivate::init 的 eventDispatcher (0x199c7a)
#   libQt5CoreKso.so
#     4) QCoreApplicationPrivate::init 的 eventDispatcher (0x25ff5e)
#
# 共同点：X 不可用时创建平台对象失败，代码未判空直接解引用。
# 补丁只在指针为空时改变行为，正常路径不变。
set -euo pipefail

WPS=${WPS_DIR:-/opt/kingsoft/wps-office/office6}
GUI="$WPS/libQt5GuiKso.so.5.12.12"
CORE="$WPS/libQt5CoreKso.so.5.12.12"
WIDGETS="$WPS/libQt5WidgetsKso.so.5.12.12"
MD5S="$WPS/cfgs/wpsupgrade/md5sums.txt"
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STORE=${XDG_DATA_HOME:-$HOME/.local/share}/wps2pdf/qtfix
ORIG_GUI="$STORE/orig/libQt5GuiKso.so.5.12.12"
ORIG_CORE="$STORE/orig/libQt5CoreKso.so.5.12.12"
ORIG_WIDGETS="$STORE/orig/libQt5WidgetsKso.so.5.12.12"

say() { printf '%s\n' "$*"; }
die() { printf '错误：%s\n' "$*" >&2; exit 1; }

is_patched() {
    [ "$(od -An -tx1 -j "$(($2))" -N1 "$1" 2>/dev/null | tr -d ' \n')" = "e9" ]
}

gui_level() {
    local n=0
    is_patched "$GUI" 0x12113e && n=1 || { echo 0; return; }
    is_patched "$GUI" 0x12116e && n=2 || { echo 1; return; }
    is_patched "$GUI" 0x11d468 || { echo 2; return; }
    is_patched "$GUI" 0x11d4f1 || { echo 3; return; }
    is_patched "$GUI" 0x11aef4 && echo 5 || echo 4
}

case "${1:-}" in
--check)
    lv=$(gui_level)
    say "GuiKso 补丁级别: $lv/5"
    if is_patched "$CORE" 0x25ff57; then say "CoreKso 补丁: 已打"; else say "CoreKso 补丁: 未打"; fi
    lw=0
    is_patched "$WIDGETS" 0x199c4b && lw=1
    is_patched "$WIDGETS" 0x19bc80 && lw=2
    is_patched "$WIDGETS" 0x199c7a && lw=3
    say "WidgetsKso 补丁级别: $lw/3"
    [ -f "$ORIG_GUI" ] && say "备份: $STORE/orig/" || say "备份: 无"
    exit 0 ;;
--rollback)
    [ -f "$ORIG_GUI" ] && [ -f "$ORIG_CORE" ] && [ -f "$ORIG_WIDGETS" ] || die "备份不完整，无法回滚"
    say "== 回滚"
    sudo cp "$ORIG_GUI" "$GUI"
    sudo cp "$ORIG_CORE" "$CORE"
    sudo cp "$ORIG_WIDGETS" "$WIDGETS"
    g=$(md5sum "$ORIG_GUI" | awk '{print $1}')
    c=$(md5sum "$ORIG_CORE" | awk '{print $1}')
    w=$(md5sum "$ORIG_WIDGETS" | awk '{print $1}')
    if [ -f "$MD5S" ]; then
        sudo sed -i "\\|office6/libQt5GuiKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$g |" "$MD5S"
        sudo sed -i "\\|office6/libQt5CoreKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$c |" "$MD5S"
        sudo sed -i "\\|office6/libQt5WidgetsKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$w |" "$MD5S"
    fi
    say "已回滚"
    exit 0 ;;
esac

command -v gcc >/dev/null 2>&1 || die "需要 gcc"
command -v sudo >/dev/null 2>&1 || die "需要 sudo"
[ -f "$GUI" ] && [ -f "$CORE" ] && [ -f "$WIDGETS" ] || die "未找到 WPS 库文件"

mkdir -p "$STORE/orig" "$STORE/build"

# 首次运行：保存原始库。若当前已打补丁则拒绝，避免把补丁后的库当成原始库。
if [ ! -f "$ORIG_GUI" ] || [ ! -f "$ORIG_CORE" ] || [ ! -f "$ORIG_WIDGETS" ]; then
    if is_patched "$GUI" 0x12113e || is_patched "$CORE" 0x25ff57 || is_patched "$WIDGETS" 0x199c4b; then
        die "系统库已含补丁但缺少原始备份，请先恢复原始库"
    fi
    say "== 保存原始库"
    cp "$GUI" "$ORIG_GUI"
    cp "$CORE" "$ORIG_CORE"
    cp "$WIDGETS" "$ORIG_WIDGETS"
fi

say "== 编译补丁工具"
for t in patch-qtfix patch-qtfix2 patch-qtfix3 patch-qtfix4 patch-qtfix5 patch-corekso patch-widgets patch-widgets2 patch-widgets3; do
    gcc -O2 -Wall -o "$STORE/build/$t" "$ROOT/tools/$t.c"
done

say "== 生成 GuiKso 补丁"
g="$ORIG_GUI"
for t in patch-qtfix patch-qtfix2 patch-qtfix3 patch-qtfix4 patch-qtfix5; do
    "$STORE/build/$t" "$g" "$STORE/build/gui-$t.so"
    g="$STORE/build/gui-$t.so"
done
is_patched "$g" 0x12113e && is_patched "$g" 0x12116e && \
    is_patched "$g" 0x11d468 && is_patched "$g" 0x11d4f1 && is_patched "$g" 0x11aef4 \
    || die "GuiKso 补丁生成校验失败"

say "== 生成 CoreKso 补丁"
"$STORE/build/patch-corekso" "$ORIG_CORE" "$STORE/build/core.so"
is_patched "$STORE/build/core.so" 0x25ff57 || die "CoreKso 补丁生成校验失败"

say "== 生成 WidgetsKso 补丁"
w="$ORIG_WIDGETS"
for t in patch-widgets patch-widgets2 patch-widgets3; do
    "$STORE/build/$t" "$w" "$STORE/build/w-$t.so"
    w="$STORE/build/w-$t.so"
done
is_patched "$w" 0x199c4b && is_patched "$w" 0x19bc80 && is_patched "$w" 0x199c7a \
    || die "WidgetsKso 补丁生成校验失败"

say "== 安装"
sudo cp "$g" "$GUI"
sudo cp "$STORE/build/core.so" "$CORE"
sudo cp "$w" "$WIDGETS"

gm=$(md5sum "$GUI" | awk '{print $1}')
cm=$(md5sum "$CORE" | awk '{print $1}')
wm=$(md5sum "$WIDGETS" | awk '{print $1}')
if [ -f "$MD5S" ]; then
    sudo sed -i "\\|office6/libQt5GuiKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$gm |" "$MD5S"
    sudo sed -i "\\|office6/libQt5CoreKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$cm |" "$MD5S"
    sudo sed -i "\\|office6/libQt5WidgetsKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$wm |" "$MD5S"
    say "== 已同步 WPS 校验文件"
fi

say "完成。GuiKso=$gm CoreKso=$cm WidgetsKso=$wm"
say "回滚：$0 --rollback"
