#!/bin/bash
# 给 WPS 的 libQt5GuiKso 打崩溃补丁，或回滚。
#
#   patch-qtfix.sh            打补丁（需 sudo）
#   patch-qtfix.sh --rollback 回滚
#   patch-qtfix.sh --check    只检查状态
#
# 背景：transerr 在 X 连接失败时，QSyntaxHighlighter/QGuiApplicationPrivate
# 的 createEventDispatcher 会在 platform_integration == NULL 时解引用空指针。
# 补丁让该函数在此情况下返回 NULL 而不是崩溃，正常路径行为不变。
set -euo pipefail

WPS=${WPS_DIR:-/opt/kingsoft/wps-office/office6}
LIB="$WPS/libQt5GuiKso.so.5.12.12"
MD5S="$WPS/cfgs/wpsupgrade/md5sums.txt"
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STORE=${XDG_DATA_HOME:-$HOME/.local/share}/wps2pdf/qtfix
ORIG="$STORE/orig/libQt5GuiKso.so.5.12.12"
PATCHED="$STORE/libQt5GuiKso.so.5.12.12"
TOOL="$STORE/patch-qtfix"

say() { printf '%s\n' "$*"; }
die() { printf '错误：%s\n' "$*" >&2; exit 1; }

[ -f "$LIB" ] || die "未找到 $LIB"

is_patched() { [ "$(od -An -tx1 -j $((0x12113e)) -N1 "$1" 2>/dev/null | tr -d ' \n')" = "e9" ]; }

case "${1:-}" in
--check)
    if is_patched "$LIB"; then say "已打补丁"; else say "未打补丁"; fi
    if [ -f "$ORIG" ]; then say "备份: $ORIG"; else say "备份: 无"; fi
    exit 0 ;;
--rollback)
    [ -f "$ORIG" ] || die "没有备份，无法回滚"
    say "== 回滚 $LIB"
    sudo cp "$ORIG" "$LIB"
    old=$(md5sum "$ORIG" | awk '{print $1}')
    if [ -f "$MD5S" ] && grep -q "libQt5GuiKso.so.5.12.12" "$MD5S"; then
        sudo sed -i "\\|opt/kingsoft/wps-office/office6/libQt5GuiKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$old |" "$MD5S"
    fi
    say "已回滚，md5=$(md5sum "$LIB" | awk '{print $1}')"
    exit 0 ;;
esac

command -v gcc >/dev/null 2>&1 || die "需要 gcc"
command -v sudo >/dev/null 2>&1 || die "需要 sudo"

if is_patched "$LIB"; then
    say "该库已打过补丁，无需重复操作（回滚用 --rollback）"
    exit 0
fi

mkdir -p "$STORE/orig"

# 首次运行时保存原始库作为回滚来源
if [ ! -f "$ORIG" ]; then
    say "== 保存原始库"
    cp "$LIB" "$ORIG"
fi

say "== 编译补丁工具"
gcc -O2 -Wall -o "$TOOL" "$ROOT/tools/patch-qtfix.c"

say "== 生成补丁"
"$TOOL" "$ORIG" "$PATCHED"

is_patched "$PATCHED" || die "补丁生成后校验失败"

say "== 安装到 $LIB"
sudo cp "$PATCHED" "$LIB"

new=$(md5sum "$LIB" | awk '{print $1}')
if [ -f "$MD5S" ]; then
    sudo sed -i "\\|opt/kingsoft/wps-office/office6/libQt5GuiKso.so.5.12.12$|s|^[0-9a-f]\{32\} |$new |" "$MD5S"
    say "== 已同步 WPS 校验文件"
fi

say "完成。md5=$new"
say "回滚：$0 --rollback"
