# Licence texts of the bundled components

Copied unchanged from each project (or, where noted, from its header). See ../THIRD_PARTY_NOTICES.md.
This software is based in part on the work of the Independent JPEG Group (jpeg62.dll, libjpeg-turbo).
Portions of this software are copyright (c) 2024 The FreeType Project (https://freetype.org). All rights reserved.
`d3dcompiler_47.dll` is Microsoft's redistributable shader compiler from the Windows SDK, shipped unmodified under
the Windows SDK licence terms.

| Folder | Where it is in the release |
|---|---|
| `brotli` | brotli*.dll |
| `cpuinfo` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `d3d12memalloc` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `dxc` | dxcompiler.dll |
| `elfio` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `fast_float` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `ffmpeg` | av*.dll, sw*.dll, ffmpeg.exe (LGPL build) |
| `fmt` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `freetype` | freetype.dll |
| `fribidi` | inside the FFmpeg DLLs |
| `glslang` | inside shaderc_shared.dll |
| `harfbuzz` | harfbuzz.dll |
| `highway` | inside jxl*.dll |
| `imath` | Imath-3_1.dll |
| `imgui` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `libass` | inside the FFmpeg DLLs |
| `libdwarf` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `libjpeg-turbo` | jpeg62.dll |
| `libjxl` | jxl*.dll |
| `libpng` | libpng16.dll |
| `libvpx` | inside the FFmpeg DLLs |
| `libwebp` | libwebp*.dll, libsharpyuv.dll |
| `lzma` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `nlohmann-json` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `openexr` | OpenEXR*, Iex, IlmThread DLLs |
| `rabbitizer` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `raylib` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `rlimgui` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `sdl2` | SDL2.dll |
| `shaderc` | shaderc_shared.dll |
| `simpleini` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `skcms` | inside jxl_cms.dll |
| `smaa` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `spirv-headers` | inside shaderc_shared.dll |
| `spirv-tools` | inside shaderc_shared.dll |
| `toml11` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `vulkan-headers` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `winwil` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `xbyak` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `xxhash` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `zlib` | z.dll, zlib1.dll |
| `zstd` | zstd.dll (BSD licence chosen) |
| `directx-headers` | built into the programs (kessen3.exe or the two tools in compiler/) |
| `libdeflate` | inside OpenEXRCore-3_3.dll |
| `libxml2` | inside compiler/lld-link.exe |
| `llvm-third-party` | inside compiler/clang.exe and lld-link.exe |

| File | SHA-256 | Source |
|---|---|---|
| `brotli/LICENSE` | `3d180008e36922a4e8daec11c34c7af264fed5962d07924aea928c38e8663c94` | https://raw.githubusercontent.com/google/brotli/e61745a6b7add50d380cfd7d3883dd6c62fc2c71/LICENSE (tag v1.0.9) |
| `cpuinfo/LICENSE` | `8477bdd6a4d9f5178e5dfda1e32239c7b09c9d6da3804ae3e5c1a80210c0dd21` | local copy: external/pcsx2/3rdparty/cpuinfo/LICENSE |
| `d3d12memalloc/LICENSE.txt` | `b9ee49d92c874e73539482a82c141713c16bbbbd119f7a1c25ad4fb70da6bc09` | local copy: external/pcsx2/3rdparty/d3d12memalloc/LICENSE.txt |
| `d3d12memalloc/NOTICES.txt` | `7b7fc5046e474378f4fe0bde65508e0d2b3146b58568ebc7cc192aea85ff91b8` | local copy: external/pcsx2/3rdparty/d3d12memalloc/NOTICES.txt |
| `dxc/LICENSE.TXT` | `27a49e35d1da96eba18fba54bc882667ff0ff8c0254f16f2b6e165d605ba7df8` | https://raw.githubusercontent.com/microsoft/DirectXShaderCompiler/01b62ad47db7dee3dd33f90e7339cf9e860b3f93/LICENSE.TXT (tag v1.9.2609) |
| `dxc/ThirdPartyNotices.txt` | `19512a5d0a015ef16d167272c164da49a604614a786206212a80ad486ed0be6d` | https://raw.githubusercontent.com/microsoft/DirectXShaderCompiler/01b62ad47db7dee3dd33f90e7339cf9e860b3f93/ThirdPartyNotices.txt (tag v1.9.2609) |
| `elfio/LICENSE.txt` | `a15b5135eae48f2f6f6572ac4d7baf678761fdfde530344e9202fceb9e4e5014` | local copy: out/ps2recomp/_deps/elfio-src/LICENSE.txt |
| `fast_float/LICENSE-MIT` | `bf1b57355feca8fce77ee95f48002f8d4789fb71b30ec7599c06cda4901fbb2b` | local copy: external/pcsx2/3rdparty/fast_float/LICENSE-MIT |
| `ffmpeg/COPYING.LGPLv2.1` | `b634ab5640e258563c536e658cad87080553df6f34f62269a21d554844e58bfe` | https://raw.githubusercontent.com/FFmpeg/FFmpeg/b08d7969c550a804a59511c7b83f2dd8cc0499b8/COPYING.LGPLv2.1 (tag n7.1) |
| `ffmpeg/LICENSE.md` | `cb48bf09a11f5fb576cddb0431c8f5ed0a60157a9ec942adffc13907cbe083f2` | https://raw.githubusercontent.com/FFmpeg/FFmpeg/b08d7969c550a804a59511c7b83f2dd8cc0499b8/LICENSE.md (tag n7.1) |
| `fmt/LICENSE` | `e53b24254a17f6acdaf967557c287dca7e920b22cc6290f6a84d57c34d942a6e` | local copy: external/pcsx2/3rdparty/fmt/LICENSE |
| `freetype/FTL.TXT` | `08c135755dd589039470f1fdbb400daaabaaa50d0b366d19cebff4d22986baa1` | https://raw.githubusercontent.com/freetype/freetype/42608f77f20749dd6ddc9e0536788eaad70ea4b5/docs/FTL.TXT (tag VER-2-13-3) |
| `freetype/LICENSE.TXT` | `2e3bbb7d7c5c396368dd0853a790ec29ce5b8647163dde42a0493fb0d6556b2b` | https://raw.githubusercontent.com/freetype/freetype/42608f77f20749dd6ddc9e0536788eaad70ea4b5/LICENSE.TXT (tag VER-2-13-3) |
| `fribidi/COPYING` | `32434afcc8666ba060e111d715bfdb6c2d5dd8a35fa4d3ab8ad67d8f850d2f2b` | https://raw.githubusercontent.com/fribidi/fribidi/68162babff4f39c4e2dc164a5e825af93bda9983/COPYING (tag v1.0.16) |
| `glslang/LICENSE.txt` | `17e70c676e1521ff3e4686f04a2053d93a7e28a33be8de7ec37ab0ff72feb677` | https://raw.githubusercontent.com/KhronosGroup/glslang/5ed4003a18a10a9d1bd7e43aaf1664499abffa83/LICENSE.txt (commit named by shaderc v2026.2 DEPS) |
| `harfbuzz/COPYING` | `ba8f810f2455c2f08e2d56bb49b72f37fcf68f1f4fade38977cfd7372050ad64` | https://raw.githubusercontent.com/harfbuzz/harfbuzz/9ef44a2d67ac870c1f7f671f6dc98d08a2579865/COPYING (tag 10.1.0) |
| `highway/LICENSE` | `43070e2d4e532684de521b885f385d0841030efa2b1a20bafb76133a5e1379c1` | https://raw.githubusercontent.com/google/highway/457c891775a7397bdb0376bb1031e6e027af1c48/LICENSE (tag 1.2.0) |
| `highway/LICENSE-BSD3` | `d25e82e26acd42ca3ccc9993622631163425b869b9e16284226d534cff6470f2` | https://raw.githubusercontent.com/google/highway/457c891775a7397bdb0376bb1031e6e027af1c48/LICENSE-BSD3 (tag 1.2.0) |
| `imath/LICENSE.md` | `c20236d3b39fd20eba8e3d1fb3b892a5483df2e7d8d61bf43f165d3fac22f601` | https://raw.githubusercontent.com/AcademySoftwareFoundation/Imath/c0396a055a01bc537d32f435aee11a9b7ed6f0b5/LICENSE.md (tag v3.1.12) |
| `imgui/LICENSE.txt` | `f20418b409e53c8c9f4e90917ff395554a60320d4dfbf833da89b339cad8628a` | local copy: external/_deps/imgui-src/LICENSE.txt |
| `libass/COPYING` | `f7e30699d02798351e7f839e3d3bfeb29ce65e44efa7735c225464c4fd7dfe9c` | https://raw.githubusercontent.com/libass/libass/e46aedea0a0d17da4c4ef49d84b94a7994664ab5/COPYING (tag 0.17.3) |
| `libdwarf/COPYING` | `44dc4ead817905700ba519c13301d5d860e2823741d7193492b4bfc9bbbb6dac` | local copy: out/ps2recomp/_deps/libdwarf-src/COPYING |
| `libjpeg-turbo/LICENSE.md` | `ba6bceebcba0fdd35488477c2cca8c4632ce82c74dbfbc87d886ce6fc4433579` | local copy: external/kzgs/deps/deps/share/doc/libjpeg-turbo/LICENSE.md |
| `libjxl/LICENSE` | `8405932022a556380c2d8c272eff154a923feb197233f348ce5f7334fb0a5ede` | https://raw.githubusercontent.com/libjxl/libjxl/a7a9c787341cf703dede03c2009fa460cae5e5df/LICENSE (tag v0.12.0) |
| `libjxl/PATENTS` | `91915f8ae056a68a3c5bdf05d9f6f78bb6903e27a8ca3a8434c9e4ac87300575` | https://raw.githubusercontent.com/libjxl/libjxl/a7a9c787341cf703dede03c2009fa460cae5e5df/PATENTS (tag v0.12.0) |
| `libpng/LICENSE` | `bdb0a645ea18c60507d0368379b1ac5474b92255fcc2d115e07486a7672ba526` | https://raw.githubusercontent.com/pnggroup/libpng/3061454d980de7d53608f594194cfac722721d2a/LICENSE (tag v1.6.58) |
| `libvpx/LICENSE` | `8267348d5af1262c11d1a08de2f5afc77457755f1ac658627dd9acf71011d615` | https://raw.githubusercontent.com/webmproject/libvpx/9f9b7e9ba2eb9d01640a9e69a3d655866265cf7f/LICENSE (tag v1.15.0) |
| `libvpx/PATENTS` | `cc3273e0694ea5896145e0677699b53471b03ea43021ddc50e7923fbb9f5023c` | https://raw.githubusercontent.com/webmproject/libvpx/9f9b7e9ba2eb9d01640a9e69a3d655866265cf7f/PATENTS (tag v1.15.0) |
| `libwebp/COPYING` | `5aec868f669e384a22372a4e8a1a6cd7d44c64cd451f960ca69cc170d1e13acf` | https://raw.githubusercontent.com/webmproject/libwebp/845d5476a866141ba35ac133f856fa62f0b7445f/COPYING (tag v1.4.0) |
| `libwebp/PATENTS` | `cc3273e0694ea5896145e0677699b53471b03ea43021ddc50e7923fbb9f5023c` | https://raw.githubusercontent.com/webmproject/libwebp/845d5476a866141ba35ac133f856fa62f0b7445f/PATENTS (tag v1.4.0) |
| `lzma/LICENSE.txt` | `ef8d224d70af48b0d0807ac6fda5269549144689dd4cf1059326d97cee75bd78` | local copy: external/pcsx2/3rdparty/lzma/LICENSE.txt |
| `nlohmann-json/LICENSE.MIT` | `6f48a03625699eea99e599744efea0bf9c9dd67a669e65554df1cd726b8a2477` | local copy: out/ps2recomp/_deps/nlohmann_json-src/LICENSE.MIT |
| `openexr/LICENSE.md` | `84853c91d4c2e0310741d4773469d98bb93e61029608e0ba0882a3fffdf330bd` | https://raw.githubusercontent.com/AcademySoftwareFoundation/openexr/55d1a1404cec5b4b187009d9f7fe55a5622ac4e5/LICENSE.md (tag v3.3.2) |
| `rabbitizer/LICENSE` | `f0df1d4bd58eb60274ae4a8d34e71acd7295903dae9b3b0a4872346ddd87846d` | local copy: out/ps2recomp/_deps/rabbitizer-src/LICENSE |
| `raylib/LICENSE` | `a56f6edb2e1094ccc49a95d6795d79a53af05543c68732f8a1018dc5319fa477` | local copy: external/_deps/raylib-src/LICENSE |
| `rlimgui/LICENSE` | `c164de59090013dbac90d06c0eeafef29705d08aad5b7535071acd6f80bda7c8` | local copy: external/_deps/rlimgui-src/LICENSE |
| `sdl2/LICENSE.txt` | `70346efb24a6550150129898440401410c562c86e672f51d4d8c5f10aeaa6d2e` | local copy: external/ffmpeg/licenses/SDL2/LICENSE.txt |
| `shaderc/LICENSE` | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` | https://raw.githubusercontent.com/google/shaderc/d5f08ae5c5a9a45165578445cbd0f9adf0223448/LICENSE (tag v2026.2) |
| `simpleini/LICENCE.txt` | `cf85640c89c76dfa913f83c7c8f02682f307833c5955763bca9ca6e27051f213` | local copy: external/pcsx2/3rdparty/simpleini/LICENCE.txt |
| `skcms/LICENSE` | `e59bb5c5c6ba426a9ac4ba9fe667ad14c5166b12aa25be8af1d122b14fbe2e36` | https://raw.githubusercontent.com/google/skcms/96d9171c94b937a1b5f0293de7309ac16311b722/LICENSE (commit pinned by libjxl v0.12.0) |
| `smaa/LICENSE.txt` | `2b848b67ba50ac40b53e11cf1ccdaee2a190ca83b4652cba695a5f1ce81f52ae` | local copy: external/kzgs/third_party/smaa/LICENSE.txt |
| `spirv-headers/LICENSE` | `ea43b1de38a6f90c488800d66dec1ed671e68cda530266bc96951fb5b6307613` | https://raw.githubusercontent.com/KhronosGroup/SPIRV-Headers/ad9184e76a66b1001c29db9b0a3e87f646c64de0/LICENSE (commit named by shaderc v2026.2 DEPS) |
| `spirv-tools/LICENSE` | `cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30` | https://raw.githubusercontent.com/KhronosGroup/SPIRV-Tools/c1cb30bb04e2bf911755a40df1242cc6e3d83e26/LICENSE (commit named by shaderc v2026.2 DEPS) |
| `toml11/LICENSE` | `439a1243939edbcfbea05d467069371c7097b74f3e011f97a43c0bfe13b7ea85` | local copy: out/ps2recomp/_deps/toml11-src/LICENSE |
| `vulkan-headers/LICENSE.md` | `a2d4407962c909f84807774cbfe9fad05a1ebe972472c08ed5ad43d482afd288` | local copy: external/pcsx2/3rdparty/vulkan/LICENSE.md |
| `winwil/LICENSE` | `dea9265341829002e2c23a7372393eb2ed6e26085fb623f38a4ba0af833f30a6` | local copy: external/pcsx2/3rdparty/winwil/LICENSE |
| `winwil/ThirdPartyNotices.txt` | `32403680d9c8b4a4c68c0bf650090dcfc063f99ad8a37d7ff84e00d9709a518f` | local copy: external/pcsx2/3rdparty/winwil/ThirdPartyNotices.txt |
| `xbyak/COPYRIGHT` | `7e411d5c5d38501a504843f58afb6824439c828872b35d2ff1e892e73fd1a30d` | local copy: external/pcsx2/3rdparty/xbyak/xbyak/COPYRIGHT |
| `xxhash/LICENSE` | `8acb10dbccd27669b637cdf05706496462ee42afa5fededa82be3c56c99a944f` | the licence comment at the top of external/pcsx2/3rdparty/include/xxhash.h |
| `zlib/LICENSE` | `e32ff4e00d9d94930537635291da39e7e612703334bf6fde8c7f1686fe8a45a2` | local copy: external/kzgs/deps/deps/share/doc/zlib/zlib/LICENSE |
| `zstd/COPYING` | `f9c375a1be4a41f7b70301dd83c91cb89e41567478859b77eef375a52d782505` | https://raw.githubusercontent.com/facebook/zstd/f8745da6ff1ad1e7bab384bd1f9d742439278e99/COPYING (tag v1.5.7) |
| `zstd/LICENSE` | `7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8` | https://raw.githubusercontent.com/facebook/zstd/f8745da6ff1ad1e7bab384bd1f9d742439278e99/LICENSE (tag v1.5.7) |
| `zlib/LICENSE-1.3.1-zlib1.txt` | `02421fcfbfb1d656ef0b6ff4cd3c39f2946f08c3219fa42db482add7ce1f53ea` | the licence comment in external/ffmpeg/include/zlib.h |
| `ffnvcodec/LICENSE` | `72b60be67644d841bfd54a042875b5846294d357040dd7ac8e38bde20d9e8f97` | the licence comment in external/ffmpeg/include/ffnvcodec/nvEncodeAPI.h |
| `amd-cas/LICENSE` | `d4c38dbd71f0f67946a32353b8134ef7fac35cda3eeaa02258843cab9942127c` | the licence comment in out/kessen3-player/Release/resources/shaders/common/ffx_cas.h |
| `vma/LICENSE.txt` | `1c38a4cda5a3c6671b75eb0a14e7d67c7726a6bd0e4a80ee836980a9123a61de` | local copy: external/pcsx2/3rdparty/vulkan/include/LICENSE.txt |
| `imgui/LICENSE-pcsx2-copy.txt` | `f20418b409e53c8c9f4e90917ff395554a60320d4dfbf833da89b339cad8628a` | local copy: external/pcsx2/3rdparty/imgui/LICENSE.txt |
| `fmt/LICENSE-recompiler` | `25b5db04aa6070c12ac518b91cbd0a59725c050ecb091456e6ebc3d3eeb369cf` | local copy: out/ps2recomp/_deps/fmt-src/LICENSE |
| `libdwarf/LGPL.txt` | `d2efc89fbb7533572a472d34e07964951810a3a4f8d3159ecc2dcaa1452c5c26` | local copy: out/ps2recomp/_deps/libdwarf-src/src/lib/libdwarf/LGPL.txt |
| `libdwarf/LIBDWARFCOPYRIGHT` | `cb9d8086a7bcc28588fa5821e409b613494c6eea77b7b1d27c56560c12e7abff` | local copy: out/ps2recomp/_deps/libdwarf-src/src/lib/libdwarf/LIBDWARFCOPYRIGHT |
| `clog/LICENSE` | `8c29231fd0034d4b1caaae8c0a63bce71f95cd8c4b0494c8588930b75c3d2155` | local copy: external/pcsx2/3rdparty/cpuinfo/deps/clog/LICENSE |
| `glfw/LICENSE.md` | `7593ce7c7be05f3a0589ebc78091ba3db70f82c7a4acaea15a0b70230247df2c` | local copy: external/_deps/raylib-src/src/external/glfw/LICENSE.md |
| `windows-sdk/sdk_license.rtf` | `0f4a26ac9dc50066f8a1bfeaaf3f092d1b9e4791df5487b9f3c31e7c3dc4d7f5` | local copy: Windows SDK 10.0.26100.0 Licenses/sdk_license.rtf |
| `windows-sdk/sdk_third_party_notices.rtf` | `ebb6640a8246b39b70322c5cec9aad7a71e86ea7b86c9c604d3a7f3ff1b30e89` | local copy: Windows SDK 10.0.26100.0 Licenses/sdk_third_party_notices.rtf |
| `raylib-bundled/NOTICES.txt` | `c89294ec244314f67e413976fcd12c9ffef1e0f3e71e30930bfd922984561734` | licence comments of raylib 5.5's src/external files |
| `llvm-third-party/BLAKE3-LICENSE` | `6a94bedb8b707ed97f6e310d0d015ab14e0683ffa0a612b02958581b9cc9fc0e` | https://raw.githubusercontent.com/llvm/llvm-project/5b10d2d74929eae78912771222c9855af97496f4/llvm/lib/Support/BLAKE3/LICENSE |
| `llvm-third-party/COPYRIGHT.regex` | `0424e57d4303164dc59a8509c20dae0518b853692e5c2b0e98b11816fdbc97c7` | https://raw.githubusercontent.com/llvm/llvm-project/5b10d2d74929eae78912771222c9855af97496f4/llvm/lib/Support/COPYRIGHT.regex |
| `llvm-third-party/xxhash-NOTICE.txt` | `4eca3924b5c7daab59e93307726c44b21de2de1b0df21acf0f6a62f48f149891` | the licence comment in https://raw.githubusercontent.com/llvm/llvm-project/5b10d2d74929eae78912771222c9855af97496f4/llvm/lib/Support/xxhash.cpp |
| `directx-headers/LICENSE` | `903df5512f7d02609fed0c780a9b704f5a3eeb6e4d84ebe42a29845c81899a3c` | https://raw.githubusercontent.com/microsoft/DirectX-Headers/v1.620.2/LICENSE |
| `libdeflate/COPYING` | `4ad69099cb4374836fd27583d9991e2838cd86b6e4666ab26b2d32582c91e73a` | https://raw.githubusercontent.com/ebiggers/libdeflate/v1.22/COPYING (vcpkg's version on the bundle's build date) |
| `libxml2/Copyright` | `c5c63674f8a83c4d2e385d96d1c670a03cb871ba2927755467017317878574bd` | https://raw.githubusercontent.com/GNOME/libxml2/v2.9.12/Copyright (version named by LLVM's build_llvm_release.bat) |
