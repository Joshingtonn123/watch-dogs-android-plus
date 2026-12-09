<p align="center">
  <img src="docs/icon_512.png" width="128" alt="Watch_Dogs Android Icon" />
</p>

# Watch_Dogs — Android ARM64 (Clean-Room Lazy JIT & Self-Build AOT)

**[Deutsch (README.de.md)](README.de.md)**

A clean-room x86-64 → ARM64 recompilation runtime for **Watch_Dogs** (PC Win64, Disrupt Engine, DirectX 11) on Android — offering **both** a prebuilt 100% clean-room **Lazy JIT APK** and a reproducible **Self-Build ARM64 AOT APK** path (with automatic Lazy-JIT fallback). No Wine, no Box64, no x86 emulator, and **zero copyrighted game files** in this repository or release APK.

> **Legal Notice:** You must own a legal PC copy of *Watch_Dogs* (Win64 DirectX 11, containing `bin/watch_dogs.exe`, `bin/Disrupt_b64.dll`, and `data_win64/`). The APK contains only open-source runtime/JIT/bridge code and compiles functions on-device from your own copy into a persistent local cache.

## Android ARM64 Hardware Screenshots (Samsung Galaxy Tab S8 Ultra · Adreno 730 · Android 16)

| Real-Time 3D May Stadium Gameplay (`Shoot Maurice.`) | Real-Time 3D Character & Lighting Close-Up |
|---|---|
| ![May Stadium 3D Gameplay](docs/shot_gameplay.jpg) | ![May Stadium 3D Scene](docs/shot_scene_3d.jpg) |

| 3D Main Menu (`v1.06.329` · `30.0 fps`) | Bilingual Android Launcher (DE / EN · SD Card Auto-Detect) |
|---|---|
| ![Watch_Dogs Main Menu](docs/shot_menu.jpg) | ![Watch_Dogs Android Launcher](docs/shot_launcher.jpg) |

> **Hardware Verification (`v0.1.0-lazy`, Samsung Galaxy Tab S8 Ultra `SM-X900` · Snapdragon 8 Gen 1 · Adreno 730 · 8 GB RAM · Android 16 · Auto System Vulkan):**
> - **Boot & Menus:** Warm boot in ~12–24 s from cached `wdjit-v1` ARM64 code (`~313 MB`), crisp Ubisoft intro, `Press Any Key`, and 3D Aiden Pearce Main Menu at **30.0 FPS**.
> - **Real-Time 3D Gameplay:** Loads 4,600+ Disrupt SM5.0 vertex/pixel/compute shaders through clean-room `D3DReflect`, plays opening cinematics (`bink2w64.dll`), and runs real-time third-person 3D May Stadium gameplay (`17–21.6 fps` on Adreno 730 at `720p` / `1280×800`, 48 kHz AAudio with `0` steady-state underruns).
> - **Controls, Saves & Lifecycle:** Verified virtual left stick movement, right stick camera rotation, face buttons, D-pad, auto-hide on physical gamepad, real Disrupt `FCbn` save creation & `Continue` reload in `Android/media/ch.plum.wdrecomp/saves/`, and clean `Quit to Desktop` → immediate relaunch without Force-Stop.
> - **Known Adreno 730 Stock Driver Note:** Samsung's legacy Qualcomm `v512.530` Vulkan 1.1 driver on Tab S8 Ultra can show minor reflective floor tile artifacts on glossy surfaces; newer Adreno 7xx/8xx Vulkan 1.3+ drivers, Mali, or user-imported custom Vulkan drivers (`.zip`/`.so` via Launcher) avoid this.

See [port/RECOMP_STATUS.md](port/RECOMP_STATUS.md) for the full host-verified vs. device-verified ledger.

## Features & Architecture
- **On-Device Cranelift ARM64 Lazy JIT (`jit/`, `wdjit-v1`):** `iced-x86` decoder + Cranelift `0.138` ARM64 backend with automatic chunk splitting, full `XMM0–XMM15` NEON vectorization, inline `LOCK`/atomic RMW/CAS, fused `CMP`/`TEST` branches, ARM64 x86-TSO ordering, Win64 SEH (`eh64.c`) + architectural `POPFQ` Trap Flag (`TF=0x100`) single-step support, and persistent disk code cache.
- **Direct3D 11 + Clean-Room `D3DReflect` → Vulkan (`gfx/dxvk/`, `gfx/hp_d3d11.cpp`, `runtime/src/d3d_reflect.c`):** DXVK-Native `1.9.2b` with complete DXBC SM5.0 reflection (`ID3D11ShaderReflection` / `ConstantBuffer` / `Variable` / `Type`), hardware `robustBufferAccess`/`robustness2`, full render-pass barriers & store ops, `d3d11.floatControls = False`, precision `30/60 FPS` frame pacer, mobile DXGI adapter identity normalization for `systemdetection64.dll`, and `libadrenotools` driver loader (`Auto`: bundled Turnip on Adreno 6xx, System Vulkan on Adreno 7xx/8xx & Mali, plus Custom `.zip`/`.so` import).
- **Win64 & Offline Ubisoft Connect Runtime (`runtime/src/`):** MSVC 2010 `MSVCR100.dll` + `MSVCP100.dll` ABI compatibility, clean-room PE Authenticode DER CN reader (`CryptQueryObject`), XAudio2 2.7 (`IXAudio2` → SDL3 AAudio 48 kHz stereo float), XInput 1.3 + Raw Input, and offline `uplay_r1_loader64.dll` with accessible saves in `Android/media/ch.plum.wdrecomp/saves/`.
- **Bilingual Android Launcher (`ch.plum.wdrecomp`):** Automatic English & German localization, SAF folder + ZIP/ZIP64 + removable SD-card import with fail-fast validation, `Low / Balanced / High` presets (`GamerProfile.xml`), `540p / 720p / 900p / 1080p / Native` scaling, `30 / 60 FPS` cap, Vulkan driver selector + `.zip`/`.so` import, Clear JIT Cache, isolated `:game` process for clean restarts, 1-Tap Copy Log, and **Export Log (GitHub)** via SAF.

## Required PC Files
Provide your own legal PC installation folder of **Watch_Dogs** (Win64 DirectX 11, ~14 GB) containing at minimum:
- `bin/watch_dogs.exe`
- `bin/Disrupt_b64.dll` (and companion DLLs `bink2w64.dll`, `systemdetection64.dll`, `GFSDK_SSAO.win64.dll`, `GFSDK_TXAA.win64.dll`)
- `data_win64/` (`common.dat`, `common.fat`, `worlds/`, `shaders/`, etc.)

Import via the Launcher (**Choose Folder** or **Choose Data Pack (ZIP)**), or copy via USB/SD card into:
- Internal / SD card: `Android/data/ch.plum.wdrecomp/files/game/`
- Or OBB: `Android/obb/ch.plum.wdrecomp/`

Saves are stored accessibly at `Android/media/ch.plum.wdrecomp/saves/`.

## Building from Source (Docker — Linux, macOS & Windows/WSL2)

### Option A: Clean-Room Lazy JIT APK (Zero PC Game Files Needed)
```sh
./build.sh --lazy
```
Outputs a 16-KiB-aligned, v2+v3-signed clean-room ARM64 APK (`0` lifted symbols) to `out/WatchDogs-Android-Lazy-<version>.apk` alongside `out/SHA256SUMS.txt`.

### Option B: Self-Build ARM64 AOT APK (With Automatic Lazy-JIT Fallback)
Precompiles your own PC copy into an ASLR-safe relocatable ARM64 AOT bundle embedded inside your personal APK (keeping full `wdjit-v1` Lazy-JIT fallback for runtime-unpacked code). **Never share or redistribute AOT APKs compiled from your game copy:**
```sh
./build.sh --aot "/path/to/Watch_Dogs"
# Optional: enable ARMv8.1+ LSE/FP16/DotProd instructions for modern Snapdragon 8 Gen 1/2/3/Elite:
./build.sh --aot "/path/to/Watch_Dogs" --caps 7
```
Outputs a 16-KiB-aligned, v2+v3-signed personal APK to `out/WatchDogs-Android-AOT-<version>.apk` alongside `out/SHA256SUMS.txt`.

Run the clean-tree check before committing:
```sh
python3 tools/audit_clean_tree.py
```

## License
Original runtime, JIT glue, Android launcher, and tools are licensed under the [MIT License](LICENSE). Third-party dependencies fetched at build time (`dxvk-native`, `SDL3`, `libadrenotools`, `Mesa Turnip`, `Cranelift`, `iced-x86`) retain their respective open-source licenses; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
