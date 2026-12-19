#!/usr/bin/env bash
# ============================================================================
# Fmod Bank Tools iOS —— Linux 交叉编译脚本（clang + lld + Qt for iOS）
#
# 在 Linux x86_64 主机上把 Qt Quick 应用编译成 arm64 iOS 可执行文件并组装为
# FmodBankTools.app。所需外部组件（均需自行准备，许可原因不入库）：
#   - iPhoneOS SDK（含 System/Library/Frameworks，如 theos/sdks 的 iPhoneOS16.5.sdk）
#   - Qt 6.5.3 for iOS 预编译包（<Qt>/6.5.3/ios，静态库）
#   - Qt 6.5.3 主机工具（<Qt>/6.5.3/gcc_64，moc/rcc/qmlcachegen 等）
#   - FMOD Engine iOS 静态库 libfmod_iphoneos.a（FMOD 2.01.09）
#   - 可选：ICU 56 运行库（Qt 主机工具 qmlimportscanner 等依赖 libicu*.so.56）
#   - 可选：zsign（用于 ad-hoc 签名自产 IPA）
#
# 用法：
#   ./scripts/build_ios_linux.sh \
#       --sdk      /path/iPhoneOS16.5.sdk \
#       --qt-ios   /path/6.5.3/ios \
#       --qt-host  /path/6.5.3/gcc_64 \
#       --fmod-lib /path/libfmod_iphoneos.a \
#       [--icu-dir /opt/icu56/lib] \
#       [--bundle-id com.wouldymods.fmodbanktools] \
#       [--build-dir build-ios-linux] [--clean]
#
# 产物：<build-dir>/FmodBankTools.app（arm64 Mach-O）
# 说明：iOS 版 FMOD 包不含 libfsbank_iphoneos.a，工程会自动启用内置
#       core/fsbank_shim.cpp（输出 PCM16 FSB5），重建日志会明确提示。
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

SDK_DIR="${SDK_DIR:-}"
QT_IOS="${QT_IOS_DIR:-}"
QT_HOST="${QT_HOST_DIR:-}"
FMOD_LIB="${FMOD_CORE_LIB:-}"
ICU_DIR="${ICU_DIR:-}"
BUNDLE_ID="${BUNDLE_ID:-com.wouldymods.fmodbanktools}"
BUILD_DIR="${BUILD_DIR:-${ROOT}/build-ios-linux}"
CLEAN=0

usage() { sed -n '2,32p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; }

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sdk)       SDK_DIR="$2"; shift 2 ;;
        --qt-ios)    QT_IOS="$2"; shift 2 ;;
        --qt-host)   QT_HOST="$2"; shift 2 ;;
        --fmod-lib)  FMOD_LIB="$2"; shift 2 ;;
        --icu-dir)   ICU_DIR="$2"; shift 2 ;;
        --bundle-id) BUNDLE_ID="$2"; shift 2 ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --clean)     CLEAN=1; shift ;;
        -h|--help)   usage; exit 0 ;;
        *) echo "未知参数：$1（用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "错误：本脚本用于 Linux 交叉编译；macOS 请使用 scripts/build_ios.sh。" >&2
    exit 1
fi
for tool in clang clang++ cmake ninja; do
    command -v "$tool" >/dev/null 2>&1 || { echo "错误：缺少 $tool" >&2; exit 1; }
done
[[ -d "${SDK_DIR}" ]] || { echo "错误：--sdk 无效：${SDK_DIR}" >&2; exit 1; }
[[ -d "${QT_IOS}/lib/cmake/Qt6" ]] || { echo "错误：--qt-ios 需指向 Qt for iOS 目录（含 lib/cmake/Qt6）：${QT_IOS}" >&2; exit 1; }
[[ -d "${QT_HOST}/bin" ]] || { echo "错误：--qt-host 需指向 Qt 主机工具目录（含 bin/）：${QT_HOST}" >&2; exit 1; }
[[ -f "${FMOD_LIB}" ]] || { echo "错误：--fmod-lib 不存在：${FMOD_LIB}" >&2; exit 1; }

if [[ "${CLEAN}" == "1" ]]; then
    echo "==> 清理 ${BUILD_DIR}"
    rm -rf "${BUILD_DIR}"
fi

# ---- 生成 clang 包装器（补 -target arm64-apple-ios15.0 与 lld） ---------------
TOOLCHAIN_DIR="${BUILD_DIR}/toolchain"
mkdir -p "${TOOLCHAIN_DIR}"
cat > "${TOOLCHAIN_DIR}/ios-clang" <<'EOF'
#!/bin/sh
exec clang -target arm64-apple-ios15.0 -fuse-ld=lld "$@"
EOF
cat > "${TOOLCHAIN_DIR}/ios-clang++" <<'EOF'
#!/bin/sh
exec clang++ -target arm64-apple-ios15.0 -fuse-ld=lld "$@"
EOF
chmod +x "${TOOLCHAIN_DIR}/ios-clang" "${TOOLCHAIN_DIR}/ios-clang++"

LD_ENV=()
if [[ -n "${ICU_DIR}" ]]; then
    LD_ENV=(env "LD_LIBRARY_PATH=${ICU_DIR}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}")
fi

echo "==> 配置 CMake（iPhoneOS arm64 / Ninja）"
"${LD_ENV[@]}" cmake -S "${ROOT}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT="${SDK_DIR}" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_C_COMPILER="${TOOLCHAIN_DIR}/ios-clang" \
    -DCMAKE_CXX_COMPILER="${TOOLCHAIN_DIR}/ios-clang++" \
    -DCMAKE_FIND_ROOT_PATH="${SDK_DIR}" \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=BOTH \
    -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
    -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
    -DCMAKE_PREFIX_PATH="${QT_IOS}" \
    -DQT_HOST_PATH="${QT_HOST}" \
    -DFMOD_CORE_LIB="${FMOD_LIB}" \
    -DBUNDLE_ID="${BUNDLE_ID}" \
    -DGLESv2_LIBRARY="${SDK_DIR}/System/Library/Frameworks/OpenGLES.framework/OpenGLES.tbd" \
    -DGLESv2_INCLUDE_DIR="${SDK_DIR}/System/Library/Frameworks/OpenGLES.framework/Headers"

echo "==> 编译"
"${LD_ENV[@]}" cmake --build "${BUILD_DIR}" -j"$(nproc)"

APP="${BUILD_DIR}/FmodBankTools.app"
if [[ ! -f "${APP}/FmodBankTools" ]]; then
    echo "错误：未找到产物 ${APP}/FmodBankTools" >&2
    exit 1
fi
echo ""
echo "构建成功：${APP}"
echo "下一步打包 IPA："
echo "  ./scripts/package_ipa_linux.sh --app \"${APP}\" --zsign /path/to/zsign"
