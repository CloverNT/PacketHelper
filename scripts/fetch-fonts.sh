#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="${PROJECT_DIR}/assets/fonts"
mkdir -p "${DEST}"

echo "== Downloading fonts into ${DEST} =="

api="https://api.github.com/repos/subframe7536/maple-font/releases/latest"
asset_ttf=$(curl -fsSL "${api}" | grep -oE '"browser_download_url": *"[^"]+"' | cut -d'"' -f4 \
    | grep -iE 'MapleMono-?CN-?Regular\.ttf$' | head -1 || true)
asset_zip=$(curl -fsSL "${api}" | grep -oE '"browser_download_url": *"[^"]+"' | cut -d'"' -f4 \
    | grep -iE 'MapleMono-?CN\.zip$|MapleMono-?CN-unhinted\.zip$' | head -1 || true)

if [[ -n "${asset_ttf}" ]]; then
    curl -fsSL "${asset_ttf}" -o "${DEST}/MapleMono-CN-Regular.ttf"
    echo "Downloaded MapleMono-CN-Regular.ttf"
elif [[ -n "${asset_zip}" ]]; then
    tmp="$(mktemp -d)"
    curl -fsSL "${asset_zip}" -o "${tmp}/cn.zip"
    unzip -o -j "${tmp}/cn.zip" '*Regular*.ttf' -d "${DEST}" >/dev/null 2>&1 || unzip -o -j "${tmp}/cn.zip" -d "${DEST}" >/dev/null
    find "${DEST}" -maxdepth 1 -iname 'MapleMono*CN*.ttf' ! -iname '*Regular*' -delete 2>/dev/null || true
    rm -rf "${tmp}"
    echo "Extracted MapleMono-CN-Regular.ttf"
else
    echo "Maple Mono CN asset not found in latest release. Download manually from:"
    echo "  https://github.com/subframe7536/maple-font/releases"
fi

echo ""
echo "MiSans requires manual download:"
echo "  1. Visit https://hyperos.mi.com/font and accept the font license"
echo "  2. Copy MiSans-Regular.ttf and MiSans-Medium.ttf into ${DEST}"
ls -la "${DEST}" 2>/dev/null || true
