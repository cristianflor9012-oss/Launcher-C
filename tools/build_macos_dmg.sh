#!/usr/bin/env bash
set -euo pipefail

# Build self-contained "C Launcher.app" and pack into "build/dist/C_Launcher-macOS.dmg".
# Stages and signs in /tmp to avoid iCloud Drive / Finder extended attribute detritus.
# Usage:
#   ./tools/build_macos_dmg.sh                 # Clean public DMG (extracts user's .minecraft on first run)
#   ./tools/build_macos_dmg.sh --with-resources # Personal standalone DMG including local ./resources/

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="/opt/homebrew/bin:$PATH"

INCLUDE_RESOURCES=0
for arg in "$@"; do
    case "$arg" in
        --with-resources) INCLUDE_RESOURCES=1 ;;
    esac
done

echo "[dmg] Generating crisp app icons..."
python3 "${ROOT_DIR}/tools/generate_icons.py"

BUILD_DIR="${ROOT_DIR}/build-release"
DIST_DIR="${ROOT_DIR}/build/dist"
mkdir -p "$DIST_DIR"

DMG_OUT="${DIST_DIR}/C_Launcher-macOS.dmg"
if [[ "$INCLUDE_RESOURCES" -eq 1 ]]; then
    DMG_OUT="${DIST_DIR}/C_Launcher-macOS-Standalone.dmg"
fi

echo "[dmg] Configuring and building Release binaries..."
cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR" -j8 --target MinecraftXtra CLauncher

STAGE_ROOT="$(mktemp -d /tmp/clauncher_dmg_XXXXXX)"
trap 'rm -rf "$STAGE_ROOT"' EXIT

APP_DIR="${STAGE_ROOT}/C Launcher.app"
DMG_STAGING="${STAGE_ROOT}/dmg_staging"
mkdir -p "${APP_DIR}/Contents/MacOS" "${APP_DIR}/Contents/Resources" "${APP_DIR}/Contents/Frameworks"

cp -X "${BUILD_DIR}/C Launcher" "${APP_DIR}/Contents/MacOS/C Launcher"
cp -X "${BUILD_DIR}/MinecraftXtra" "${APP_DIR}/Contents/MacOS/MinecraftXtra"
cp -X "${ROOT_DIR}/tools/assets/C_Launcher.icns" "${APP_DIR}/Contents/Resources/C_Launcher.icns"
chmod +x "${APP_DIR}/Contents/MacOS/C Launcher" "${APP_DIR}/Contents/MacOS/MinecraftXtra"

if [[ "$INCLUDE_RESOURCES" -eq 1 ]]; then
    if [[ -d "${ROOT_DIR}/resources/assets/minecraft" && -d "${ROOT_DIR}/resources/data/minecraft" ]]; then
        echo "[dmg] Bundling local ./resources into C Launcher.app/Contents/Resources/resources..."
        ditto --norsrc "${ROOT_DIR}/resources" "${APP_DIR}/Contents/Resources/resources"
    else
        echo "[dmg] ERROR: --with-resources specified, but ${ROOT_DIR}/resources is incomplete."
        exit 1
    fi
fi

cat > "${APP_DIR}/Contents/Info.plist" << 'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleDevelopmentRegion</key>
    <string>es</string>
    <key>CFBundleExecutable</key>
    <string>C Launcher</string>
    <key>CFBundleIconFile</key>
    <string>C_Launcher.icns</string>
    <key>CFBundleIdentifier</key>
    <string>com.ponstudios.clauncher</string>
    <key>CFBundleInfoDictionaryVersion</key>
    <string>6.0</string>
    <key>CFBundleName</key>
    <string>C Launcher</string>
    <key>CFBundleDisplayName</key>
    <string>C Launcher</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>1.0.0</string>
    <key>CFBundleVersion</key>
    <string>1.0.0</string>
    <key>LSMinimumSystemVersion</key>
    <string>12.0</string>
    <key>NSHighResolutionCapable</key>
    <true/>
</dict>
</plist>
EOF

echo "[dmg] Collecting and copying third-party Homebrew dynamic libraries..."
python3 - "${APP_DIR}/Contents/MacOS/C Launcher" "${APP_DIR}/Contents/MacOS/MinecraftXtra" "${APP_DIR}/Contents/Frameworks" << 'PYEOF'
import os
import shutil
import subprocess
import sys
from pathlib import Path

bins = [Path(p) for p in sys.argv[1:-1]]
fw_dir = Path(sys.argv[-1])

def get_deps(path: Path) -> list[str]:
    out = subprocess.check_output(["otool", "-L", str(path)], text=True)
    deps = []
    for line in out.splitlines()[1:]:
        line = line.strip()
        if not line:
            continue
        dep = line.split(" (", 1)[0]
        deps.append(dep)
    return deps

seen = set()
queue = list(bins)
copied_dylibs: list[Path] = []

while queue:
    cur = queue.pop(0)
    for dep in get_deps(cur):
        resolved = None
        if dep.startswith("/opt/homebrew/") or dep.startswith("/usr/local/"):
            resolved = Path(dep)
        elif dep.startswith("@loader_path/") and cur.parent != bins[0].parent:
            # Resolve relative to the original symlinked Homebrew file if recorded
            pass
        if resolved and resolved.exists():
            dst = fw_dir / resolved.name
            if dst.name not in seen:
                seen.add(dst.name)
                shutil.copyfile(resolved, dst)
                os.chmod(dst, 0o755)
                copied_dylibs.append(dst)
                # Follow transitive deps from original Homebrew path
                for tdep in get_deps(resolved):
                    if tdep.startswith("/opt/homebrew/") or tdep.startswith("/usr/local/"):
                        tp = Path(tdep)
                        if tp.exists() and tp.name not in seen:
                            queue.append(resolved)
                            break

# Re-scan all copied dylibs for any remaining @loader_path Homebrew neighbors
for d in list(copied_dylibs):
    for dep in get_deps(d):
        if dep.startswith("@loader_path/"):
            bname = dep.split("/", 1)[1]
            # Find in /opt/homebrew
            for root_prefix in (Path("/opt/homebrew/opt"), Path("/opt/homebrew/lib"), Path("/usr/local/opt"), Path("/usr/local/lib")):
                matches = list(root_prefix.glob(f"*/lib/{bname}")) if root_prefix.name == "opt" else [root_prefix / bname]
                matches = [m for m in matches if m.is_file()]
                if matches and bname not in seen:
                    seen.add(bname)
                    dst = fw_dir / bname
                    shutil.copyfile(matches[0], dst)
                    os.chmod(dst, 0o755)
                    copied_dylibs.append(dst)
                    break

def run_int(args: list[str]):
    subprocess.check_call(["install_name_tool"] + args)

for b in bins:
    run_int(["-add_rpath", "@executable_path/../Frameworks", str(b)])
    for dep in get_deps(b):
        if dep.startswith("/opt/homebrew/") or dep.startswith("/usr/local/"):
            bname = os.path.basename(dep)
            run_int(["-change", dep, f"@executable_path/../Frameworks/{bname}", str(b)])

for d in copied_dylibs:
    run_int(["-id", f"@rpath/{d.name}", str(d)])
    for dep in get_deps(d):
        if dep.startswith("/opt/homebrew/") or dep.startswith("/usr/local/") or dep.startswith("@executable_path/"):
            bname = os.path.basename(dep)
            if (fw_dir / bname).is_file():
                run_int(["-change", dep, f"@loader_path/{bname}", str(d)])

# Verify zero external Homebrew/usr/local references remain
for target in bins + copied_dylibs:
    for dep in get_deps(target):
        if dep.startswith("/opt/homebrew/") or dep.startswith("/usr/local/"):
            raise RuntimeError(f"Unbundled dependency left in {target.name}: {dep}")
print(f"[dmg] Bundled {len(copied_dylibs)} framework dylibs cleanly with zero /opt/homebrew leaks.")
PYEOF

echo "[dmg] Stripping Finder extended attributes and ad-hoc signing..."
xattr -cr "$APP_DIR"
codesign --force --deep --sign - "$APP_DIR"
codesign --verify --deep --strict "$APP_DIR"

echo "[dmg] Creating DMG image: ${DMG_OUT}"
rm -f "$DMG_OUT"
mkdir -p "$DMG_STAGING"
cp -R "$APP_DIR" "${DMG_STAGING}/C Launcher.app"
ln -s /Applications "${DMG_STAGING}/Applications"

hdiutil create -volname "C Launcher" \
    -srcfolder "$DMG_STAGING" \
    -ov -format UDZO \
    "$DMG_OUT"

# Also place verified clean signed copy inside build/dist/C Launcher.app
rm -rf "${DIST_DIR}/C Launcher.app"
ditto --norsrc "$APP_DIR" "${DIST_DIR}/C Launcher.app"

if [[ -z "${CI:-}" && -d "${ROOT_DIR}/resources/assets/minecraft" ]]; then
    echo "[dmg] Testing launched binaries inside staged .app bundle..."
    "${APP_DIR}/Contents/MacOS/C Launcher" --test
    "${APP_DIR}/Contents/MacOS/MinecraftXtra" --test
else
    echo "[dmg] Skipping GUI smoke tests (headless CI or missing extracted ./resources)."
fi

echo "[dmg] Done!"
ls -lh "$DMG_OUT"
