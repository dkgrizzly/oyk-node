#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 KR4OYK - David Kuder
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist"
TARGET_FILTER=""
SKIP_SRC=0

usage() {
    cat <<'EOF'
Usage: build_releases.sh [OPTIONS]

Build all OYK NODE ports whose toolchains are installed at runtime and package
grouped per-platform binary release archives plus GitHub-matching source archives.

Options:
  --out-dir <dir>    Destination directory for release archives (default: ./dist)
  --targets <csv>    Comma-separated subset of targets to build:
                     linux-ncurses,linux-gtk,windows,msdos,os2,vax,teensy41,
                     pico,esp32c6,macclassic,gsos,amiga,atarist,
                     android-playstore,android-sideload
  --skip-src         Do not generate source release archives
  -h, --help         Show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --out-dir)
            OUT_DIR="${2:?Missing argument for --out-dir}"
            shift 2
            ;;
        --targets)
            TARGET_FILTER="${2:?Missing argument for --targets}"
            shift 2
            ;;
        --skip-src)
            SKIP_SRC=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

ALL_VALID_TARGETS="linux-ncurses linux-gtk windows msdos os2 vax teensy41 pico esp32c6 macclassic gsos amiga atarist android-playstore android-sideload"

target_requested() {
    local t="$1"
    if [[ -z "${TARGET_FILTER}" ]]; then
        return 0
    fi
    local item
    IFS=',' read -r -a _req <<< "${TARGET_FILTER}"
    for item in "${_req[@]}"; do
        if [[ "${item}" == "${t}" ]]; then
            return 0
        fi
    done
    return 1
}

if [[ -n "${TARGET_FILTER}" ]]; then
    IFS=',' read -r -a _check <<< "${TARGET_FILTER}"
    for item in "${_check[@]}"; do
        valid=0
        for v in ${ALL_VALID_TARGETS}; do
            if [[ "${item}" == "${v}" ]]; then
                valid=1
                break
            fi
        done
        if [[ "${valid}" -eq 0 ]]; then
            echo "Unknown target in --targets: ${item}" >&2
            exit 1
        fi
    done
fi

mkdir -p "${OUT_DIR}"
OUT_DIR="$(cd "${OUT_DIR}" && pwd)"

TMP_WORK="$(mktemp -d /tmp/oyk_releases.XXXXXX)"
DOS_BUILT=0
WIN16_BUILT=0
OS2_BUILT=0
cleanup() {
    if [[ "${DOS_BUILT}" -eq 1 && -n "${WATCOM_DIR:-}" ]]; then
        (export WATCOM="${WATCOM_DIR}" INCLUDE="${WATCOM_DIR}/h" EDPATH="${WATCOM_DIR}/eddat" PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
         cd "${ROOT_DIR}/ports/dos" && wmake -h -f makefile clean </dev/null >/dev/null 2>&1 || true
         cd "${ROOT_DIR}/ports/dos" && wmake -h -f makefile.gfx clean </dev/null >/dev/null 2>&1 || true
         rm -rf "${ROOT_DIR}/ports/dos/mtcp_inc")
    fi
    if [[ "${WIN16_BUILT}" -eq 1 && -n "${WATCOM_DIR:-}" ]]; then
        (export WATCOM="${WATCOM_DIR}" INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/win" EDPATH="${WATCOM_DIR}/eddat" PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
         cd "${ROOT_DIR}/ports/windows" && wmake -h -f makefile.win16 clean </dev/null >/dev/null 2>&1 || true)
    fi
    if [[ "${OS2_BUILT}" -eq 1 && -n "${WATCOM_DIR:-}" ]]; then
        (export WATCOM="${WATCOM_DIR}" INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/os2" EDPATH="${WATCOM_DIR}/eddat" PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
         cd "${ROOT_DIR}/ports/os2" && wmake -h -f makefile.os2 clean </dev/null >/dev/null 2>&1 || true)
    fi
    rm -rf "${TMP_WORK}"
}
trap cleanup EXIT

# Derive version string: exact git tag on HEAD, else 7-hex short commit SHA; append -dirty if tracked tree is dirty.
EXACT_TAG="$(git -C "${ROOT_DIR}" describe --tags --exact-match 2>/dev/null || true)"
if [[ -n "${EXACT_TAG}" ]]; then
    BASE_VER="${EXACT_TAG}"
else
    BASE_VER="$(git -C "${ROOT_DIR}" rev-parse --short=7 HEAD)"
fi

IS_DIRTY=0
if [[ -n "$(git -C "${ROOT_DIR}" status --porcelain --untracked-files=no)" ]]; then
    IS_DIRTY=1
    VER="${BASE_VER}-dirty"
else
    VER="${BASE_VER}"
fi

echo "OYK NODE release version: ${VER}"
echo "Output directory: ${OUT_DIR}"

# Generate CHANGELOG for binary archives
CHANGELOG_FILE="${TMP_WORK}/CHANGELOG"
{
    echo "OYK NODE Release Changelog (${VER})"
    echo "========================================"
    echo ""
    if [[ "${IS_DIRTY}" -eq 1 ]]; then
        echo "WARNING: Built from a dirty working tree (uncommitted local modifications present)."
        echo ""
    fi
    LATEST_TAG="$(git -C "${ROOT_DIR}" describe --tags --abbrev=0 2>/dev/null || true)"
    if [[ -n "${LATEST_TAG}" ]]; then
        echo "Latest tag: ${LATEST_TAG}"
    else
        echo "Commit: $(git -C "${ROOT_DIR}" rev-parse HEAD)"
    fi
    echo ""
    echo "Recent commits:"
    git -C "${ROOT_DIR}" -c log.showSignature=false log -n 40 --date=short --pretty=format:"  %h %ad %s (%an)"
    echo ""
} > "${CHANGELOG_FILE}"

# Copy common runtime docs, configs, and port-filtered UI screenshot gallery into a staging root.
stage_binary_tree() {
    local target="$1"
    local img_prefix="$2"
    local stage_dir="${TMP_WORK}/stage-${target}/oyknode-${VER}-${target}"

    rm -rf "${TMP_WORK}/stage-${target}"
    mkdir -p "${stage_dir}/configs" "${stage_dir}/docs/user/images/ui-gallery"

    cp "${ROOT_DIR}/README.md" "${ROOT_DIR}/LICENSE" "${ROOT_DIR}/AUTHORS" "${stage_dir}/"
    cp "${CHANGELOG_FILE}" "${stage_dir}/CHANGELOG"

    for cfg in "${ROOT_DIR}"/configs/*.cfg; do
        [[ -f "${cfg}" ]] && cp "${cfg}" "${stage_dir}/configs/"
    done

    for doc in "${ROOT_DIR}"/docs/user/*.md; do
        [[ -f "${doc}" ]] || continue
        if [[ "$(basename "${doc}")" == "ui-gallery.md" ]]; then
            continue
        fi
        cp "${doc}" "${stage_dir}/docs/user/"
    done

    local copied_pngs=0
    if [[ -n "${img_prefix}" ]]; then
        local _pfx _img _base
        IFS=',' read -r -a _img_prefixes <<< "${img_prefix}"
        for _pfx in "${_img_prefixes[@]}"; do
            [[ -z "${_pfx}" ]] && continue
            for _img in "${ROOT_DIR}/docs/user/images/ui-gallery/${_pfx}"_*.png; do
                if [[ -f "${_img}" ]]; then
                    _base="$(basename "${_img}")"
                    if [[ "${_pfx}" == "dos" && "${_base}" == dos_gfx_* ]]; then
                        continue
                    fi
                    cp "${_img}" "${stage_dir}/docs/user/images/ui-gallery/"
                    copied_pngs=$((copied_pngs + 1))
                fi
            done
            for _img in "${ROOT_DIR}/docs/user/images/ui-gallery/thumbs/${_pfx}"_*.png; do
                if [[ -f "${_img}" ]]; then
                    _base="$(basename "${_img}")"
                    if [[ "${_pfx}" == "dos" && "${_base}" == dos_gfx_* ]]; then
                        continue
                    fi
                    mkdir -p "${stage_dir}/docs/user/images/ui-gallery/thumbs"
                    cp "${_img}" "${stage_dir}/docs/user/images/ui-gallery/thumbs/"
                fi
            done
        done
    fi

    if [[ -f "${ROOT_DIR}/docs/user/ui-gallery.md" ]]; then
        python3 - "${ROOT_DIR}/docs/user/ui-gallery.md" "${stage_dir}/docs/user/ui-gallery.md" "${img_prefix}" "${target}" <<'PY'
import sys

src_path, dst_path, prefix_csv, target = sys.argv[1:5]
prefixes = [p.strip() for p in prefix_csv.split(",") if p.strip()]
with open(src_path, "r", encoding="utf-8") as f:
    lines = f.read().splitlines()

out_hdr = []
sections = []
cur_h2 = None
cur_sub = None
cur_sub_lines = []

for line in lines:
    if line.startswith("## "):
        if cur_h2 is not None and cur_sub is not None:
            sections[-1][1].append((cur_sub, cur_sub_lines))
        cur_h2 = line
        sections.append((cur_h2, []))
        cur_sub = None
        cur_sub_lines = []
    elif line.startswith("### ") and cur_h2 is not None:
        if cur_sub is not None:
            sections[-1][1].append((cur_sub, cur_sub_lines))
        cur_sub = line
        cur_sub_lines = []
    elif cur_h2 is None:
        out_hdr.append(line)
    elif cur_sub is not None:
        cur_sub_lines.append(line)

if cur_h2 is not None and cur_sub is not None:
    sections[-1][1].append((cur_sub, cur_sub_lines))

filtered_sections = []
for h2, subs in sections:
    kept_subs = []
    for sub, slines in subs:
        body = "\n".join(slines)
        matched = False
        for p in prefixes:
            needle = f"images/ui-gallery/{p}_"
            if needle in body and not (p == "dos" and "images/ui-gallery/dos_gfx_" in body):
                matched = True
                break
        if matched:
            kept_subs.append((sub, slines))
    if kept_subs:
        filtered_sections.append((h2, kept_subs))

out_lines = [
    "<!-- SPDX-License-Identifier: GPL-3.0-or-later -->",
    "<!-- Copyright (C) 2026 KR4OYK - David Kuder -->",
    "",
    f"# OYK NODE UI Gallery ({target})",
    "",
    f"Operator interface screenshots for `{target}`.",
    "",
]
if not filtered_sections:
    out_lines.append("_No port-specific UI screenshots available in this release archive._")
    out_lines.append("")
else:
    for h2, subs in filtered_sections:
        out_lines.append(h2)
        out_lines.append("")
        for sub, slines in subs:
            out_lines.append(sub)
            for sline in slines:
                out_lines.append(sline)
            if slines and slines[-1] != "":
                out_lines.append("")

with open(dst_path, "w", encoding="utf-8") as f:
    f.write("\n".join(out_lines).rstrip() + "\n")
PY
    fi

    if [[ "${copied_pngs}" -eq 0 ]]; then
        rmdir "${stage_dir}/docs/user/images/ui-gallery" 2>/dev/null || true
        rmdir "${stage_dir}/docs/user/images" 2>/dev/null || true
    fi

    echo "${stage_dir}"
}

package_tar_gz() {
    local target="$1"
    local stage_root="${TMP_WORK}/stage-${target}"
    local arc_name="oyknode-${VER}-${target}.tar.gz"
    rm -f "${OUT_DIR}/${arc_name}"
    tar -C "${stage_root}" -czf "${OUT_DIR}/${arc_name}" "oyknode-${VER}-${target}"
    echo "  -> Packaged ${arc_name}"
}

package_zip() {
    local target="$1"
    local stage_root="${TMP_WORK}/stage-${target}"
    local arc_name="oyknode-${VER}-${target}.zip"
    rm -f "${OUT_DIR}/${arc_name}"
    (cd "${stage_root}" && zip -qr "${OUT_DIR}/${arc_name}" "oyknode-${VER}-${target}")
    echo "  -> Packaged ${arc_name}"
}

PACKAGED=()
SKIPPED=()

# Locate toolchains at runtime
HAS_CMAKE=0; command -v cmake >/dev/null 2>&1 && HAS_CMAKE=1
HAS_GTK2=0; command -v pkg-config >/dev/null 2>&1 && pkg-config --exists gtk+-2.0 2>/dev/null && HAS_GTK2=1
HAS_MINGW64=0; command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1 && command -v x86_64-w64-mingw32-windres >/dev/null 2>&1 && HAS_MINGW64=1
HAS_MINGW32=0; command -v i686-w64-mingw32-g++ >/dev/null 2>&1 && command -v i686-w64-mingw32-windres >/dev/null 2>&1 && HAS_MINGW32=1

WATCOM_DIR="${WATCOM:-}"
if [[ -z "${WATCOM_DIR}" || ! -d "${WATCOM_DIR}" ]]; then
    if [[ -d "/opt/watcom" ]]; then
        WATCOM_DIR="/opt/watcom"
    elif [[ -d "${HOME}/open-watcom-v2/rel" ]]; then
        WATCOM_DIR="${HOME}/open-watcom-v2/rel"
    fi
fi
HAS_WATCOM_DOS=0
HAS_WATCOM_WIN16=0
HAS_WATCOM_OS2=0
if [[ -n "${WATCOM_DIR}" && ( -x "${WATCOM_DIR}/binl64/wmake" || -x "${WATCOM_DIR}/binl/wmake" ) ]]; then
    if [[ -x "${WATCOM_DIR}/binl64/wpp" || -x "${WATCOM_DIR}/binl/wpp" ]]; then
        HAS_WATCOM_DOS=1
        if [[ -f "${WATCOM_DIR}/h/win/windows.h" ]]; then
            HAS_WATCOM_WIN16=1
        fi
    fi
    if [[ -f "${WATCOM_DIR}/h/os2/os2.h" ]] && [[ -x "${WATCOM_DIR}/binl64/wpp386" || -x "${WATCOM_DIR}/binl/wpp386" ]] && [[ -x "${WATCOM_DIR}/binl64/wrc" || -x "${WATCOM_DIR}/binl/wrc" ]]; then
        HAS_WATCOM_OS2=1
    fi
fi

ESP_IDF_DIR="${IDF_PATH:-${HOME}/opt/esp-idf}"
HAS_ESP32C6=0
if [[ -f "${ESP_IDF_DIR}/export.sh" ]]; then
    HAS_ESP32C6=1
fi

HAS_VAX=0
if [[ -n "${OYK_VMS_HOST:-}" && -n "${OYK_VMS_USER:-}" && -n "${OYK_VMS_PASS:-}" ]] && command -v python3 >/dev/null 2>&1; then
    HAS_VAX=1
fi

ARDUINO_FOUND="${ARDUINO_DIR:-}"
if [[ -z "${ARDUINO_FOUND}" && -d "${HOME}/arduino-1.8.19" ]]; then
    ARDUINO_FOUND="${HOME}/arduino-1.8.19"
fi
HAS_TEENSY=0
if [[ "${HAS_CMAKE}" -eq 1 && -n "${ARDUINO_FOUND}" && -x "${ARDUINO_FOUND}/arduino-builder" ]]; then
    HAS_TEENSY=1
fi

ANDROID_SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-${HOME}/Android/Sdk}}"
HAS_ANDROID=0
if [[ -x "${ROOT_DIR}/ports/android/gradlew" && -d "${ANDROID_SDK}" ]] && command -v java >/dev/null 2>&1; then
    HAS_ANDROID=1
fi

PICO_SDK_FOUND="${PICO_SDK_PATH:-}"
if [[ -z "${PICO_SDK_FOUND}" ]]; then
    for cand in "${HOME}"/.pico-sdk/sdk/* "${HOME}/pico-sdk"; do
        if [[ -f "${cand}/pico_sdk_init.cmake" && -d "${cand}/lib/cyw43-driver/src" && -d "${cand}/lib/lwip/src" ]]; then
            PICO_SDK_FOUND="${cand}"
            break
        fi
    done
    if [[ -z "${PICO_SDK_FOUND}" && -f "${HOME}/pico-sdk/pico_sdk_init.cmake" ]]; then
        PICO_SDK_FOUND="${HOME}/pico-sdk"
    fi
fi
PICO_ARM_GCC=""
for gcand in "${HOME}"/.pico-sdk/toolchain/*/bin/arm-none-eabi-gcc; do
    if [[ -x "${gcand}" ]]; then
        PICO_ARM_GCC="${gcand}"
        break
    fi
done
if [[ -z "${PICO_ARM_GCC}" ]]; then
    PICO_ARM_GCC="$(command -v arm-none-eabi-gcc || true)"
fi
HAS_PICO=0
if [[ -n "${PICO_SDK_FOUND}" && -n "${PICO_ARM_GCC}" ]] && command -v cmake >/dev/null 2>&1; then
    HAS_PICO=1
fi

# 1. Host CMake / MinGW / Win16 builds in an isolated temporary build directory
CMAKE_TARGETS=()
if target_requested "linux-ncurses"; then
    if [[ "${HAS_CMAKE}" -eq 1 ]]; then
        CMAKE_TARGETS+=("oyk-node")
    else
        SKIPPED+=("linux-ncurses (cmake not installed)")
    fi
fi
if target_requested "linux-gtk"; then
    if [[ "${HAS_CMAKE}" -eq 1 && "${HAS_GTK2}" -eq 1 ]]; then
        CMAKE_TARGETS+=("oyk-node-gtk")
    else
        SKIPPED+=("linux-gtk (gtk+-2.0 development headers not found)")
    fi
fi
if target_requested "windows"; then
    if [[ "${HAS_CMAKE}" -eq 1 && "${HAS_MINGW64}" -eq 1 ]]; then
        CMAKE_TARGETS+=("oyk-node-win64")
    fi
    if [[ "${HAS_CMAKE}" -eq 1 && "${HAS_MINGW32}" -eq 1 ]]; then
        CMAKE_TARGETS+=("oyk-node-win32")
    fi
fi

BUILD_HOST="${TMP_WORK}/build-host"
if [[ ${#CMAKE_TARGETS[@]} -gt 0 ]]; then
    echo "Building CMake host/MinGW targets: ${CMAKE_TARGETS[*]}"
    cmake -S "${ROOT_DIR}" -B "${BUILD_HOST}" -DBUILD_TESTS=OFF -DBUILD_WINDOWS_PORT=ON -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build "${BUILD_HOST}" -j --target "${CMAKE_TARGETS[@]}"

    if target_requested "linux-ncurses" && [[ -x "${BUILD_HOST}/oyk-node" ]]; then
        st="$(stage_binary_tree "linux-ncurses" "ncurses")"
        cp "${BUILD_HOST}/oyk-node" "${st}/"
        chmod +x "${st}/oyk-node"
        package_tar_gz "linux-ncurses"
        PACKAGED+=("oyknode-${VER}-linux-ncurses.tar.gz")
    fi
    if target_requested "linux-gtk" && [[ -x "${BUILD_HOST}/oyk-node-gtk" ]]; then
        st="$(stage_binary_tree "linux-gtk" "gtk")"
        cp "${BUILD_HOST}/oyk-node-gtk" "${st}/"
        chmod +x "${st}/oyk-node-gtk"
        package_tar_gz "linux-gtk"
        PACKAGED+=("oyknode-${VER}-linux-gtk.tar.gz")
    fi
fi

# 1b. Grouped Windows release archive (oykw64.exe, oykw32.exe, oykw16.exe)
if target_requested "windows"; then
    WIN_BINS=()
    for cand in "${BUILD_HOST}/ports/windows/oykw64.exe" "${BUILD_HOST}/oykw64.exe"; do
        if [[ -f "${cand}" ]]; then
            WIN_BINS+=("${cand}")
            break
        fi
    done
    for cand in "${BUILD_HOST}/ports/windows/oykw32.exe" "${BUILD_HOST}/oykw32.exe"; do
        if [[ -f "${cand}" ]]; then
            WIN_BINS+=("${cand}")
            break
        fi
    done
    if [[ "${HAS_WATCOM_WIN16}" -eq 1 ]]; then
        echo "Building 16-bit Windows target (OpenWatcom Win16)..."
        WIN16_BUILT=1
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/win"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/windows"
            wmake -h -f makefile.win16 clean </dev/null >/dev/null 2>&1 || true
            wmake -h -f makefile.win16 oykw16.exe </dev/null
        )
        mkdir -p "${TMP_WORK}/win16-bin"
        cp "${ROOT_DIR}/ports/windows/oykw16.exe" "${TMP_WORK}/win16-bin/oykw16.exe"
        WIN_BINS+=("${TMP_WORK}/win16-bin/oykw16.exe")
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/win"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/windows"
            wmake -h -f makefile.win16 clean </dev/null >/dev/null 2>&1 || true
        )
        WIN16_BUILT=0
    fi
    if [[ ${#WIN_BINS[@]} -gt 0 ]]; then
        st="$(stage_binary_tree "windows" "win")"
        cp "${ROOT_DIR}/ports/windows/README.md" "${st}/WINDOWS-README.md"
        for wb in "${WIN_BINS[@]}"; do
            cp "${wb}" "${st}/"
        done
        package_zip "windows"
        PACKAGED+=("oyknode-${VER}-windows.zip")
    else
        SKIPPED+=("windows (no MinGW-w64 or OpenWatcom Win16 toolchain found)")
    fi
fi

# 2. Grouped MS-DOS release archive (oyknode.exe + oyknodeg.exe via OpenWatcom)
if target_requested "msdos"; then
    if [[ "${HAS_WATCOM_DOS}" -eq 1 ]]; then
        echo "Building MS-DOS text and graphical targets (OpenWatcom)..."
        MTCP_FLAG="USE_MTCP=0"
        if [[ -f "${MTCP_DIR:-${HOME}/mTCP}/src/TCPLIB/PACKET.CPP" ]]; then
            MTCP_FLAG="USE_MTCP=1"
        fi
        DOS_BUILT=1
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/dos"
            wmake -h -f makefile clean </dev/null >/dev/null 2>&1 || true
            wmake -h -f makefile "${MTCP_FLAG}" oyknode.exe </dev/null
            wmake -h -f makefile.gfx clean </dev/null >/dev/null 2>&1 || true
            wmake -h -f makefile.gfx "${MTCP_FLAG}" oyknodeg.exe </dev/null
        )
        st="$(stage_binary_tree "msdos" "dos,dos_gfx")"
        cp "${ROOT_DIR}/ports/dos/README.md" "${st}/DOS-README.md"
        cp "${ROOT_DIR}/ports/dos/oyknode.exe" "${ROOT_DIR}/ports/dos/oyknodeg.exe" "${st}/"
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/dos"
            wmake -h -f makefile clean </dev/null >/dev/null 2>&1 || true
            wmake -h -f makefile.gfx clean </dev/null >/dev/null 2>&1 || true
            rm -rf "${ROOT_DIR}/ports/dos/mtcp_inc"
        )
        DOS_BUILT=0
        package_zip "msdos"
        PACKAGED+=("oyknode-${VER}-msdos.zip")
    else
        SKIPPED+=("msdos (OpenWatcom 16-bit DOS compiler not found)")
    fi
fi

# 3. OS/2 32-bit Console & Presentation Manager (oykos2.exe + oykos2pm.exe via OpenWatcom)
if target_requested "os2"; then
    if [[ "${HAS_WATCOM_OS2}" -eq 1 ]]; then
        echo "Building OS/2 console and Presentation Manager targets (OpenWatcom)..."
        OS2_BUILT=1
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/os2"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/os2"
            wmake -h -f makefile.os2 clean </dev/null >/dev/null 2>&1 || true
            wmake -h -f makefile.os2 all </dev/null
        )
        st="$(stage_binary_tree "os2" "")"
        cp "${ROOT_DIR}/ports/os2/README.md" "${st}/OS2-README.md"
        cp "${ROOT_DIR}/ports/os2/oykos2.exe" "${ROOT_DIR}/ports/os2/oykos2pm.exe" "${st}/"
        (
            export WATCOM="${WATCOM_DIR}"
            export INCLUDE="${WATCOM_DIR}/h:${WATCOM_DIR}/h/os2"
            export EDPATH="${WATCOM_DIR}/eddat"
            export PATH="${WATCOM_DIR}/binl64:${WATCOM_DIR}/binl:${PATH}"
            cd "${ROOT_DIR}/ports/os2"
            wmake -h -f makefile.os2 clean </dev/null >/dev/null 2>&1 || true
        )
        OS2_BUILT=0
        package_zip "os2"
        PACKAGED+=("oyknode-${VER}-os2.zip")
    else
        SKIPPED+=("os2 (OpenWatcom OS/2 compiler/headers not found)")
    fi
fi

# 3b. OpenVMS VAX Console + DECwindows Motif (OYK_CONSOLE.EXE + OYK_MOTIF.EXE)
if target_requested "vax"; then
    if [[ "${HAS_VAX}" -eq 1 ]]; then
        echo "Building OpenVMS VAX console & DECwindows Motif targets (${OYK_VMS_HOST})..."
        VAX_OUT="${TMP_WORK}/vax-bin"
        mkdir -p "${VAX_OUT}"
        python3 - "${ROOT_DIR}" "${VAX_OUT}" <<'PY'
import ftplib
import io
import os
import socket
import sys
import time

root_dir, out_dir = sys.argv[1:3]
vms_host = os.environ["OYK_VMS_HOST"]
vms_user = os.environ["OYK_VMS_USER"]
vms_pass = os.environ["OYK_VMS_PASS"]
work_dir = os.environ.get("OYK_VMS_WORK_DIR", "[.OYK.PORTS.OPENVMS]")

upload_dirs = [
    ("ports/compat", "oyk/ports/compat", ("oyk_meta.h",)),
    ("ports/sysv", "oyk/ports/sysv", (".c", ".h")),
    ("ports/openvms", "oyk/ports/openvms", (".c", ".h", ".mms", ".opt", ".com")),
]

ftp = ftplib.FTP(vms_host, timeout=30)
ftp.login(vms_user, vms_pass)
home_pwd = ftp.pwd()
for local_sub, rdir, exts in upload_dirs:
    ftp.cwd(home_pwd)
    for seg in rdir.split("/"):
        try:
            ftp.cwd(seg)
        except ftplib.error_perm:
            ftp.mkd(seg)
            ftp.cwd(seg)
    src_dir = os.path.join(root_dir, local_sub)
    for fname in sorted(os.listdir(src_dir)):
        if not fname.lower().endswith(exts):
            continue
        local_path = os.path.join(src_dir, fname)
        if not os.path.isfile(local_path):
            continue
        with open(local_path, "rb") as fh:
            lines = fh.read().decode("utf-8").splitlines()
        payload = ("\r\n".join(lines) + "\r\n").encode("ascii", errors="replace")
        ftp.storlines(f"STOR {fname}", io.BytesIO(payload))
ftp.quit()

class VmsTelnet:
    IAC, DONT, DO, WONT, WILL, SB, SE = 255, 254, 253, 252, 251, 250, 240
    def __init__(self, host, port=23, timeout=15):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(0.25)
    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass
    def _strip_iac(self, data):
        out = bytearray()
        i, n = 0, len(data)
        while i < n:
            b = data[i]
            if b == self.IAC and i + 1 < n:
                cmd = data[i + 1]
                if cmd in (self.DO, self.DONT, self.WILL, self.WONT) and i + 2 < n:
                    opt = data[i + 2]
                    if cmd == self.DO:
                        self.sock.sendall(bytes([self.IAC, self.WONT, opt]))
                    elif cmd == self.WILL:
                        self.sock.sendall(bytes([self.IAC, self.DONT, opt]))
                    i += 3
                    continue
                if cmd == self.SB:
                    j = i + 2
                    while j + 1 < n and not (data[j] == self.IAC and data[j + 1] == self.SE):
                        j += 1
                    i = j + 2
                    continue
                i += 2
                continue
            out.append(b)
            i += 1
        return bytes(out)
    def read_until(self, patterns, timeout=30.0):
        acc = ""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                raw = self.sock.recv(4096)
                chunk = self._strip_iac(raw).decode("latin-1", errors="replace") if raw else ""
            except socket.timeout:
                chunk = ""
            if chunk:
                acc += chunk
                for p in patterns:
                    if p in acc:
                        return acc
            else:
                time.sleep(0.05)
        raise TimeoutError(f"Timed out waiting for {patterns}; got tail={acc[-400:]!r}")
    def send_line(self, line):
        self.sock.sendall((line + "\r\n").encode("ascii"))

tn = VmsTelnet(vms_host)
try:
    tn.read_until(["Username:"], timeout=20)
    tn.send_line(vms_user)
    tn.read_until(["Password:"], timeout=20)
    tn.send_line(vms_pass)
    tn.read_until(["$ "], timeout=25)
    tn.send_line("SET TERMINAL/NOWRAP/WIDTH=132/NOPAGE/NOBROADCAST")
    tn.read_until(["$ "], timeout=10)
    tn.send_line(f"SET DEFAULT {work_dir}")
    tn.read_until(["$ "], timeout=10)
    tn.send_line("DELETE *.OBJ;*,OYK_CONSOLE.EXE;*,OYK_MOTIF.EXE;*")
    tn.read_until(["$ "], timeout=25)
    for target_exe in ("OYK_CONSOLE.EXE", "OYK_MOTIF.EXE"):
        tn.send_line(f"MMS /MACRO=(ARCH=VAX) {target_exe}")
        out = tn.read_until(["$ "], timeout=180)
        if any(err in out for err in ("%MMS-F-", "%CC-E-", "%CC-F-", "%LINK-F-", "%LINK-E-")):
            raise RuntimeError(f"OpenVMS MMS build failed for {target_exe}:\n{out}")
    tn.send_line("LOGOUT")
finally:
    tn.close()

ftp = ftplib.FTP(vms_host, timeout=30)
ftp.login(vms_user, vms_pass)
ftp.cwd(home_pwd)
ftp.cwd("oyk/ports/openvms")
for exe_name in ("OYK_CONSOLE.EXE", "OYK_MOTIF.EXE"):
    with open(os.path.join(out_dir, exe_name), "wb") as out_fh:
        ftp.retrbinary(f"RETR {exe_name}", out_fh.write)
ftp.quit()
PY
        st="$(stage_binary_tree "vax" "openvms_motif")"
        cp "${ROOT_DIR}/ports/openvms/README.md" "${st}/OPENVMS-README.md"
        cp "${VAX_OUT}/OYK_CONSOLE.EXE" "${VAX_OUT}/OYK_MOTIF.EXE" "${st}/"
        package_zip "vax"
        PACKAGED+=("oyknode-${VER}-vax.zip")
    else
        SKIPPED+=("vax (set OYK_VMS_HOST, OYK_VMS_USER, and OYK_VMS_PASS to build OpenVMS VAX executables)")
    fi
fi

# 4. Teensy 4.1 / TinyTMUX
if target_requested "teensy41"; then
    if [[ "${HAS_TEENSY}" -eq 1 ]]; then
        echo "Building Teensy 4.1 / TinyTMUX firmware..."
        BUILD_T41="${TMP_WORK}/build-t41"
        T41_ARGS=("-DARDUINO_DIR=${ARDUINO_FOUND}")
        if [[ -d "${ROOT_DIR}/build-t41/_deps/qnethernet-src" ]]; then
            T41_ARGS+=("-DQNETHERNET_DIR=${ROOT_DIR}/build-t41/_deps/qnethernet-src")
        fi
        cmake -S "${ROOT_DIR}/ports/tinytmux" -B "${BUILD_T41}" "${T41_ARGS[@]}" >/dev/null
        cmake --build "${BUILD_T41}" -j
        st="$(stage_binary_tree "teensy41" "vt100")"
        cp "${ROOT_DIR}/ports/tinytmux/README.md" "${st}/TINYTMUX-README.md"
        cp "${BUILD_T41}/oyk-tinytmux.hex" "${st}/"
        package_zip "teensy41"
        PACKAGED+=("oyknode-${VER}-teensy41.zip")
    else
        SKIPPED+=("teensy41 (Arduino / Teensyduino toolchain not found)")
    fi
fi

# 4b. Grouped Raspberry Pi Pico & ClockworkPi PicoCalc UF2s
PICO_CMAKE_BIN="$(command -v cmake || true)"
for pc in "${HOME}"/.pico-sdk/cmake/*/bin/cmake; do
    [[ -x "${pc}" ]] && PICO_CMAKE_BIN="${pc}" && break
done
PICO_NINJA_ARG=()
for pn in "${HOME}"/.pico-sdk/ninja/*/ninja; do
    [[ -x "${pn}" ]] && PICO_NINJA_ARG=("-G" "Ninja" "-DCMAKE_MAKE_PROGRAM=${pn}") && break
done

if target_requested "pico"; then
    if [[ "${HAS_PICO}" -eq 1 && -n "${PICO_CMAKE_BIN}" ]]; then
        st="$(stage_binary_tree "pico" "picocalc,picoterm")"
        cp "${ROOT_DIR}/ports/pico/node_pico.cfg" "${st}/configs/"
        cp "${ROOT_DIR}/ports/pico/README.md" "${st}/PICO-README.md"
        for pico_board in pico_w pico2_w waveshare_core2350b pimoroni_pga2350 picocalc_pico picocalc_pico_w picocalc_pico2 picocalc_pico2_w picoterm_pico picoterm_pico_w picoterm_pico2 picoterm_pico2_w; do
            echo "Building Raspberry Pi Pico / PicoCalc firmware (${pico_board})..."
            BUILD_PICO="${TMP_WORK}/build-${pico_board}"
            "${PICO_CMAKE_BIN}" -S "${ROOT_DIR}/ports/pico" -B "${BUILD_PICO}" \
                "${PICO_NINJA_ARG[@]}" \
                "-DPICO_BOARD=${pico_board}" \
                "-DPICO_SDK_PATH=${PICO_SDK_FOUND}" >/dev/null
            "${PICO_CMAKE_BIN}" --build "${BUILD_PICO}" -j
            cp "${BUILD_PICO}/oyk-pico-${pico_board}.uf2" "${st}/"
        done
        package_zip "pico"
        PACKAGED+=("oyknode-${VER}-pico.zip")
    else
        SKIPPED+=("pico (Pico SDK or arm-none-eabi-gcc not found)")
    fi
fi

# 4b2. ESP32-C6 (M5Stack Unit C6L)
if target_requested "esp32c6"; then
    if [[ "${HAS_ESP32C6}" -eq 1 ]]; then
        echo "Building ESP32-C6 (M5Stack Unit C6L) firmware..."
        BUILD_ESP32="${TMP_WORK}/build-esp32c6"
        (
            if [[ -z "${IDF_TOOLS_PATH:-}" && -d "${HOME}/opt/espressif" ]]; then
                export IDF_TOOLS_PATH="${HOME}/opt/espressif"
            fi
            set +u
            # shellcheck disable=SC1090
            source "${ESP_IDF_DIR}/export.sh" >/dev/null 2>&1
            set -u
            idf.py -C "${ROOT_DIR}/ports/esp32c6" -B "${BUILD_ESP32}" \
                -DSDKCONFIG="${BUILD_ESP32}/sdkconfig" \
                set-target esp32c6 build
            if ! idf.py -C "${ROOT_DIR}/ports/esp32c6" -B "${BUILD_ESP32}" \
                    -DSDKCONFIG="${BUILD_ESP32}/sdkconfig" \
                    merge-bin -o "${BUILD_ESP32}/oyk-esp32c6-unit_c6l-merged.bin"; then
                (cd "${BUILD_ESP32}" && esptool.py --chip esp32c6 merge_bin -o oyk-esp32c6-unit_c6l-merged.bin @flash_args)
            fi
        )
        st="$(stage_binary_tree "esp32c6" "vt100")"
        cp "${ROOT_DIR}/ports/esp32c6/node_esp32c6.cfg" "${st}/configs/"
        cp "${ROOT_DIR}/ports/esp32c6/README.md" "${st}/ESP32C6-README.md"
        cp "${BUILD_ESP32}/oyk-esp32c6-unit_c6l-merged.bin" \
           "${BUILD_ESP32}/oyk-esp32c6-unit_c6l.bin" \
           "${BUILD_ESP32}/flash_args" "${st}/"
        mkdir -p "${st}/bootloader" "${st}/partition_table"
        cp "${BUILD_ESP32}/bootloader/bootloader.bin" "${st}/bootloader/"
        cp "${BUILD_ESP32}/partition_table/partition-table.bin" "${st}/partition_table/"
        package_zip "esp32c6"
        PACKAGED+=("oyknode-${VER}-esp32c6.zip")
    else
        SKIPPED+=("esp32c6 (ESP-IDF not found in ${ESP_IDF_DIR})")
    fi
fi

# 4c. Classic Macintosh (System 6.0.8 - Mac OS 9.2.2 Fat Binary via Retro68)
RETRO68_DIR="${RETRO68_PREFIX:-${HOME}/opt/Retro68}"
if target_requested "macclassic"; then
    if [[ -x "${RETRO68_DIR}/bin/m68k-apple-macos-g++" && -x "${RETRO68_DIR}/bin/powerpc-apple-macos-g++" ]]; then
        echo "Building Classic Macintosh 68k + PowerPC Fat Binary..."
        BUILD_MC="${TMP_WORK}/build-macclassic"
        make -C "${ROOT_DIR}/ports/macclassic" RETRO68_PREFIX="${RETRO68_DIR}" BUILD_DIR="${BUILD_MC}" all >/dev/null
        st="$(stage_binary_tree "macclassic" "macclassic_bw,macclassic_color")"
        cp "${ROOT_DIR}/ports/macclassic/README.md" "${st}/MACCLASSIC-README.md"
        cp "${BUILD_MC}/OYKNode-Fat.bin" "${BUILD_MC}/OYKNode-Fat.dsk" "${st}/"
        package_zip "macclassic"
        PACKAGED+=("oyknode-${VER}-macclassic.zip")
    else
        SKIPPED+=("macclassic (Retro68 toolchain not found in ${RETRO68_DIR})")
    fi
fi

# 4d. Apple IIGS GS/OS (65C816 S16 via vbcc)
VBCC_DIR="${VBCC:-${HOME}/opt/vbcc}"
if target_requested "gsos"; then
    if [[ -x "${VBCC_DIR}/bin/vc" ]]; then
        echo "Building Apple IIGS GS/OS 65C816 S16 binary..."
        BUILD_GS="${TMP_WORK}/build-gsos"
        make -C "${ROOT_DIR}/ports/gsos" VBCC_PREFIX="${VBCC_DIR}" BUILD_DIR="${BUILD_GS}" all >/dev/null
        st="$(stage_binary_tree "gsos" "gsos")"
        cp "${ROOT_DIR}/ports/gsos/README.md" "${st}/GSOS-README.md"
        cp "${BUILD_GS}/OYKNODE.SYS16" "${st}/"
        package_zip "gsos"
        PACKAGED+=("oyknode-${VER}-gsos.zip")
    else
        SKIPPED+=("gsos (vbcc 65816 toolchain not found in ${VBCC_DIR})")
    fi
fi

# 4e. Amiga Workbench (m68k OS 3.1/2.04/1.3 + AROS via amiga-gcc)
AMIGA_GCC_DIR="${AMIGA_GCC_PREFIX:-${HOME}/opt/amiga-gcc}"
if target_requested "amiga"; then
    if [[ -x "${AMIGA_GCC_DIR}/bin/m68k-amigaos-g++" ]]; then
        echo "Building Amiga Workbench 68k binary..."
        BUILD_AM="${TMP_WORK}/build-amiga"
        make -C "${ROOT_DIR}/ports/amiga" AMIGA_GCC_PREFIX="${AMIGA_GCC_DIR}" BUILD_DIR="${BUILD_AM}" all >/dev/null
        st="$(stage_binary_tree "amiga" "amiga")"
        cp "${ROOT_DIR}/ports/amiga/README.md" "${st}/AMIGA-README.md"
        cp "${BUILD_AM}/OYKNode" "${BUILD_AM}/OYKNode.info" "${st}/"
        package_zip "amiga"
        PACKAGED+=("oyknode-${VER}-amiga.zip")
    else
        SKIPPED+=("amiga (m68k-amigaos-g++ toolchain not found in ${AMIGA_GCC_DIR})")
    fi
fi

# 4f. Atari ST / TT GEM (m68k via m68k-atari-mintelf-g++)
MINTELF_DIR="${MINTELF_PREFIX:-${HOME}/opt/mintelf}"
if target_requested "atarist"; then
    if [[ -x "${MINTELF_DIR}/usr/bin/m68k-atari-mintelf-g++" ]]; then
        echo "Building Atari ST GEM 68k binary..."
        BUILD_AT="${TMP_WORK}/build-atarist"
        make -C "${ROOT_DIR}/ports/atarist" MINTELF_PREFIX="${MINTELF_DIR}" BUILD_DIR="${BUILD_AT}" all >/dev/null
        st="$(stage_binary_tree "atarist" "atarist_mono,atarist_color")"
        cp "${ROOT_DIR}/ports/atarist/README.md" "${st}/ATARIST-README.md"
        cp "${BUILD_AT}/OYKNODE.PRG" "${st}/"
        package_zip "atarist"
        PACKAGED+=("oyknode-${VER}-atarist.zip")
    else
        SKIPPED+=("atarist (m68k-atari-mintelf-g++ toolchain not found in ${MINTELF_DIR})")
    fi
fi

# 5. Android (Play Store & Sideload flavors, packaged when ports/android is present and signed)
APKSIGNER_BIN=""
if [[ "${HAS_ANDROID}" -eq 1 ]]; then
    for cand in $(printf '%s\n' "${ANDROID_SDK}"/build-tools/*/apksigner 2>/dev/null | sort -V); do
        if [[ -x "${cand}" ]]; then
            APKSIGNER_BIN="${cand}"
        fi
    done
fi

build_android_release_target() {
    local target_name="$1"
    local gradle_flavor="$2"
    local output_flavor="$3"
    local apk_suffix="$4"

    target_requested "${target_name}" || return 0
    if [[ "${HAS_ANDROID}" -ne 1 ]]; then
        SKIPPED+=("${target_name} (ports/android or Android SDK not available)")
        return 0
    fi
    if [[ -z "${OYK_ANDROID_KEYSTORE:-}" || ! -f "${OYK_ANDROID_KEYSTORE}" ]]; then
        SKIPPED+=("${target_name} (OYK_ANDROID_KEYSTORE not set; refusing to package unsigned APK)")
        return 0
    fi

    local apk_dir="${ROOT_DIR}/ports/android/app/build/outputs/apk/${output_flavor}/release"
    local apk_path="${apk_dir}/app-${output_flavor}-release.apk"
    rm -f "${apk_dir}"/*.apk

    echo "Building signed Android ${gradle_flavor} release APK..."
    (cd "${ROOT_DIR}/ports/android" && ANDROID_HOME="${ANDROID_SDK}" ./gradlew ":app:assemble${gradle_flavor}Release" --no-daemon)
    if [[ ! -f "${apk_path}" ]]; then
        echo "ERROR: Expected signed APK not found at ${apk_path} (check OYK_ANDROID_KEYSTORE* env vars)." >&2
        return 1
    fi
    if [[ -x "${APKSIGNER_BIN}" ]]; then
        "${APKSIGNER_BIN}" verify --min-sdk-version 26 "${apk_path}"
    fi

    local st
    st="$(stage_binary_tree "${target_name}" "android")"
    cp "${apk_path}" "${st}/oyknode-${VER}-${apk_suffix}.apk"
    package_zip "${target_name}"
    PACKAGED+=("oyknode-${VER}-${target_name}.zip")
}

build_android_release_target "android-playstore" "PlayStore" "playStore" "playstore"
build_android_release_target "android-sideload"  "Sideload"  "sideload"  "sideload"

# 6. Source release archives matching GitHub tagged release layout (oyk-node-<ver>/)
if [[ "${SKIP_SRC}" -eq 0 ]]; then
    echo "Packaging source release archives..."
    SRC_TGZ="oyknode-${VER}-src.tar.gz"
    SRC_ZIP="oyknode-${VER}-src.zip"
    rm -f "${OUT_DIR}/${SRC_TGZ}" "${OUT_DIR}/${SRC_ZIP}"

    if [[ "${IS_DIRTY}" -eq 0 ]]; then
        git -C "${ROOT_DIR}" archive --format=tar.gz --prefix="oyk-node-${VER}/" HEAD > "${OUT_DIR}/${SRC_TGZ}"
        git -C "${ROOT_DIR}" archive --format=zip    --prefix="oyk-node-${VER}/" HEAD > "${OUT_DIR}/${SRC_ZIP}"
    else
        SRC_STAGE="${TMP_WORK}/src-stage"
        mkdir -p "${SRC_STAGE}/oyk-node-${VER}"
        (
            cd "${ROOT_DIR}"
            git ls-files -z --cached --others --exclude-standard | \
                tar --null -T - -cf - | \
                tar -xf - -C "${SRC_STAGE}/oyk-node-${VER}"
        )
        rm -rf "${SRC_STAGE}/oyk-node-${VER}/dist" \
               "${SRC_STAGE}/oyk-node-${VER}/build" \
               "${SRC_STAGE}/oyk-node-${VER}/build-t41" \
               "${SRC_STAGE}/oyk-node-${VER}/build-pico"* \
               "${SRC_STAGE}/oyk-node-${VER}/ports/android/.gradle" \
               "${SRC_STAGE}/oyk-node-${VER}/ports/android/local.properties" \
               "${SRC_STAGE}/oyk-node-${VER}/ports/android/build" \
               "${SRC_STAGE}/oyk-node-${VER}/ports/android/app/build" \
               "${SRC_STAGE}/oyk-node-${VER}/ports/android/app/.cxx" \
               "${SRC_STAGE}/oyk-node-${VER}/ports/dos/LOGS"
        tar -C "${SRC_STAGE}" -czf "${OUT_DIR}/${SRC_TGZ}" "oyk-node-${VER}"
        (cd "${SRC_STAGE}" && zip -qr "${OUT_DIR}/${SRC_ZIP}" "oyk-node-${VER}")
    fi
    PACKAGED+=("${SRC_TGZ}" "${SRC_ZIP}")
    echo "  -> Packaged ${SRC_TGZ}"
    echo "  -> Packaged ${SRC_ZIP}"
fi

# 7. Generate SHA256SUMS
if [[ ${#PACKAGED[@]} -gt 0 ]]; then
    (
        cd "${OUT_DIR}"
        rm -f SHA256SUMS
        sha256sum oyknode-"${VER}"-* > SHA256SUMS
    )
    echo "Generated ${OUT_DIR}/SHA256SUMS"
fi

echo ""
echo "Summary:"
echo "  Packaged (${#PACKAGED[@]}): ${PACKAGED[*]:-none}"
if [[ ${#SKIPPED[@]} -gt 0 ]]; then
    echo "  Skipped  (${#SKIPPED[@]}):"
    for s in "${SKIPPED[@]}"; do
        echo "    - ${s}"
    done
fi
