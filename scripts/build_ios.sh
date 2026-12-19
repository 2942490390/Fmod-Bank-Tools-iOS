#!/usr/bin/env bash
# ============================================================================
# Fmod Bank Tools iOS —— 构建脚本（macOS + Xcode + Qt for iOS + FMOD iOS SDK）
#
# 用法：
#   ./scripts/build_ios.sh [选项]
#
# 选项：
#   --simulator            构建 iOS 模拟器版本（默认：真机 arm64）
#   --debug                Debug 配置（默认：Release）
#   --configure-only       只生成 Xcode 工程，不执行 xcodebuild
#   --no-sign              不签名（仅用于编译检查；产物不可安装）
#   --qt-root <dir>        Qt 安装根目录，例如 ~/Qt/6.5.3（其下有 ios/ 与 macos/）
#   --fmod-sdk <dir>       FMOD Engine iOS SDK 根目录（含 api/core/lib、api/fsbank/lib）
#   --team <TEAM_ID>       Apple Developer Team ID（10 位）
#   --bundle-id <id>       Bundle Identifier（默认 com.wouldymods.fmodbanktools）
#   --clean                构建前清理 build-ios/
#   -h, --help             显示帮助
#
# 也可用环境变量：QT_ROOT / FMOD_SDK_DIR / FMOD_CORE_LIB / FMOD_FSBANK_LIB /
#                DEVELOPMENT_TEAM / BUNDLE_ID / BUILD_DIR
#
# 产物：
#   build-ios/FmodBankTools.xcodeproj
#   build-ios/DerivedData/Build/Products/<Config>-iphoneos/FmodBankTools.app
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

TARGET="device"          # device | simulator
CONFIG="Release"
NO_SIGN=0
CONFIGURE_ONLY=0
CLEAN=0
QT_ROOT="${QT_ROOT:-}"
FMOD_SDK_DIR="${FMOD_SDK_DIR:-}"
DEVELOPMENT_TEAM="${DEVELOPMENT_TEAM:-}"
BUNDLE_ID="${BUNDLE_ID:-com.wouldymods.fmodbanktools}"
BUILD_DIR="${BUILD_DIR:-${ROOT}/build-ios}"
DERIVED_DATA="${DERIVED_DATA:-${BUILD_DIR}/DerivedData}"

usage() {
    sed -n '2,30p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --simulator)      TARGET="simulator"; shift ;;
        --debug)          CONFIG="Debug"; shift ;;
        --configure-only) CONFIGURE_ONLY=1; shift ;;
        --no-sign)        NO_SIGN=1; shift ;;
        --clean)          CLEAN=1; shift ;;
        --qt-root)        QT_ROOT="$2"; shift 2 ;;
        --fmod-sdk)       FMOD_SDK_DIR="$2"; shift 2 ;;
        --team)           DEVELOPMENT_TEAM="$2"; shift 2 ;;
        --bundle-id)      BUNDLE_ID="$2"; shift 2 ;;
        -h|--help)        usage; exit 0 ;;
        *) echo "未知参数：$1（用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "错误：iOS 构建必须在 macOS 上进行（当前系统：$(uname -s)）。" >&2
    exit 1
fi

command -v xcodebuild >/dev/null 2>&1 || { echo "错误：未找到 xcodebuild，请安装 Xcode 15+ 并执行 sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer" >&2; exit 1; }
command -v cmake >/dev/null 2>&1 || { echo "错误：未找到 cmake，请 brew install cmake" >&2; exit 1; }

# ---- 定位 Qt for iOS ------------------------------------------------------
if [[ -z "${QT_ROOT}" ]]; then
    # 常见在线安装器布局：~/Qt/6.x.y/{ios,macos}
    for candidate in $(ls -d "${HOME}"/Qt/6.* 2>/dev/null | sort -V -r); do
        if [[ -x "${candidate}/ios/bin/qt-cmake" ]]; then
            QT_ROOT="${candidate}"
            break
        fi
    done
fi
if [[ -z "${QT_ROOT}" || ! -x "${QT_ROOT}/ios/bin/qt-cmake" ]]; then
    echo "错误：找不到 Qt for iOS（需要 <QtRoot>/ios/bin/qt-cmake）。" >&2
    echo "请安装 Qt 6.5+ 的 iOS 组件与 macOS 组件（Qt Online Installer 勾选 iOS），" >&2
    echo "然后通过 --qt-root ~/Qt/6.5.3 或环境变量 QT_ROOT 指定。" >&2
    exit 1
fi
echo "==> Qt root : ${QT_ROOT}"

# ---- 校验 FMOD SDK 参数（具体定位逻辑在 cmake/FmodIOS.cmake） ----------------
if [[ -z "${FMOD_SDK_DIR}" && -z "${FMOD_CORE_LIB:-}" ]]; then
    echo "错误：未提供 FMOD iOS SDK。" >&2
    echo "请从 https://www.fmod.com/download 下载 FMOD Engine（iOS），版本需与本仓库 include/ 头文件匹配（FMOD 2.01.09）；" >&2
    echo "然后使用 --fmod-sdk <SDK根目录>，或环境变量 FMOD_SDK_DIR / FMOD_CORE_LIB + FMOD_FSBANK_LIB 指定。" >&2
    exit 1
fi

if [[ -t 1 ]]; then
    echo "==> Xcode  : $(xcodebuild -version | head -1)"
fi

if [[ "${CLEAN}" == "1" ]]; then
    echo "==> 清理 ${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

# ---- 组装 CMake 参数 -------------------------------------------------------
CMAKE_ARGS=(
    -S "${ROOT}"
    -B "${BUILD_DIR}"
    -G Xcode
    -DCMAKE_BUILD_TYPE="${CONFIG}"
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
    -DCMAKE_OSX_ARCHITECTURES=arm64
    -DBUNDLE_ID="${BUNDLE_ID}"
    -DDEVELOPMENT_TEAM="${DEVELOPMENT_TEAM}"
)
if [[ -d "${QT_ROOT}/macos" ]]; then
    CMAKE_ARGS+=(-DQT_HOST_PATH="${QT_ROOT}/macos")
fi
if [[ "${TARGET}" == "simulator" ]]; then
    CMAKE_ARGS+=(-DCMAKE_OSX_SYSROOT=iphonesimulator)
else
    CMAKE_ARGS+=(-DCMAKE_OSX_SYSROOT=iphoneos)
fi
[[ -n "${FMOD_SDK_DIR}" ]] && CMAKE_ARGS+=(-DFMOD_SDK_DIR="${FMOD_SDK_DIR}")
[[ -n "${FMOD_CORE_LIB:-}" ]] && CMAKE_ARGS+=(-DFMOD_CORE_LIB="${FMOD_CORE_LIB}")
[[ -n "${FMOD_FSBANK_LIB:-}" ]] && CMAKE_ARGS+=(-DFMOD_FSBANK_LIB="${FMOD_FSBANK_LIB}")

echo "==> 配置 CMake（生成 Xcode 工程）"
"${QT_ROOT}/ios/bin/qt-cmake" "${CMAKE_ARGS[@]}"

if [[ "${CONFIGURE_ONLY}" == "1" ]]; then
    echo "==> 已生成：${BUILD_DIR}/FmodBankTools.xcodeproj"
    exit 0
fi

# ---- xcodebuild ------------------------------------------------------------
XCODEBUILD_ARGS=(
    -project "${BUILD_DIR}/FmodBankTools.xcodeproj"
    -scheme FmodBankTools
    -configuration "${CONFIG}"
    -derivedDataPath "${DERIVED_DATA}"
)

if [[ "${TARGET}" == "simulator" ]]; then
    XCODEBUILD_ARGS+=(-destination "generic/platform=iOS Simulator")
    PRODUCT_SUBDIR="${CONFIG}-iphonesimulator"
else
    XCODEBUILD_ARGS+=(-destination "generic/platform=iOS")
    PRODUCT_SUBDIR="${CONFIG}-iphoneos"
fi

if [[ "${NO_SIGN}" == "1" ]]; then
    echo "==> 编译（不签名，仅编译检查）"
    XCODEBUILD_ARGS+=(CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="")
else
    if [[ -z "${DEVELOPMENT_TEAM}" ]]; then
        echo "错误：真机构建需要 --team <TEAM_ID>（或环境变量 DEVELOPMENT_TEAM），或先用 --no-sign 做编译检查。" >&2
        exit 1
    fi
    XCODEBUILD_ARGS+=(-allowProvisioningUpdates DEVELOPMENT_TEAM="${DEVELOPMENT_TEAM}")
fi

echo "==> xcodebuild ${CONFIG}（${TARGET}）"
xcodebuild "${XCODEBUILD_ARGS[@]}" build

APP_PATH="${DERIVED_DATA}/Build/Products/${PRODUCT_SUBDIR}/FmodBankTools.app"
if [[ -d "${APP_PATH}" ]]; then
    echo ""
    echo "构建成功："
    echo "  App  : ${APP_PATH}"
    echo "  工程 : ${BUILD_DIR}/FmodBankTools.xcodeproj"
    echo "下一步打包 IPA："
    echo "  ./scripts/package_ipa.sh --team ${DEVELOPMENT_TEAM:-<TEAM_ID>}"
else
    echo "错误：未找到产物 ${APP_PATH}" >&2
    exit 1
fi
