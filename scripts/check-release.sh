#!/bin/bash
# 发布前检查：确保仓库里没有 WPS 运行库、字体、安装包等不可分发内容
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
bad=0

check() {
    local desc="$1" path="$2"
    if [ -e "$path" ]; then
        echo "✗ 不应发布: $desc -> $path"
        bad=1
    fi
}

check "WPS 运行库目录 cpp/lib" "$ROOT/cpp/lib"
check "备份目录 backup" "$ROOT/backup"
check "临时 HOME" "$ROOT/wpshome"
check "WPS 安装包" "$ROOT/wps-office.deb"

# 扫描不应出现的文件类型
while IFS= read -r f; do
    case "$f" in
        */sdk-include/*) continue ;;
    esac
    case "$f" in
        *.so|*.so.*|*.deb|*.rpm|*.ttf|*.ttc|*.otf)
            echo "✗ 不应发布: 二进制/字体 -> ${f#$ROOT/}"
            bad=1
            ;;
    esac
done < <(find "$ROOT" -path "$ROOT/backup" -prune -o -path "$ROOT/wpshome" -prune -o -type f -print)

# 必需文件
for f in LICENSE NOTICE LEGAL.md README.md; do
    [ -f "$ROOT/$f" ] || { echo "✗ 缺少 $f"; bad=1; }
done

if [ "$bad" = 0 ]; then
    echo "✓ 检查通过：未发现不可分发内容"
else
    echo ""
    echo "请先移除上述内容再发布。cpp/lib 可由使用者从本机 WPS 安装中获取。"
fi
exit $bad
