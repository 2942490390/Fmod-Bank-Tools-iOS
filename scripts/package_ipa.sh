#!/usr/bin/env bash
# ============================================================================
# Fmod Bank Tools iOS —— 打包 IPA（xcodebuild archive + exportArchive）
#
# 用法：
#   ./scripts/package_ipa.sh --team <TEAM_ID> [选项]
#
# 选项：
#   --team <TEAM_ID>       Apple Developer Team ID（必填，或环境变量 DEVELOPMENT_TEAM）
#   --method <m>           导出方式：development（默认）/ ad-hoc / app-store-connect / enterprise
#                          （Xcode 15.0–15.2 用 app-store 代替 app-store-connect）
#   --config <cfg>         Release（默认）| Debug
#   --build-dir <dir>      CMake 构建目录（默认 <repo>/build-ios）
#   --out-dir <dir>        IPA 输出目录（默认 <repo>/dist）
#   --skip-archive         复用已有 .xcarchive，只做导出
#   -h, --help             显示帮助
#
# 前置：先执行 ./scripts/build_ios.sh --team <TEAM_ID> 生成 Xcode 工程。
# 产物：<out-dir>/FmodBankTools-<version>.ipa
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

TEAM="${DEVELOPMENT_TEAM:-}"
METHOD="development"
CONFIG="Release"
BUILD_DIR="${BUILD_DIR:-${ROOT}/build-ios}"
DERIVED_DATA="${DERIVED_DATA:-${BUILD_DIR}/DerivedData}"
OUT_DIR="${ROOT}/dist"
SKIP_ARCHIVE=0
VERSION="0.0.1"
SCHEME="FmodBankTools"

usage() {
    sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --team)         TEAM="$2"; shift 2 ;;
        --method)       METHOD="$2"; shift 2 ;;
        --config)       CONFIG="$2"; shift 2 ;;
        --build-dir)    BUILD_DIR="$2"; shift 2 ;;
        --out-dir)      OUT_DIR="$2"; shift 2 ;;
        --skip-archive) SKIP_ARCHIVE=1; shift ;;
        -h|--help)      usage; exit 0 ;;
        *) echo "未知参数：$1（用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "错误：Xcode 打包必须在 macOS 上进行（当前系统：$(uname -s)）。Linux 请使用 scripts/package_ipa_linux.sh。" >&2
    exit 1
fi
command -v xcodebuild >/dev/null 2>&1 || { echo "错误：未找到 xcodebuild" >&2; exit 1; }
if [[ -z "${TEAM}" ]]; then
    echo "错误：缺少 --team <TEAM_ID>（Apple Developer Team ID，10 位）。" >&2
    exit 1
fi

PROJECT="${BUILD_DIR}/FmodBankTools.xcodeproj"
if [[ ! -d "${PROJECT}" ]]; then
    echo "错误：找不到 ${PROJECT}。请先执行：" >&2
    echo "  ./scripts/build_ios.sh --team ${TEAM}" >&2
    exit 1
fi

ARCHIVE_PATH="${BUILD_DIR}/FmodBankTools.xcarchive"
EXPORT_DIR="${BUILD_DIR}/export"
EXPORT_PLIST="${BUILD_DIR}/ExportOptions.plist"
mkdir -p "${BUILD_DIR}" "${OUT_DIR}"

if [[ "${SKIP_ARCHIVE}" == "0" ]]; then
    echo "==> Archive（${CONFIG}）"
    rm -rf "${ARCHIVE_PATH}" "${EXPORT_DIR}"
    xcodebuild archive \
        -project "${PROJECT}" \
        -scheme "${SCHEME}" \
        -configuration "${CONFIG}" \
        -destination "generic/platform=iOS" \
        -archivePath "${ARCHIVE_PATH}" \
        -derivedDataPath "${DERIVED_DATA}" \
        -allowProvisioningUpdates \
        DEVELOPMENT_TEAM="${TEAM}"
else
    if [[ ! -d "${ARCHIVE_PATH}" ]]; then
        echo "错误：--skip-archive 但不存在 ${ARCHIVE_PATH}" >&2
        exit 1
    fi
fi

# Xcode 15.3 及以上使用 app-store-connect，较早版本使用 app-store
if [[ "${METHOD}" == "app-store" || "${METHOD}" == "app-store-connect" ]]; then
    XCODE_VER="$(xcodebuild -version | awk '/Xcode/ {print $2}')"
    MAJOR="${XCODE_VER%%.*}"
    MINOR_TMP="${XCODE_VER#*.}"; MINOR="${MINOR_TMP%%.*}"
    if (( MAJOR > 15 || (MAJOR == 15 && MINOR >= 3) )); then
        METHOD="app-store-connect"
    else
        METHOD="app-store"
    fi
fi

cat > "${EXPORT_PLIST}" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>method</key>
    <string>${METHOD}</string>
    <key>teamID</key>
    <string>${TEAM}</string>
    <key>signingStyle</key>
    <string>automatic</string>
    <key>stripSwiftSymbols</key>
    <true/>
    <key>destination</key>
    <string>export</string>
</dict>
</plist>
EOF

echo "==> 导出 IPA（method=${METHOD}）"
mkdir -p "${EXPORT_DIR}"
xcodebuild -exportArchive \
    -archivePath "${ARCHIVE_PATH}" \
    -exportPath "${EXPORT_DIR}" \
    -exportOptionsPlist "${EXPORT_PLIST}" \
    -allowProvisioningUpdates

EXPORTED_IPA="$(find "${EXPORT_DIR}" -maxdepth 1 -name '*.ipa' | head -1)"
if [[ -z "${EXPORTED_IPA}" ]]; then
    echo "错误：exportArchive 未生成 .ipa，请检查签名/描述文件（可用 Xcode 打开 ${PROJECT} 查看具体报错）。" >&2
    exit 1
fi

FINAL_IPA="${OUT_DIR}/FmodBankTools-${VERSION}.ipa"
cp "${EXPORTED_IPA}" "${FINAL_IPA}"

# 轻量自检：确认 Payload 内确实有 .app 与可执行文件
if ! unzip -l "${FINAL_IPA}" | grep -q "Payload/FmodBankTools.app/FmodBankTools"; then
    echo "错误：${FINAL_IPA} 内容异常（缺少 Payload/FmodBankTools.app/FmodBankTools）。" >&2
    exit 1
fi

echo ""
echo "打包完成："
echo "  IPA   : ${FINAL_IPA}"
echo "  Archive: ${ARCHIVE_PATH}"
echo ""
echo "安装方式（任选其一）："
echo "  1) Xcode → Window → Devices and Simulators → 选择设备 → 把 IPA 拖到 Installed Apps"
echo "  2) xcrun devicectl device install app --device <UDID> \"${ARCHIVE_PATH}/Products/Applications/FmodBankTools.app\""
echo "  3) 已安装 ios-deploy 时：ios-deploy --bundle \"${ARCHIVE_PATH}/Products/Applications/FmodBankTools.app\""
echo "  查看设备 UDID：xcrun devicectl list devices"
