#!/usr/bin/env bash
# build-macos.sh - Build Metal probe (and optionally CleanRoomDiag kext) on x86_64 macOS.
# MUST run on macOS with Xcode Command Line Tools. Output is x86_64 only.
# Does NOT download dependencies automatically; MacKernelSDK path comes from env MACKERNELSDK_DIR.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OUT="$ROOT/build/artifacts"
WITH_KEXT=0
SELF_TEST=0
EXPECT_ABSENT=0

while [ $# -gt 0 ]; do
  case "$1" in
    --with-kext) WITH_KEXT=1; shift ;;
    --self-test) SELF_TEST=1; shift ;;
    --expect-absent-target) EXPECT_ABSENT=1; shift ;;
    --out) OUT="$2"; shift 2 ;;
    *) echo "Unknown option: $1" >&2; exit 2 ;;
  esac
done

if [ "$(uname -s)" != "Darwin" ]; then
  echo "ERROR: This build script must run on macOS (Darwin). Status here: NOT COMPILED." >&2
  exit 2
fi

ARCH="$(uname -m)"
if [ "$ARCH" != "x86_64" ]; then
  echo "ERROR: Expected x86_64 host, got $ARCH (Intel kext target requires x86_64 toolchain output)." >&2
  exit 2
fi

mkdir -p "$OUT"
echo "=== Host toolchain ==="
sw_vers
clang --version
if command -v xcodebuild >/dev/null 2>&1; then xcodebuild -version; fi

SRC_METAL="$ROOT/tools/macos/metal_probe.m"
BIN_METAL="$OUT/metal_probe"

echo "=== Building metal_probe (x86_64) ==="
clang -arch x86_64 -O2 -fobjc-arc -mmacosx-version-min=12.1 -Wall -Wextra \
  "$SRC_METAL" -o "$BIN_METAL" \
  -framework Foundation -framework Metal -framework IOKit || { echo "metal_probe compile FAILED"; exit 1; }

codesign -s - --force "$BIN_METAL"
cp "$ROOT/tools/macos/collect-baseline.sh" "$OUT/collect-baseline.sh"
chmod +x "$OUT/collect-baseline.sh"
echo "metal_probe archs: $(lipo -archs "$BIN_METAL")"

SELF_TEST_NOTE="not run"
if [ "$SELF_TEST" -eq 1 ]; then
  set +e
  "$BIN_METAL" --list-only --out "$OUT/selftest" > "$OUT/selftest.log" 2>&1
  RC=$?
  :
  if [ "$EXPECT_ABSENT" -eq 1 ] && [ "$RC" -eq 2 ]; then
    SELF_TEST_NOTE="exit 2 as expected on non-target machine (target GPU absent; NOT an AT01 pass)"
  elif [ "$RC" -eq 0 ]; then
    SELF_TEST_NOTE="exit 0 (target matched uniquely in this environment)"
  else
    SELF_TEST_NOTE="unexpected exit code $RC"
    echo "Self-test failed: $SELF_TEST_NOTE" >&2
    exit "$RC"
  fi
  echo "Self-test: $SELF_TEST_NOTE"
fi

if [ "$WITH_KEXT" -eq 1 ]; then
  echo "=== Building CleanRoomDiag.kext ==="
  KSDK="${MACKERNELSDK_DIR:-}"
  if [ -z "$KSDK" ] || [ ! -f "$KSDK/Library/x86_64/libkmod.a" ] || [ ! -f "$KSDK/Headers/IOKit/IOService.h" ]; then
    echo "ERROR: Set MACKERNELSDK_DIR to a valid MacKernelSDK checkout (with Headers/ and Library/x86_64/libkmod.a)." >&2
    exit 3
  fi

  PLIST="$ROOT/src/cleanroom-diag/Info.plist"
  SRC_BUILD="$(/usr/libexec/PlistBuddy -c 'Print :IOKitPersonalities:CleanRoomDiagNavi24:TargetMacOSBuild' "$PLIST" 2>/dev/null)"
  TGT_BUILD="${TARGET_MACOS_BUILD:-$SRC_BUILD}"
  case "$TGT_BUILD" in
    SET_*|"") echo "ERROR: Set TargetMacOSBuild in $PLIST or pass TARGET_MACOS_BUILD env var." >&2; exit 3 ;;
  esac

  KBUNDLE="$OUT/CleanRoomDiag.kext/Contents"
  mkdir -p "$KBUNDLE/MacOS"
  cp "$PLIST" "$KBUNDLE/Info.plist"
  /usr/libexec/PlistBuddy -c 'Set :IOKitPersonalities:CleanRoomDiagNavi24:TargetMacOSBuild '"$TGT_BUILD" "$KBUNDLE/Info.plist"
  plutil -lint "$KBUNDLE/Info.plist"

  OBJ="$OUT/CleanRoomDiag.o"
  clang++ -arch x86_64 -target x86_64-apple-macos11.0 -mmacosx-version-min=11.0 \
    -mkernel -std=gnu++11 -fno-exceptions -fno-rtti -fno-builtin -fno-common -fno-stack-protector \
    -nostdlib -static -Wall -Wextra \
    -I"$KSDK/Headers" \
    -c "$ROOT/src/cleanroom-diag/CleanRoomDiag.cpp" -o "$OBJ" || { echo "kext compile FAILED"; exit 1; }

  # Link statically against libkmod.a per MacKernelSDK README.
  clang++ -arch x86_64 -target x86_64-apple-macos11.0 -nostdlib -static \
    -Wl,-kext "$OBJ" "$KSDK/Library/x86_64/libkmod.a" -o "$KBUNDLE/MacOS/CleanRoomDiag" \
    || { echo "kext link FAILED"; exit 1; }

  codesign -s - --force --deep "$OUT/CleanRoomDiag.kext"
  echo "kext archs: $(lipo -archs "$KBUNDLE/MacOS/CleanRoomDiag")"
  otool -hv "$KBUNDLE/MacOS/CleanRoomDiag" | head -n 5 || true
fi

echo "=== Writing manifest.json ==="
python3 - "$ROOT" "$OUT" "$WITH_KEXT" "$SELF_TEST_NOTE" <<'PYEOF'
import hashlib, json, os, platform, subprocess, sys, datetime

root, out, with_kext, self_test_note = sys.argv[1], sys.argv[2], sys.argv[3] == "1", sys.argv[4]

def sha256(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for chunk in iter(lambda: f.read(65536), b''):
            h.update(chunk)
    return h.hexdigest().upper()

def run(cmd):
    try:
        return subprocess.check_output(cmd, text=True, stderr=subprocess.STDOUT).strip()
    except Exception as e:
        return f"unavailable: {e}"

artifacts = []
names = ["metal_probe", "collect-baseline.sh"]
if with_kext:
    names.append("CleanRoomDiag.kext/Contents/MacOS/CleanRoomDiag")
for rel in names:
    p = os.path.join(out, rel)
    if os.path.exists(p):
        info = {"path": rel, "sha256": sha256(p), "sizeBytes": os.path.getsize(p)}
        if os.access(p, os.X_OK):
            info["archs"] = run(["lipo", "-archs", p])
        artifacts.append(info)

sources = {}
for rel in ["tools/macos/metal_probe.m", "tools/macos/collect-baseline.sh",
            "src/cleanroom-diag/CleanRoomDiag.cpp", "src/cleanroom-diag/CleanRoomDiag.hpp",
            "src/cleanroom-diag/Info.plist"]:
    p = os.path.join(root, rel)
    if os.path.exists(p):
        sources[rel] = sha256(p)

ksdk = os.environ.get("MACKERNELSDK_DIR", "")
ksdk_commit = run(["git", "-C", ksdk, "rev-parse", "HEAD"]) if ksdk else None

manifest = {
    "createdUtc": datetime.datetime.utcnow().isoformat() + "Z",
    "host": {
        "sw_vers": run(["sw_vers"]),
        "clang": run(["clang", "--version"]),
        "xcodebuild": run(["xcodebuild", "-version"]),
        "arch": platform.machine(),
    },
    "macKernelSDK": {"dir": ksdk, "commit": ksdk_commit},
    "selfTestNote": self_test_note,
    "cleanRoomNote": "Compiled only from project clean-room sources listed in sourceSha256. NootRX/NootedRed source not read or linked.",
    "sourcesSha256": sources,
    "artifacts": artifacts,
}
mpath = os.path.join(out, "manifest.json")
with open(mpath, "w") as f:
    json.dump(manifest, f, indent=2)
print("Wrote", mpath)
PYEOF

echo "Build finished. Verify with: python3 build/verify-manifest.py $OUT/manifest.json"
