#!/usr/bin/env python3
"""Make a private test package of the port: the program, its libraries and notices; never game data or game code.

usage: package.py [--build DIR] [--out DIR]
Takes only the kinds of file listed below from the build folder (not the whole folder, which also holds memory cards,
screenshots, captures, settings and the game-code DLL), runs tools/content-check.sh on the result and zips it.
NOT a player release: the game-code DLL must still be built from the player's disc (no first-start build yet).
"""
import argparse, os, shutil, subprocess, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = ["README.md", "LICENSE", "THIRD_PARTY_NOTICES.md", "recomplauncher.json"]
# Programs over the guard's 5 MB limit that a package may hold, by name (the guard also requires a Windows program).
BIG = "kessen3.exe avcodec-61.dll avfilter-10.dll dxcompiler.dll"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=os.path.join(ROOT, "out", "kessen3", "Release"))
    ap.add_argument("--out", default=os.path.join(ROOT, "out", "dist"))
    a = ap.parse_args()
    sh = shutil.which("sh") or r"C:\Program Files\Git\bin\sh.exe"
    version = "dev-" + subprocess.check_output(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], text=True).strip()
    name = "Kessen3PC-%s-Windows-x64" % version
    folder = os.path.join(a.out, name)
    if os.path.exists(folder) or os.path.exists(folder + ".zip"):
        sys.exit("%s(.zip) already exists: move it first" % folder)
    os.makedirs(folder)
    shutil.copy2(os.path.join(a.build, "kessen3.exe"), folder)
    shutil.copy2(os.path.join(a.build, "ffmpeg.exe"), folder)  # makes the sharper movies
    for f in sorted(os.listdir(a.build)):
        low = f.lower()
        if low.endswith(".dll") and not low.startswith(("k3_game", "k3_audit")):
            shutil.copy2(os.path.join(a.build, f), folder)
    if os.path.isdir(os.path.join(a.build, "resources")):
        shutil.copytree(os.path.join(a.build, "resources"), os.path.join(folder, "resources"))
    for f in DOCS:
        shutil.copy2(os.path.join(ROOT, f), folder)
    check = subprocess.run([sh, "tools/content-check.sh", os.path.relpath(folder, ROOT).replace("\\", "/")], cwd=ROOT,
                           env=dict(os.environ, K2_RELEASE_BIG=BIG))
    if check.returncode:
        sys.exit("content check failed: no zip made (folder kept: %s)" % folder)
    with zipfile.ZipFile(folder + ".zip", "w", zipfile.ZIP_DEFLATED) as z:
        for root, _, files in os.walk(folder):
            for f in sorted(files):
                p = os.path.join(root, f)
                z.write(p, os.path.join(name, os.path.relpath(p, folder)))
    print("made %s.zip (%.1f MB)" % (folder, os.path.getsize(folder + ".zip") / 1e6))


if __name__ == "__main__":
    main()
