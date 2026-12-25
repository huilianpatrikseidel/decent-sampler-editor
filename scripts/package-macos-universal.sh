#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
GUIK_DIR="${GUIK_DIR:-$(cd "${REPO_ROOT}/../gauderio-ui-kit" && pwd)}"

BASE_VER="$(sed -n 's/.*project(DecentSamplerEditor VERSION \([0-9.]*\).*/\1/p' "${REPO_ROOT}/CMakeLists.txt" | head -n1)"
BASE_VER="${BASE_VER:-1.0.0}"
if [ "${GUIK_NO_BUMP:-0}" != "1" ] && [ -z "${GUIK_BUILD_NUMBER:-}" ] && [ -f "${GUIK_DIR}/cmake/GuikBumpBuild.cmake" ]; then
    cmake "-DSRC_DIR=${REPO_ROOT}" -DNO_BUMP=OFF -P "${GUIK_DIR}/cmake/GuikBumpBuild.cmake"
fi
BUILD_NUM="$(tr -d '[:space:]' < "${REPO_ROOT}/build_number.txt")"
FULL_VER="${BASE_VER}.${BUILD_NUM:-1}"

BUILD_ARM="${REPO_ROOT}/build/macos-arm64-release"
BUILD_X64="${REPO_ROOT}/build/macos-x86_64-release"
DIST_DIR="${REPO_ROOT}/dist"
APP_BUNDLE="${DIST_DIR}/Decent Sampler Editor.app"
CONTENTS_DIR="${APP_BUNDLE}/Contents"
MACOS_DIR="${CONTENTS_DIR}/MacOS"
FRAMEWORKS_DIR="${CONTENTS_DIR}/Frameworks"
RESOURCES_DIR="${CONTENTS_DIR}/Resources"

mkdir -p "${DIST_DIR}"

configure_and_build() {
    local arch="$1"
    local bdir="$2"
    cmake -S "${REPO_ROOT}" -B "${bdir}" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES="${arch}" \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 \
        -DDSE_BUILD_TESTS=OFF \
        -DDSE_BUILD_SHARED=ON \
        -DDSE_GUIK_DIR="${GUIK_DIR}"
    cmake --build "${bdir}" -j
}

echo "[dse-macos] Building arm64..."
configure_and_build arm64 "${BUILD_ARM}"

echo "[dse-macos] Building x86_64..."
configure_and_build x86_64 "${BUILD_X64}"

echo "[dse-macos] Creating universal bundle ${APP_BUNDLE}..."
rm -rf "${APP_BUNDLE}"
mkdir -p "${MACOS_DIR}" "${FRAMEWORKS_DIR}" "${RESOURCES_DIR}"

lipo -create "${BUILD_ARM}/DecentSamplerEditor" "${BUILD_X64}/DecentSamplerEditor" -output "${MACOS_DIR}/DecentSamplerEditor"
install_name_tool -add_rpath "@executable_path/../Frameworks" "${MACOS_DIR}/DecentSamplerEditor" || true

for dylib in "${BUILD_ARM}"/*.dylib; do
    [ -e "${dylib}" ] || continue
    name="$(basename "${dylib}")"
    if [ -e "${BUILD_X64}/${name}" ]; then
        lipo -create "${BUILD_ARM}/${name}" "${BUILD_X64}/${name}" -output "${FRAMEWORKS_DIR}/${name}"
        install_name_tool -id "@rpath/${name}" "${FRAMEWORKS_DIR}/${name}" || true
    fi
done

if [ -d "${BUILD_ARM}/plugins" ]; then
    cp -R "${BUILD_ARM}/plugins" "${RESOURCES_DIR}/plugins"
fi

sed -e "s|@DSE_SHORT_VERSION@|${BASE_VER}|g" \
    -e "s|@DSE_FULL_VERSION@|${FULL_VER}|g" \
    "${REPO_ROOT}/packaging/macos/Info.plist.in" > "${CONTENTS_DIR}/Info.plist"

SIGN_IDENTITY="${APPLE_SIGN_IDENTITY:--}"
if [ "${SIGN_IDENTITY}" != "-" ]; then
    echo "[dse-macos] Signing Frameworks, VST3 plugins, and App Bundle with Developer ID: ${SIGN_IDENTITY}..."
    for f in "${FRAMEWORKS_DIR}"/*.dylib; do
        [ -e "${f}" ] || continue
        codesign --force --options runtime --timestamp --sign "${SIGN_IDENTITY}" "${f}"
    done
    if [ -d "${RESOURCES_DIR}/plugins" ]; then
        find "${RESOURCES_DIR}/plugins" -name "*.vst3" -maxdepth 3 -exec codesign --force --deep --options runtime --timestamp --sign "${SIGN_IDENTITY}" {} \;
    fi
    codesign --force --options runtime --timestamp --sign "${SIGN_IDENTITY}" "${APP_BUNDLE}"
else
    codesign --force --deep --sign - "${APP_BUNDLE}"
fi

DMG_OUT="${DIST_DIR}/DecentSamplerEditor-${FULL_VER}-macos-universal.dmg"
ZIP_OUT="${DIST_DIR}/DecentSamplerEditor-${FULL_VER}-macos-universal.zip"
rm -f "${DMG_OUT}" "${ZIP_OUT}"
if command -v hdiutil >/dev/null 2>&1; then
    hdiutil create -volname "Decent Sampler Editor ${BASE_VER}" -srcfolder "${APP_BUNDLE}" -ov -format UDZO "${DMG_OUT}"
    if [ "${SIGN_IDENTITY}" != "-" ]; then
        codesign --force --timestamp --sign "${SIGN_IDENTITY}" "${DMG_OUT}"
    fi
fi
ditto -c -k --sequesterRsrc --keepParent "${APP_BUNDLE}" "${ZIP_OUT}"

if [ "${SIGN_IDENTITY}" != "-" ] && [ -n "${APPLE_NOTARY_APPLE_ID:-}" ] && [ -n "${APPLE_NOTARY_TEAM_ID:-}" ] && [ -n "${APPLE_NOTARY_PASSWORD:-}" ]; then
    echo "[dse-macos] Submitting DMG for Apple Notarization..."
    xcrun notarytool submit "${DMG_OUT}" \
        --apple-id "${APPLE_NOTARY_APPLE_ID}" \
        --team-id "${APPLE_NOTARY_TEAM_ID}" \
        --password "${APPLE_NOTARY_PASSWORD}" \
        --wait
    xcrun stapler staple "${DMG_OUT}"
    xcrun stapler staple "${APP_BUNDLE}"
    rm -f "${ZIP_OUT}"
    ditto -c -k --sequesterRsrc --keepParent "${APP_BUNDLE}" "${ZIP_OUT}"
fi

[ -f "${DMG_OUT}" ] && shasum -a 256 "${DMG_OUT}"
shasum -a 256 "${ZIP_OUT}"
