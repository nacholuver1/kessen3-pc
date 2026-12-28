"""Builds the release zip (SOP section 6) and runs the content check over it. Adapted from Kessen II PC's.

  python -I tools/package-release.py [--build-dir out/kessen3-beta] [--out DIR]
      [--clang-dir DIR] [--resource-dir DIR] [--no-reference] [--plant FILE:NAME]

Ships only: kessen3.exe, the runtime DLLs, ffmpeg.exe (LGPL build, for --make-ai-movies), resources/ (shaders),
compiler/ (what the player's PC needs to build the game code from their disc: our recompiler and analyzer, clang and
lld-link with LLVM's licence, clang's resource headers, the runtime include tree, the guest sources, the committed
function rows, jump tables and overrides, and manifest.txt with every compiler/ file's SHA-256), recomplauncher.json,
LICENSE, THIRD_PARTY_NOTICES.md, licenses/ (every bundled component's licence text), README.md (docs/README-release.md). Never: game code (k3_game.dll, k3_audit.dll),
anything under game/, settings, saves, logs, movies, textures, dev exes, .lib/.pdb files.
The version comes from CMakeLists.txt (project VERSION).
--no-reference (test only) skips the developer reference DLL: the zip is named ...-test.zip and has no
compiler/expected_dlls.txt. A release zip is never made this way.
--allow-missing-licences (test only) builds a ...-test.zip even though a licence text is missing.
--plant (test only) adds one more file to the inventory, to prove the guards refuse it; nothing is published then.
"""
import hashlib
import os
import re
import subprocess
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent


def arg(name, default):
    return Path(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


rel = arg("--build-dir", root / "out" / "kessen3-beta") / "Release"
out = arg("--out", root / "work" / "release")
# The compiler comes from the pinned official LLVM release: python -I tools/fetch-llvm.py (fills work/llvm).
clang_dir = arg("--clang-dir", root / "work" / "llvm" / "clang-dir")
resource_dir = arg("--resource-dir", root / "work" / "llvm" / "clang-res")
if not (clang_dir / "clang.exe").is_file() or not (resource_dir / "include").is_dir():
    sys.exit("no compiler to ship: run  python tools/fetch-llvm.py  first (or pass --clang-dir and --resource-dir)")
_FETCH = (root / "tools" / "fetch-llvm.py").read_text(encoding="utf-8")
for _n in ("clang.exe", "lld-link.exe"):
    _m = re.search(r'"%s": "([0-9a-f]{64})"' % re.escape(_n), _FETCH)
    _h = hashlib.sha256((clang_dir / _n).read_bytes()).hexdigest()
    if not _m or _m.group(1) != _h:
        sys.exit(f"{clang_dir / _n} is not the pinned official LLVM build (tools/fetch-llvm.py EXPECTED)")
recomp_dir = root / "out" / "ps2recomp"
runtime_inc = root / "external" / "PS2Recomp" / "ps2xRuntime" / "include"
guest_dir = root / "external" / "PS2Recomp" / "ps2xRuntime" / "guest"

version = re.search(r"project\(Kessen3PC VERSION ([0-9.]+)", (root / "CMakeLists.txt").read_text()).group(1)
cache = (rel.parent / "CMakeCache.txt")
if not cache.is_file():
    sys.exit(f"{rel.parent} is not a CMake build folder")
# A build type switches the runtime to /fp:fast (the fork's ReleaseMode.cmake): not the tested float behaviour.
if re.search(r"^CMAKE_BUILD_TYPE:[A-Z]+=.+$", cache.read_text(errors="replace"), re.M):
    sys.exit(f"{rel.parent} sets CMAKE_BUILD_TYPE (runtime built with /fp:fast): reconfigure with -U CMAKE_BUILD_TYPE")

# A program built before the sources changed must never ship (12-28: a stale build folder went into a zip).
_exe = rel / "kessen3.exe"
_newer = [p.name for d in ("app", "external/kzgs/src") for p in (root / d).rglob("*")
          if p.suffix in (".cpp", ".h") and _exe.is_file() and p.stat().st_mtime > _exe.stat().st_mtime]
if _newer:
    sys.exit(f"{_exe} is older than {_newer}: build it first")

files = [(rel / "kessen3.exe", "kessen3.exe"), (rel / "ffmpeg.exe", "ffmpeg.exe")]
# Explicit inventory: the DLLs the build copied next to the exe (no links), and shader sources only under resources/.
# Each DLL and the licenses/<folder>s that must ship with it (what is inside it too).
_FFMPEG = "ffmpeg libass fribidi libvpx ffnvcodec"
DLL_LICENCES = {
    **dict.fromkeys("Iex-3_3 IlmThread-3_3 OpenEXR-3_3 OpenEXRCore-3_3 OpenEXRUtil-3_3".split(), "openexr"),
    "Imath-3_1": "imath", "SDL2": "sdl2", "freetype": "freetype", "harfbuzz": "harfbuzz", "jpeg62": "libjpeg-turbo",
    **dict.fromkeys("avcodec-61 avdevice-61 avfilter-10 avformat-61 avutil-59 swresample-5 swscale-8".split(), _FFMPEG),
    **dict.fromkeys("brotlicommon brotlidec brotlienc".split(), "brotli"),
    **dict.fromkeys("jxl jxl_threads".split(), "libjxl highway"), "jxl_cms": "libjxl highway skcms",
    **dict.fromkeys("libsharpyuv libwebp libwebpdecoder libwebpdemux libwebpmux".split(), "libwebp"),
    "libpng16": "libpng", "z": "zlib", "zlib1": "zlib", "OpenEXRCore-3_3": "openexr libdeflate", "zstd": "zstd", "dxcompiler": "dxc",
    "shaderc_shared": "shaderc glslang spirv-tools spirv-headers",
}
# Built into kessen3.exe or into compiler/ps2_recomp.exe and ps2_analyzer.exe.
STATIC_LICENCES = """raylib imgui rlimgui xxhash cpuinfo d3d12memalloc fast_float fmt lzma simpleini vulkan-headers winwil
xbyak smaa elfio toml11 libdwarf rabbitizer nlohmann-json glfw raylib-bundled vma clog directx-headers amd-cas""".split()
# Inside compiler/clang.exe and lld-link.exe, beside LLVM's own licence; d3dcompiler_47.dll is Microsoft's.
STATIC_LICENCES += "llvm-third-party libxml2 zlib zstd windows-sdk".split()
RUNTIME_DLLS = sorted(p for p in rel.glob("*.dll") if not p.is_symlink())
unknown = [p.name for p in RUNTIME_DLLS if p.stem not in DLL_LICENCES]
if unknown:
    sys.exit(f"DLLs next to the exe that have no licence entry (add them to DLL_LICENCES and licenses/): {unknown}")
SHADER_EXT = {".h", ".fx", ".hlsl", ".glsl", ".txt", ".json", ".ini"}
files += [(p, p.name) for p in RUNTIME_DLLS]
# Microsoft's shader compiler (Windows SDK redistributable) beside the exe: under Proton/Wine (Steam Deck, Linux) the
# exe folder's copy is loaded before Wine's own d3dcompiler_47, which failed on Crimson Skies' shaders (black screen).
# kzgs and PCSX2's DX11 device call D3DCompile. Taken from the SDK's redist folder, never from System32.
_d3dc = sorted(Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")).glob(
    "Windows Kits/10/Redist/D3D/x64/d3dcompiler_47.dll"))
if not _d3dc:
    sys.exit("d3dcompiler_47.dll not found in the Windows SDK's Redist\\D3D\\x64 folder (install the Windows 10/11 SDK)")
files.append((_d3dc[0], "d3dcompiler_47.dll"))
for p in sorted((rel / "resources").rglob("*")):
    if p.is_symlink():
        sys.exit(f"refusing a link in resources: {p}")
    if p.is_file():
        if p.suffix.lower() not in SHADER_EXT:
            sys.exit(f"unexpected file in resources (not a shader/text file): {p}")
        files.append((p, "resources/" + p.relative_to(rel / "resources").as_posix()))
for name in ("recomplauncher.json", "LICENSE", "THIRD_PARTY_NOTICES.md"):
    files.append((root / name, name))
files.append((root / "docs" / "README-release.md", "README.md"))
_needed = set(STATIC_LICENCES).union(*(DLL_LICENCES[p.stem].split() for p in RUNTIME_DLLS))
_absent = sorted(c for c in _needed if not any((root / "licenses" / c).glob("*")))
if _absent and "--allow-missing-licences" not in sys.argv:
    sys.exit(f"no licence text in licenses/ for: {_absent}")
if _absent:
    print("TEST ONLY, licence texts still missing:", _absent)
files.append((root / "licenses" / "README.md", "licenses/README.md"))
for _c in sorted(p for p in (root / "licenses").iterdir() if p.is_dir()):
    files += [(p, f"licenses/{_c.name}/{p.name}") for p in sorted(_c.iterdir()) if p.is_file() and not p.is_symlink()]


def tree(src, dest, suffixes=None):
    """Every file under SRC (sorted, no links) as DEST/<relative path>."""
    got = []
    for p in sorted(src.rglob("*")):
        if p.is_symlink():
            sys.exit(f"refusing a link: {p}")
        if p.is_file():
            if suffixes and p.suffix.lower() not in suffixes:
                sys.exit(f"unexpected file {p} (allowed: {sorted(suffixes)})")
            got.append((p, dest + "/" + p.relative_to(src).as_posix()))
    if not got:
        sys.exit(f"nothing in {src}")
    return got


# compiler/: the player-side build's inputs (app/first_start_build.cpp reads exactly these paths).
compiler = [
    (recomp_dir / "ps2xRecomp" / "Release" / "ps2_recomp.exe", "compiler/ps2_recomp.exe"),
    (recomp_dir / "ps2xAnalyzer" / "Release" / "ps2_analyzer.exe", "compiler/ps2_analyzer.exe"),
    (clang_dir / "clang.exe", "compiler/clang.exe"),
    (clang_dir / "lld-link.exe", "compiler/lld-link.exe"),
    (clang_dir / "LLVM-LICENSE.txt", "compiler/LLVM-LICENSE.txt"),
    (root / "analysis" / "recomp_overrides.json", "compiler/recomp_overrides.json"),
]
compiler += tree(resource_dir / "include", "compiler/lib/clang/23/include", {".h", ".modulemap", ".inc", ".tcc", ""})
compiler += tree(runtime_inc, "compiler/include", {".h", ".hpp", ".inl"})
compiler += [(guest_dir / n, "compiler/guest/" + n) for n in ("ps2_guest_dll_support.cpp", "ps2_guest_probe.cpp")]
compiler += tree(root / "analysis" / "rows", "compiler/rows", {".csv", ".json"})
# The jump tables as the config section the player's build splices in (the same text the developer config has).
sys.path.insert(0, str(root / "tools" / "py"))
from make_recomp_config import jump_table_section  # noqa: E402
_tables, _n = jump_table_section([str(root / "analysis" / "k3_jumptables.toml")])
out.mkdir(parents=True, exist_ok=True)
(out / "jumptables.txt").write_text(_tables, encoding="utf-8", newline="\n")
compiler.append((out / "jumptables.txt", "compiler/jumptables.txt"))
files += compiler

if "--plant" in sys.argv:  # test only: prove the guards below refuse a file
    src, name = sys.argv[sys.argv.index("--plant") + 1].rsplit(":", 1)
    files.append((Path(src), name))

missing = [str(src) for src, _ in files if not src.is_file()]
if missing:
    sys.exit("missing: " + ", ".join(missing))
names = [n for _, n in files]
if len(set(n.lower() for n in names)) != len(names):
    sys.exit("two files would land on the same name in the zip")

# Guards: no game code and nothing from a game folder, whatever the build folder holds.
GAME_DLL = re.compile(r"^k3_(game|audit).*\.dll$", re.I)
for src, name in files:
    parts = name.lower().split("/")
    if "game" in parts[:-1] or parts[0] == "game":
        sys.exit(f"refusing {name}: a file under game/ (the player's built code, disc files and cards)")
    if GAME_DLL.match(parts[-1]):
        sys.exit(f"refusing {name}: game code is built on the player's PC, never shipped")
    if name.lower().endswith(".dll") and b"k3Register" in src.read_bytes():
        sys.exit(f"refusing {name}: it names a k3Register* function (game code)")

# The player exe links no game code (about 7 MB); an exe with the game code linked in is over 60 MB.
if (rel / "kessen3.exe").stat().st_size > 30 * 1024 * 1024:
    sys.exit("refusing kessen3.exe: over 30 MB, so it links game code")

# compiler/expected_dlls.txt: the SHA-256 of the two game DLLs as the developer tool builds them from these inputs
# (hashes only, no game code), so every player's build checks it made the same bytes (logs\build-game-code.log).
# The developer DLL arm must be current: the same generated tree, guest headers, flags and toolchain.
reference = "--no-reference" not in sys.argv
if reference:
    dll_arm = root / "out" / "clang-dll"
    r = subprocess.run([sys.executable, "-I", str(root / "tools" / "build_game_clang.py"), "--mode", "dll",
                        "--clang", str(clang_dir / "clang.exe"), "--lld", str(clang_dir / "lld-link.exe"),
                        "--resource-dir", str(resource_dir), "--check-stamp", str(dll_arm)])
    if r.returncode:
        sys.exit("out/clang-dll is not current: run python -I tools/build_game_clang.py --mode dll --out out/clang-dll "
                 "--clang work/llvm/clang-dir/clang.exe --lld work/llvm/clang-dir/lld-link.exe "
                 "--resource-dir work/llvm/clang-res")
    # The committed function rows must be the ones the developer build was made from.
    _dev_rows = root / "game" / "analysis" / "k3_ghidra.full.csv"
    if (root / "analysis" / "rows" / "resident.csv").read_bytes().replace(b"\r\n", b"\n") != \
            _dev_rows.read_bytes().replace(b"\r\n", b"\n"):
        sys.exit("analysis/rows/resident.csv differs from game/analysis/k3_ghidra.full.csv")
    stamp = (dll_arm / "BUILD.txt").read_text(encoding="utf-8").splitlines()
    expected = ""
    for n in ("k3_game.dll",):
        line = [l for l in stamp if l.startswith("output_sha256=%s " % n)]
        if len(line) != 1:
            sys.exit("out/clang-dll/BUILD.txt has no hash for " + n)
        expected += "%s %s\n" % (line[0].split(" ")[1], n)
    expected_src = out / "expected_dlls.txt"
    out.mkdir(parents=True, exist_ok=True)
    expected_src.write_text(expected, encoding="utf-8", newline="\n")
    compiler.append((expected_src, "compiler/expected_dlls.txt"))
    files.append((expected_src, "compiler/expected_dlls.txt"))

# compiler/manifest.txt: what the build checks before it starts and what built.txt is tied to.
manifest = "".join("%s %s\n" % (hashlib.sha256(src.read_bytes()).hexdigest(), name[len("compiler/"):])
                   for src, name in sorted(compiler, key=lambda f: f[1]))

out.mkdir(parents=True, exist_ok=True)
zip_path = out / f"Kessen3PC-{version}-Windows-x64{'' if reference and not _absent else '-test'}.zip"
final_path = zip_path
zip_path = out / (final_path.name + ".candidate")   # published under the final name only after the check passes
if zip_path.exists():
    zip_path.unlink()
with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for src, name in files:
        z.write(src, name)
    z.writestr("compiler/manifest.txt", manifest)
print(f"{zip_path} ({zip_path.stat().st_size / 1e6:.1f} MB, {len(files) + 1} files)")

check = out / f"unpacked-{version}{'' if reference and not _absent else '-test'}"
if check.exists():
    sys.exit(f"remove {check} first (the check never deletes a folder)")
with zipfile.ZipFile(zip_path) as z:
    z.extractall(check)
big = [n for src, n in files if n.endswith((".exe", ".dll")) and src.stat().st_size > 5 * 1024 * 1024]
# Our recompiler holds the code templates the content check looks for: allowed as exactly this file.
recompiler_sha = hashlib.sha256((recomp_dir / "ps2xRecomp" / "Release" / "ps2_recomp.exe").read_bytes()).hexdigest()
env = dict(os.environ, K2_RELEASE_BIG=" ".join(big), K2_RELEASE_RECOMPILER=recompiler_sha)
print("allowed above 5 MB:", ", ".join(big))
r = subprocess.run(["sh", str(root / "tools" / "content-check.sh"), str(check)], env=env)
if r.returncode == 0 and "--plant" not in sys.argv:
    if final_path.exists():
        final_path.unlink()
    zip_path.rename(final_path)
    print(f"published {final_path}")
else:
    print(f"BLOCKED: kept as {zip_path}, not published")
sys.exit(r.returncode or ("--plant" in sys.argv))
