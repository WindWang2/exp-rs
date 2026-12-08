#!/bin/bash
# build-appimage.sh — Linux AppImage build (D7-era base, hardened by F19).
#
# F19 changes vs the legacy version:
#   * linuxdeploy + qt plugin are PINNED to fixed release tags and verified
#     against packaging/appimage-tool-checksums.txt through
#     packaging/appimage_toolchain.sh — the old '-continuous' download made
#     builds non-reproducible and unverifiable. The build fails closed while
#     hashes are PENDING; a maintainer records them once (see the checksums
#     file header), after which downloads and --tools-dir provisioning are
#     both hash-verified.
#   * the full PROJ share ships dereferenced (cp -RL), not just proj.db —
#     missing grid files otherwise push coordinate ops toward network
#     fallbacks the offline contract forbids.
#   * the AppDir payload gets a canonical /2 manifest (components + compat),
#     verified through scripts/verify_bundle_manifest.py before packaging —
#     the same verify authority as the offline lab bundle.
#   * build parallelism defaults to 2 (repo envelope; override with
#     SICNU_BUILD_PARALLEL_LEVEL), never nproc.
#
# usage: build-appimage.sh [--tools-dir DIR] [--max-mb N]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$PROJECT_DIR/build-appimage"
APPDIR="$BUILD_DIR/AppDir"

# shellcheck source=appimage_toolchain.sh
source "$SCRIPT_DIR/appimage_toolchain.sh"

# #1748: the original 1-alpha-20240109 pin no longer exists upstream (404),
# so every fetch failed closed on the PENDING checksums. Repinned to the
# newest 1-alpha tags per tool (they release independently) with recorded
# sha256s in appimage-tool-checksums.txt.
LINUXDEPLOY_TAG="1-alpha-20251107-1"
LINUXDEPLOY_QT_TAG="1-alpha-20250213-1"
LINUXDEPLOY_URL="https://github.com/linuxdeploy/linuxdeploy/releases/download/${LINUXDEPLOY_TAG}/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_QT_URL="https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/${LINUXDEPLOY_QT_TAG}/linuxdeploy-plugin-qt-x86_64.AppImage"
MAX_MB=900

usage() { sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
while [ $# -gt 0 ]; do
  case "$1" in
    --tools-dir) [ $# -ge 2 ] || usage; export APPIMAGE_TOOLS_DIR=$2; shift 2 ;;
    --max-mb)    [ $# -ge 2 ] || usage; MAX_MB=$2; shift 2 ;;
    -h|--help)   usage ;;
    *) echo "build-appimage: unknown option: $1" >&2; exit 2 ;;
  esac
done

echo "=== Building SICNU GEO RS AppImage ==="

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

cd "$BUILD_DIR"
cmake "$PROJECT_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DENABLE_TESTS=OFF
make -j"${SICNU_BUILD_PARALLEL_LEVEL:-2}"

# CMake installs fonts, icons and both themes. Copying resources/icons again
# would overwrite the installed directory with the source-tree symlink.
make install DESTDIR="$APPDIR"

mkdir -p "$APPDIR/usr/share/sicnu_geo_rs/qgis_ref/resources"
for _sym in \
  "$PROJECT_DIR/refs/qgis/resources/symbology-style.xml" \
  "$PROJECT_DIR/qgis_ref/resources/symbology-style.xml"
do
  if [ -f "$_sym" ]; then
    cp "$_sym" "$APPDIR/usr/share/sicnu_geo_rs/qgis_ref/resources/"
    break
  fi
done

# Bundle OTB binaries (required — OTB is part of the application)
OTB_SOURCE="${OTB_INSTALL_DIR:-/opt/otb}"
if [ -d "$OTB_SOURCE/bin" ]; then
    echo "=== Bundling OTB from $OTB_SOURCE ==="
    # ToolPathManager recognizes a bundle root only through bin/otbcli and
    # configures applications from lib/otb/applications. Keep the AppImage
    # layout canonical instead of flattening the launchers into tools/otb.
    OTB_BUNDLE_DIR="$APPDIR/usr/tools/otb"
    mkdir -p "$OTB_BUNDLE_DIR/bin" "$OTB_BUNDLE_DIR/lib/otb/applications"
    cp -a "$OTB_SOURCE/bin/otbcli_"* "$OTB_BUNDLE_DIR/bin/" 2>/dev/null || true
    cp -a "$OTB_SOURCE/bin/otbcli" "$OTB_BUNDLE_DIR/bin/" 2>/dev/null || true
    cp -a "$OTB_SOURCE/bin/otbApplicationLauncherCommandLine" "$OTB_BUNDLE_DIR/bin/" 2>/dev/null || true
    cp -a "$OTB_SOURCE/otbenv.profile" "$OTB_BUNDLE_DIR/" 2>/dev/null || true
    # Copy OTB runtime libraries and application modules into the bundle root.
    cp -a "$OTB_SOURCE/lib/"*.so* "$OTB_BUNDLE_DIR/lib/" 2>/dev/null || true
    if [ -d "$OTB_SOURCE/lib/otb/applications" ]; then
        cp -a "$OTB_SOURCE/lib/otb/applications/." "$OTB_BUNDLE_DIR/lib/otb/applications/"
    fi
    # Copy OTB share (applications metadata)
    mkdir -p "$OTB_BUNDLE_DIR/share/otb"
    cp -a "$OTB_SOURCE/share/otb/"* "$OTB_BUNDLE_DIR/share/otb/" 2>/dev/null || true
    # The canonical layout is not optional: without bin/otbcli ToolPathManager
    # rejects the bundle root, and without application modules the launchers
    # have nothing to execute.
    if [ ! -e "$OTB_BUNDLE_DIR/bin/otbcli" ]; then
        echo "ERROR: OTB bundle is missing bin/otbcli after copying from $OTB_SOURCE." >&2
        exit 1
    fi
    if [ -z "$(find "$OTB_BUNDLE_DIR/lib/otb/applications" -mindepth 1 -print -quit 2>/dev/null)" ]; then
        echo "ERROR: OTB bundle has no lib/otb/applications modules after copying from $OTB_SOURCE." >&2
        exit 1
    fi
    # OTB is declared required above, so an empty copy is a FAILURE, not a
    # success. Every cp is `|| true` (a missing optional subdir must not abort
    # the whole copy), which means the previous unconditional
    # "OTB bundled successfully" was printed even when 0 files landed. Count
    # what actually arrived and refuse to claim success without evidence.
    otb_files=0
    for _d in "$OTB_BUNDLE_DIR/bin" "$OTB_BUNDLE_DIR/lib" "$OTB_BUNDLE_DIR/share/otb"; do
        [ -d "$_d" ] || continue
        _n=$(find "$_d" -type f 2>/dev/null | wc -l)
        otb_files=$((otb_files + _n))
    done
    if [ "$otb_files" -eq 0 ]; then
        echo "ERROR: OTB is required but 0 files were copied from $OTB_SOURCE." >&2
        echo "  expected: bin/otbcli_* + bin/otbcli, lib/*.so*, lib/otb/applications/*, share/otb/*" >&2
        exit 1
    fi
    echo "OTB bundled successfully ($otb_files files)"
else
    echo "WARNING: OTB not found at $OTB_SOURCE. Set OTB_INSTALL_DIR to bundle OTB."
    echo "  Example: OTB_INSTALL_DIR=/path/to/otb $0"
fi

# Bundle GDAL tools (optional — system GDAL is used by default)
GDAL_SOURCE="${GDAL_INSTALL_DIR:-}"
if [ -n "$GDAL_SOURCE" ] && [ -d "$GDAL_SOURCE/bin" ]; then
    echo "=== Bundling GDAL tools from $GDAL_SOURCE ==="
    mkdir -p "$APPDIR/usr/tools/gdal"
    for tool in gdal_translate gdalwarp gdalinfo gdalbuildvrt gdaldem gdal_grid gdal_rasterize ogr2ogr ogrinfo; do
        cp "$GDAL_SOURCE/bin/$tool" "$APPDIR/usr/tools/gdal/" 2>/dev/null || true
    done
    # GDAL is optional, so 0 files is not an error — but the message must state
    # what actually landed instead of asserting a bundled state.
    gdal_files=$(find "$APPDIR/usr/tools/gdal" -type f 2>/dev/null | wc -l)
    echo "GDAL tools bundled ($gdal_files files)"
fi

# Bundle PROJ data (F19: full share, dereferenced) for offline CRS transforms.
mkdir -p "$APPDIR/usr/share/proj"
proj_share=""
for c in /usr/share/proj /usr/local/share/proj; do
  [ -f "$c/proj.db" ] && proj_share=$c && break
done
if [ -z "$proj_share" ] && command -v gdal-config >/dev/null 2>&1; then
  gdal_data="$(gdal-config --datadir 2>/dev/null || true)"
  [ -f "${gdal_data%/gdal}/proj/proj.db" ] && proj_share="${gdal_data%/gdal}/proj"
fi
if [ -n "$proj_share" ]; then
  cp -RL "$proj_share/." "$APPDIR/usr/share/proj/"
  [ -f "$APPDIR/usr/share/proj/proj.db" ] \
    || { echo "build-appimage: proj.db missing after copy" >&2; exit 1; }
else
  echo "build-appimage: FATAL: proj share not found — install proj-data" >&2
  exit 1
fi

# Toolchain: pinned downloads (or --tools-dir pre-provision), hash-verified
# through packaging/appimage_toolchain.sh — fails closed on PENDING hashes.
LINUXDEPLOY="$BUILD_DIR/linuxdeploy-x86_64.AppImage"
LINUXDEPLOY_QT="$BUILD_DIR/linuxdeploy-plugin-qt-x86_64.AppImage"
fetch_tool "$LINUXDEPLOY" "$LINUXDEPLOY_URL" "linuxdeploy-x86_64.AppImage"
fetch_tool "$LINUXDEPLOY_QT" "$LINUXDEPLOY_QT_URL" "linuxdeploy-plugin-qt-x86_64.AppImage"

cd "$BUILD_DIR"
prepare_qt_plugins "$BUILD_DIR/qt-deploy" "$(sed -n 's/^Qt6_DIR:PATH=//p' CMakeCache.txt)"
QMAKE="$BUILD_DIR/qt-deploy/qmake" "$LINUXDEPLOY" \
    --appdir "$APPDIR" \
    --desktop-file "$PROJECT_DIR/packaging/sicnu_geo_rs.desktop" \
    --icon-file "$PROJECT_DIR/packaging/sicnu_geo_rs.svg" \
    --plugin qt
[[ -s "$APPDIR/usr/plugins/sqldrivers/libqsqlite.so" ]] \
    || { echo "build-appimage: required Qt SQLite driver was not deployed" >&2; exit 1; }

# appimagetool recreates this relative link from the desktop entry's Icon.
# Include the same link and icon bytes in the inventory before it is sealed.
cmp "$PROJECT_DIR/packaging/sicnu_geo_rs.svg" "$APPDIR/sicnu_geo_rs.svg"
ln -sfnT sicnu_geo_rs.svg "$APPDIR/.DirIcon"

# F19: describe the FINAL AppDir after linuxdeploy has installed AppRun and
# the Qt scaffolding, so the manifest cannot be stale relative to the payload.
echo "=== writing + verifying final AppDir payload manifest ==="
gdal_ver="$(gdal-config --version 2>/dev/null || true)"
proj_ver="$(pkg-config --modversion proj 2>/dev/null || true)"
python3 - "$APPDIR" "$MAX_MB" "$gdal_ver" "$proj_ver" <<'PY'
import hashlib, json, os, sys, datetime
appdir, ceiling, gdal_ver, proj_ver = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
files = []
for base, _dirs, names in os.walk(appdir):
    for n in names:
        p = os.path.join(base, n)
        rel = os.path.relpath(p, appdir).replace(os.sep, "/")
        if rel == "manifest.json":
            continue
        files.append({"path": rel,
                      "bytes": os.path.getsize(p),
                      "sha256": hashlib.sha256(open(p, "rb").read()).hexdigest()})
files.sort(key=lambda f: f["path"])
components = {}
if gdal_ver:
    components["gdal"] = {"version": gdal_ver, "source": "host"}
if proj_ver:
    components["proj"] = {"version": proj_ver, "source": "host"}
manifest = {
    "schema": "sicnu.offline_bundle/2",
    "bundle_version": "appimage-payload",
    "created_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
    "size_ceiling_mb": ceiling,
    "required": ["usr/bin/", "usr/share/proj/", "usr/share/sicnu_geo_rs/"],
    "files": files,
    "components": components,
    "compat": {"min_reader_schema": 1, "bundle_kind": "appimage-payload"},
}
with open(os.path.join(appdir, "manifest.json"), "w", encoding="utf-8") as fh:
    json.dump(manifest, fh, ensure_ascii=False, indent=2)
    fh.write("\n")
print(f"payload manifest: {len(files)} files")
PY
python3 "$PROJECT_DIR/scripts/verify_bundle_manifest.py" "$APPDIR"

# appimagetool otherwise downloads the latest Type 2 runtime, even with
# --tools-dir. Reuse the x86_64 runtime from the hash-verified AppImage.
extract_appimage_runtime "$LINUXDEPLOY" "$BUILD_DIR/appimage-runtime"
LDAI_RUNTIME_FILE="$BUILD_DIR/appimage-runtime" "$LINUXDEPLOY" --appdir "$APPDIR" --output appimage

echo "=== AppImage created in $BUILD_DIR ==="
ls -lh "$BUILD_DIR"/*.AppImage
