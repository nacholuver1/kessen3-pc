# Third-party notices

The licence text of every bundled component is in the `licenses` folder (`licenses/README.md` lists which file of the
release each belongs to and where the text came from). The platform layer (`app/`, kzgs, PCSX2 files) comes from Kessen II PC
(GPL-3.0); the single-ELF build glue (CMake shape, game DLL) from Kessen I PC (GPL-3.0).

## PS2Recomp
- Source: https://github.com/ran-j/PS2Recomp (fork: https://github.com/nacholuver1/kessen3-ps2recomp)
- License: GPL-3.0. Use: static recompiler and runtime. Our changes: the fork https://github.com/nacholuver1/kessen3-ps2recomp at commit bf4e8d8f2b57cfc896af38013f3dde1cb8558b4e
  (its main branch) plus `patches/ps2recomp-ffmpeg-local-dir.patch` (PS2X_FFMPEG_LOCAL_DIR, taken from Kessen I PC). Upstream pull requests carried in the fork, with authors
  kept, are listed in the Kessen II PC `THIRD_PARTY_NOTICES.md` (same fork).

## PCSX2 and the KillzoneRecomp libraries
- **kzgs** (`external/kzgs`: PCSX2's GS), **kzvu** (`external/kzvu`: microVU), **kzspu2** (`external/kzspu2`: SPU2):
  by drakolordx7, https://github.com/drakolordx7/KillzoneRecomp, commit 23bcab5777f8192a96552f5013057a2730b80c27
  (2026-11-16). GPL-3.0+; copied with the changes listed in each `VENDORED.txt`.
- **PCSX2** (https://github.com/PCSX2/pcsx2, GPL-3.0+): the GS, VU and SPU2 sources they compile. The PCSX2 files and kzgs here are Kessen II PC's copies
  (Kessen I PC's texture-cache and HUD hooks are not used). The executable contains PCSX2 code, which is one more
  reason this project is GPL-3.0.
- The old TV looks and colour controls (`app/picture_fx.cpp`) are PCSX2's `present.fx` and `shadeboost.fx` shaders
  (PCSX2 Dev Team, GPL-3.0+) rewritten in GLSL; the CRT screen look is Timothy Lottes' public-domain CRT shader as
  PCSX2 carries it.
- **SMAA** (inside kzgs), by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez: MIT.
- PCSX2's bundled third-party code and its Windows dependency bundle (fmt, fast_float, imgui, xbyak, zstd, libpng, zlib,
  libwebp, libjpeg-turbo, DXC, shaderc, ...): each under its own licence (texts in `licenses`).

## Runtime libraries in the build
- **raylib** (zlib licence), **Dear ImGui** (MIT), **rlImGui** (zlib), **xxHash** (BSD-2-Clause).
- **FFmpeg**: LGPL shared build (System233/ffmpeg-msvc-prebuilt, configured without --enable-gpl or --enable-nonfree),
  LGPL-2.1-or-later, https://ffmpeg.org. `ffmpeg.exe` from the same build makes the sharper movies. Built into it:
  **libass** (ISC), **FriBidi** (LGPL-2.1-or-later), **libvpx** (BSD-3-Clause).
- **DLLs beside the program:** OpenEXR and Imath (BSD-3-Clause), libjxl with Highway and skcms (BSD-3-Clause),
  libwebp (BSD-3-Clause), Brotli (MIT), FreeType (FreeType License), HarfBuzz (Old MIT), SDL2 (zlib), zlib (zlib), libpng
  (PNG Reference Library License), libjpeg-turbo (IJG and BSD-3-Clause), Zstandard (BSD), DirectX Shader Compiler
  (University of Illinois/NCSA), shaderc (Apache-2.0) with glslang and SPIRV-Tools/Headers, and Microsoft's
  `d3dcompiler_47.dll` (Windows SDK redistributable).
- **Also built in:** GLFW (zlib) and raylib's single-file libraries, among them miniaudio and stb (each notice in
  `licenses/raylib-bundled`), Vulkan Memory Allocator (MIT), DirectX-Headers (MIT), AMD FidelityFX CAS (MIT, also shipped
  as shader source), cpuinfo's clog, NVIDIA's ffnvcodec headers (MIT, in FFmpeg), libdeflate (MIT, in OpenEXRCore), and in
  `clang.exe`/`lld-link.exe`: LLVM's third-party parts, libxml2, zlib and Zstandard.
- **The recompiler and analyzer** also contain ELFIO, toml11, {fmt}, nlohmann/json and rabbitizer (MIT) and libdwarf
  (LGPL-2.1).

## Compiler shipped in the release (`compiler\` folder)
- **LLVM / Clang / LLD** 23.1.6 (`clang.exe`, `lld-link.exe`, clang's resource headers under `compiler\lib\clang\23\include`):
  official release from https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.6, unmodified, pinned by SHA-256
  (`tools/fetch-llvm.py`, from Kessen II PC). Apache License 2.0 with LLVM Exceptions; the licence text is `compiler\LLVM-LICENSE.txt`.
  On the first start the program uses it, with our recompiler (`compiler\ps2_recomp.exe`, `ps2_analyzer.exe`: PS2Recomp, GPL-3.0,
  see above; source at https://github.com/nacholuver1/kessen3-ps2recomp) and the function lists in `compiler\rows` (names and
  addresses, no game bytes), to build `game\code\k3_game.dll` from the player's own disc. The zip contains no game code.

## Optional steps (run on the player's PC, not shipped)
- **Real-ESRGAN ncnn Vulkan** (program MIT; ncnn and models BSD-3-Clause), https://github.com/xinntao/Real-ESRGAN,
  release v0.2.5.0, downloaded when the player asks (`--make-hd-textures`, `--make-ai-movies`), pinned by SHA-256.

## Code and ideas from our other projects
- Launcher, settings, updater, card import, system-info log block: our own Kessen II PC (GPL-3.0) and Crimson Skies PC (MIT).
  The launcher's row layout follows darkuni's recomp menus (https://github.com/darkuni/outrun-arcade-recomp, MIT, Copyright (c) 2026 darkuni).
- Sharper movies (`app/ai_movies.cpp`, `ai_movies_play.cpp`): from Kessen II PC (GPL-3.0), the method first made for Crimson Skies PC
  (MIT), with the realesr-animevideov3 model.
- Sharper textures (`app/hd_textures.cpp`, `hd_textures_disc.cpp`, `upscaler.cpp`, `portable_fetch.cpp`): from Kessen II PC
  (GPL-3.0), the method first made for Crimson Skies PC (MIT). The disc reader names textures as PCSX2 does and uses the
  layout of its GS column tables (PCSX2, GPL-3.0+), hashing with xxHash (BSD-2-Clause).

## Studied, not copied
- PCSX2 (reference for correct behaviour), Play! (https://github.com/jpd002/Play-), ps2sdk (https://github.com/ps2dev/ps2sdk).

## Corresponding source of a release (GPL-3.0)
A release zip is built from these exact sources:
- **This project:** https://github.com/nacholuver1/kessen3-pc at the release's tag (`v<version>`); the tag's commit is named in
  the release notes. It holds `patches/` (our PS2Recomp and PCSX2 changes) and `external/kzgs`, `kzvu`, `kzspu2`, `pcsx2` as vendored.
- **Recompiler and analyzer** (`compiler\ps2_recomp.exe`, `ps2_analyzer.exe`): built from this project's PS2Recomp fork,
  https://github.com/nacholuver1/kessen3-ps2recomp, at the commit this repository's `external/PS2Recomp` points to.
- **PCSX2 source used by kzgs, kzvu and kzspu2:** https://github.com/PCSX2/pcsx2 commit `646df006a4688063e56c0826e7ea4b8bb0c112c4`.
- **LLVM** (`compiler\clang.exe`, `lld-link.exe`): official release `llvmorg-23.1.6`
  (https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.6), unmodified, fetched by `tools/fetch-llvm.py`.
- **FFmpeg** (the DLLs): LGPL source at https://ffmpeg.org (build: System233/ffmpeg-msvc-prebuilt).
Each release is tagged `v<version>` in this repository.
- **PCSX2** (GPL-3.0+): the rule for the VU0 CLIP instruction (`_vuCLIP`, pcsx2/VUops.cpp) is followed by the
  recompiler's VCLIP translation in our PS2Recomp fork.

## Cheats

Where the values behind `cheat_gold` and `cheat_god_mode` are was learned from the public CodeBreaker codes for
SLUS-21119 (published on almarsguides.com and codetwink.com), decoded with cb2util. No code from them or from cb2util
is included; the runtime hooks are our own.
