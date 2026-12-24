# Notices and credits

**The Sims Legacy Collection** © Electronic Arts. This project contains no part of the game. The build recompiles the
executable of a copy the user owns (bought on Steam), after verifying its checksum; it undoes the Steam wrapper on a
copy in the local build folder so the code can be read, and the app reads the game's data from the user's copy.

This repository started from the Dungeon Siege II / Fallout: New Vegas recompiler (Dungeon Siege and Fallout are ©
their respective rights holders; no part of those games is included either).

Included, and part of the app:
- **SPIRV-Cross** (Apache-2.0, The Khronos Group and Arm): `recomp/third_party/spirv-cross`, turns the game's shaders into
  Metal's. https://github.com/KhronosGroup/SPIRV-Cross
- **Vulkan-Headers** (Apache-2.0 / MIT, The Khronos Group): `recomp/third_party/vulkan` (headers and the `vk.xml`
  registry the Vulkan thunks are generated from), vulkan-sdk-1.4.341.0. https://github.com/KhronosGroup/Vulkan-Headers
- **MojoShader** (zlib, Ryan C. Gordon): `recomp/third_party/mojoshader`. https://github.com/icculus/mojoshader
- **minimp3** (CC0): `recomp/third_party/minimp3`. https://github.com/lieff/minimp3

In the downloaded app only, to build the game on the player's Mac (`recomp/setup/make_toolkit.sh`):
- **LLVM, Clang and LLD** (Apache-2.0 with LLVM exceptions), with Polly (the same), isl and IMath (both MIT) in them. https://llvm.org
- **Python** (PSF License 2), built by python-build-standalone, with OpenSSL, SQLite, Expat, libffi, mpdecimal, bzip2, XZ
  Utils, libuuid, HACL* and BLAKE2 in it. https://www.python.org, https://github.com/astral-sh/python-build-standalone
- **Capstone** (BSD). https://www.capstone-engine.org

The app has the full license texts in `Contents/Resources/Licenses` (The Sims menu > Licenses...); `recomp/setup/licenses.py`
puts them there and the release check fails without them.

Used at build time (installed into `recomp/.venv` with pip, not redistributed here):
- **Capstone** (BSD) — disassembly for the recompiler. https://www.capstone-engine.org/
- **Unicorn** (GPL-2.0) — x86 emulation, used only by the test suite to compare the recompiled code with the original.
  https://www.unicorn-engine.org/

Specifications and prior work this project learned from:
- Microsoft's published Open Specifications for DirectPlay 8 ([MC-DPL8CS], [MC-DPL8R], [MC-DPLHP]), from which the
  multiplayer's network protocol is implemented; `recomp/tests/dp8test.c` uses their example packets.
- **SiegeFX** (GPL-3.0) and **OpenSiege** (GPL-3.0), open-source reimplementations of the engine; no code was taken
  from them.
- `src/dsr/dsr_snapshot.bin` holds the device answers of a Windows PC's own Direct3D 7 driver, for the earlier ports in
  this tree. The Sims draws with Vulkan and the app doesn't include it.
- The windows use fonts that ship with macOS (Avenir Next, Arial Rounded, Copperplate). The launch window's pictures are
  downloaded from the game's Steam store page on the player's Mac, or read from the player's own game files.
