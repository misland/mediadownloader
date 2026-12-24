#!/usr/bin/env bash
# Linux 构建脚本。
#
# 依赖（Ubuntu/Debian 示例）：
#   sudo apt install build-essential cmake pkg-config libgtk-3-dev \
#        libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libwxgtk3.2-dev
# 找不到系统 wxWidgets 时会按 MD_FETCH_WXWIDGETS=ON 现场下载并静态编译 wxWidgets 3.2.8。
#
# 用法：
#   scripts/build_linux.sh              # Release 构建 + 跑测试
#   scripts/build_linux.sh --package    # 额外用 CPack 打出 dist/MediaDownloader-*-Linux-*.tar.gz
#   scripts/build_linux.sh --debug      # Debug 构建
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${MD_BUILD_DIR:-$root/build}"
configuration="Release"
package=0

for arg in "$@"; do
    case "$arg" in
        --package) package=1 ;;
        --debug) configuration="Debug" ;;
        -h|--help) sed -n '2,20p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "未知参数：$arg" >&2; exit 2 ;;
    esac
done

cmake -S "$root" -B "$build" \
    -DCMAKE_BUILD_TYPE="$configuration" \
    -DMD_FETCH_WXWIDGETS="${MD_FETCH_WXWIDGETS:-ON}" \
    -DMD_BUILD_TESTS=ON
cmake --build "$build" --parallel
ctest --test-dir "$build" --output-on-failure

if [[ $package -eq 1 ]]; then
    cpack --config "$build/CPackConfig.cmake" -B "$root/dist"
fi
