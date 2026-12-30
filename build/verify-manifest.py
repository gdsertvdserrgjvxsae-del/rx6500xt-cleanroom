#!/usr/bin/env python3
"""verify-manifest.py - Verify artifact SHA256 (and source SHA256 when files are present).

Works on Windows, Linux, and macOS with standard Python 3.
Usage:
    python build/verify-manifest.py build/artifacts/manifest.json
"""
import hashlib
import json
import os
import sys


def sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest().upper()


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    mpath = os.path.abspath(sys.argv[1])
    mdir = os.path.dirname(mpath)
    root = os.path.abspath(os.path.join(mdir, "..", "..")) if os.path.basename(mdir) == "artifacts" else os.getcwd()

    with open(mpath, "r", encoding="utf-8") as f:
        m = json.load(f)

    ok = True
    checked = 0
    for a in m.get("artifacts", []):
        p = os.path.join(mdir, a["path"])
        if not os.path.exists(p):
            print(f"MISSING  artifact: {a['path']}")
            ok = False
            continue
        actual = sha256(p)
        expected = a["sha256"].upper()
        status = "OK" if actual == expected else "MISMATCH"
        if actual != expected:
            ok = False
        checked += 1
        print(f"{status:8s} {a['path']}  sha256={actual}")

    for rel, expected in m.get("sourcesSha256", {}).items():
        p = os.path.join(root, rel)
        if not os.path.exists(p):
            # Root inference fallback: look relative to manifest's build dir parent
            alt = os.path.join(os.path.dirname(os.path.abspath(mpath)), rel)
            p = alt if os.path.exists(alt) else p
        if not os.path.exists(p):
            print(f"SKIP     source (not found from this cwd, pass cwd=project root): {rel}")
            continue
        actual = sha256(p)
        if actual != expected.upper():
            print(f"MISMATCH source: {rel}")
            ok = False
        else:
            print(f"OK       source: {rel}")

    print(f"Summary: {checked} artifact(s) checked -> {'PASS' if ok else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
