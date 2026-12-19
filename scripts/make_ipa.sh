#!/usr/bin/env bash
# ============================================================================
# Fmod Bank Tools iOS —— 一键产出 IPA（build_ios.sh + package_ipa.sh）
#
# 用法（必须在 macOS + Xcode 15+ 上执行）：
#   ./scripts/make_ipa.sh <TEAM_ID> <FMOD_SDK_DIR> [选项]
#
# 示例：
#   ./scripts/make_ipa.sh ABCDE12345 ~/Downloads/fmod-ios-2.01.09
#   ./scripts/make_ipa.sh ABCDE12345 ~/Downloads/fmod-ios-2.01.09 --method ad-hoc
#
# 选项：
#   --qt-root <dir>    Qt 安装根目录（默认自动探测 ~/Qt/6.x）
#   --method <m>       导出方式：development（默认）/ ad-hoc / app-store-connect / enterprise
#   --bundle-id <id>   Bundle Identifier（默认 com.wouldymods.fmodbanktools）
#   --clean            重新生成 Xcode 工程
#   -h, --help         显示帮助
#
# 前置条件（缺一不可，脚本会逐项检查并报错）：
#   1. macOS 14+ 与 Xcode 15+（xcodebuild 可用，且已登录 Apple 账号 / 装有签名证书）
#   2. Qt 6.5+ 的 iOS 与 macOS 组件（<QtRoot>/ios/bin/qt-cmake）
#   3. FMOD Engine iOS SDK 2.01.09，含 libfmod_iphoneos.a（FSBank 缺失时自动启用内置兼容层）
#   4. CMake（brew install cmake）
#
# 产物：<repo>/dist/FmodBankTools-0.0.1.ipa
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

usage() {
    sed -n '2,27p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

if [[ $# -lt 1 || "$1" == "-h" || "$1" == "--help" ]]; then
    usage; exit 0
fi

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "错误：产出 IPA 必须在 macOS 上进行（当前系统：$(uname -s)）。" >&2
    echo "Linux 交叉编译请使用 scripts/build_ios_linux.sh + scripts/package_ipa_linux.sh。" >&2
    exit 1
fi

TEAM="$1"; shift
FMOD_SDK="$1"; shift

if [[ -z "${TEAM}" || -z "${FMOD_SDK}" ]]; then
    echo "错误：用法 ./scripts/make_ipa.sh <TEAM_ID> <FMOD_SDK_DIR> [选项]" >&2
    exit 2
fi

QT_ROOT_ARG=()
BUNDLE_ARGS=()
PACKAGE_ARGS=(--team "${TEAM}")
EXTRA_BUILD=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --qt-root)     QT_ROOT_ARG=(--qt-root "$2"); shift 2 ;;
        --method)      PACKAGE_ARGS=(--team "${TEAM}" --method "$2"); shift 2 ;;
        --bundle-id)   BUNDLE_ARGS=(--bundle-id "$2"); shift 2 ;;
        --clean)       EXTRA_BUILD=(--clean); shift ;;
        -h|--help)     usage; exit 0 ;;
        *) echo "未知参数：$1（用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

echo "==> [1/3] 构建 App"
"${SCRIPT_DIR}/build_ios.sh" \
    --team "${TEAM}" \
    --fmod-sdk "${FMOD_SDK}" \
    "${QT_ROOT_ARG[@]}" "${BUNDLE_ARGS[@]}" "${EXTRA_BUILD[@]}"

echo "==> [2/3] 归档并导出 IPA"
"${SCRIPT_DIR}/package_ipa.sh" "${PACKAGE_ARGS[@]}"

echo "==> [3/3] 校验 IPA"
IPA="${SCRIPT_DIR}/../dist/FmodBankTools-0.0.1.ipa"
unzip -l "${IPA}" | grep -q "Payload/FmodBankTools.app/FmodBankTools" \
    || { echo "错误：IPA 校验失败（缺少可执行文件）" >&2; exit 1; }
echo "完成：${IPA}"
