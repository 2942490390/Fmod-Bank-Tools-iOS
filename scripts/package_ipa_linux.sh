#!/usr/bin/env bash
# ============================================================================
# Fmod Bank Tools iOS —— Linux 打包 IPA（可选 ad-hoc 签名）
#
# 用法：
#   ./scripts/package_ipa_linux.sh --app <FmodBankTools.app> [选项]
#
# 选项：
#   --app <dir>       已构建的 FmodBankTools.app（build_ios_linux.sh 产物）
#   --version <ver>   版本号（默认 0.0.1），用于 IPA 文件名
#   --zsign <path>    zsign 可执行文件；提供时执行 ad-hoc 签名并写入
#                     LC_CODE_SIGNATURE 与 _CodeSignature/CodeResources
#   --out-dir <dir>   IPA 输出目录（默认 <repo>/dist）
#   -h, --help        显示帮助
#
# 说明：Linux 上没有 Apple 开发者证书，只能做 ad-hoc 签名（无 Team/描述文件）。
#       ad-hoc IPA 可用于越狱设备 / TrollStore，或被 AltStore、Sideloadly 等
#       工具用个人 Apple ID 重签名后安装；未签名 IPA 也必须经重签名才能安装。
#
# 产物：<out-dir>/FmodBankTools-<version>.ipa（文件权限 755/644 已修正）
# ============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

APP=""
VERSION="0.0.1"
ZSIGN=""
OUT_DIR="${ROOT}/dist"

usage() { sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; }

while [[ $# -gt 0 ]]; do
    case "$1" in
        --app)      APP="$2"; shift 2 ;;
        --version)  VERSION="$2"; shift 2 ;;
        --zsign)    ZSIGN="$2"; shift 2 ;;
        --out-dir)  OUT_DIR="$2"; shift 2 ;;
        -h|--help)  usage; exit 0 ;;
        *) echo "未知参数：$1（用 --help 查看用法）" >&2; exit 2 ;;
    esac
done

[[ -n "${APP}" && -f "${APP}/FmodBankTools" ]] || {
    echo "错误：--app 需指向已构建的 FmodBankTools.app（含可执行文件）：${APP}" >&2
    exit 1
}
command -v python3 >/dev/null 2>&1 || { echo "错误：需要 python3" >&2; exit 1; }
command -v zip >/dev/null 2>&1 || true

mkdir -p "${OUT_DIR}"
STAGE="${OUT_DIR}/.ipa-stage-$$"
trap 'rm -rf "${STAGE}"' EXIT
mkdir -p "${STAGE}/Payload"
cp -a "${APP}" "${STAGE}/Payload/"
chmod 755 "${STAGE}/Payload/$(basename "${APP}")/FmodBankTools"

if [[ -n "${ZSIGN}" ]]; then
    [[ -x "${ZSIGN}" ]] || { echo "错误：--zsign 不可执行：${ZSIGN}" >&2; exit 1; }
    # 仅对未签名的 App 目录执行 zsign（重复签名已签名的包可能导致异常）；
    # zsign 的临时 IPA 必须输出到 STAGE 之外，避免被递归归档。
    if [[ -d "${STAGE}/Payload/$(basename "${APP}")/_CodeSignature" ]]; then
        echo "错误：输入 App 已带 _CodeSignature，请使用构建产出的未签名 App。" >&2
        exit 1
    fi
    echo "==> ad-hoc 签名（zsign）"
    TMP_DIR="$(mktemp -d)"
    TMP_IPA="${TMP_DIR}/signed.ipa"
    "${ZSIGN}" -a -f -o "${TMP_IPA}" "${STAGE}/Payload"
    rm -rf "${TMP_DIR}"
else
    echo "==> 未提供 --zsign：产出未签名 IPA（安装前必须重签名）"
fi

FINAL="${OUT_DIR}/FmodBankTools-${VERSION}.ipa"
APP_NAME="$(basename "${APP}")"
echo "==> 按正确权限（可执行 755 / 资源 644）打包 ${FINAL}"
STAGE="${STAGE}" FINAL="${FINAL}" APP_NAME="${APP_NAME}" python3 - <<'PY'
import os, stat, zipfile
stage = os.environ['STAGE']
out = os.environ['FINAL']
app_name = os.environ['APP_NAME']
app_dir = os.path.join(stage, 'Payload', app_name)
exe_name = app_name[:-4] if app_name.endswith('.app') else app_name
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    zi = zipfile.ZipInfo('Payload/')
    zi.external_attr = (stat.S_IFDIR | 0o755) << 16
    z.writestr(zi, b'')
    for root, dirs, files in os.walk(os.path.join(stage, 'Payload')):
        dirs.sort(); files.sort()
        rel_root = os.path.relpath(root, stage).replace(os.sep, '/')
        for d in dirs:
            rel = rel_root + '/' + d + '/'
            zi = zipfile.ZipInfo(rel)
            zi.external_attr = (stat.S_IFDIR | 0o755) << 16
            z.writestr(zi, b'')
        for f in files:
            full = os.path.join(root, f)
            rel = rel_root + '/' + f
            with open(full, 'rb') as fh:
                data = fh.read()
            mode = 0o755 if f == exe_name else 0o644
            zi = zipfile.ZipInfo(rel, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zi.external_attr = (stat.S_IFREG | mode) << 16
            z.writestr(zi, data)
print('wrote', out, os.path.getsize(out), 'bytes')
PY

# 校验 IPA 结构
if ! unzip -l "${FINAL}" | grep -q "Payload/${APP_NAME}/FmodBankTools"; then
    echo "错误：${FINAL} 缺少 Payload/${APP_NAME}/FmodBankTools" >&2
    exit 1
fi
if [[ -n "${ZSIGN}" ]] && ! unzip -l "${FINAL}" | grep -q "_CodeSignature/CodeResources"; then
    echo "错误：${FINAL} 缺少 _CodeSignature/CodeResources" >&2
    exit 1
fi

echo ""
echo "打包完成：${FINAL}"
if [[ -n "${ZSIGN}" ]]; then
    echo "签名：ad-hoc（无 Apple 证书）——越狱/TrollStore 可直接安装，普通设备请用 AltStore/Sideloadly 等重签名后安装。"
else
    echo "签名：无——必须使用重签名工具或 Xcode 签名后才能安装到设备。"
fi
