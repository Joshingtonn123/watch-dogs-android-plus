<p align="center">
  <img src="docs/icon_512.png" width="128" alt="Watch_Dogs Android Icon" />
</p>

# Watch_Dogs — Android ARM64 (Clean-Room Lazy JIT & Self-Build AOT)

**[English (README.md)](README.md)**

Eine Clean-Room x86-64 → ARM64 Rekompilierungs-Laufzeitumgebung für **Watch_Dogs** (PC Win64, Disrupt Engine, DirectX 11) auf Android — wahlweise als vorgefertigte 100 % Clean-Room **Lazy-JIT-APK** oder als reproduzierbare **Self-Build ARM64 AOT-APK** (mit automatischem Lazy-JIT-Fallback). Kein Wine, kein Box64, kein x86-Emulator und **null urheberrechtlich geschützte Spieldateien** in diesem Repository oder der Release-APK.

> **Rechtlicher Hinweis:** Du benötigst deine eigene legale PC-Kopie von *Watch_Dogs* (Win64 DirectX 11 mit `bin/watch_dogs.exe`, `bin/Disrupt_b64.dll` und `data_win64/`). Die APK enthält ausschließlich Open-Source-Laufzeitcode und kompiliert Funktionen direkt auf dem Gerät aus deiner eigenen Kopie in einen lokalen Cache.

## Android ARM64 Hardware-Screenshots (Samsung Galaxy Tab S8 Ultra · Adreno 730 · Android 16)

| Echtzeit-3D-Gameplay im May Stadium (`Shoot Maurice.`) | Echtzeit-3D-Nahaufnahme (Beleuchtung & Charaktere) |
|---|---|
| ![May Stadium 3D Gameplay](docs/shot_gameplay.jpg) | ![May Stadium 3D Szene](docs/shot_scene_3d.jpg) |

| 3D-Hauptmenü (`v1.06.329` · `30.0 fps`) | Zweisprachiger Android-Launcher (DE / EN · SD-Karte) |
|---|---|
| ![Watch_Dogs Hauptmenü](docs/shot_menu.jpg) | ![Watch_Dogs Android Launcher](docs/shot_launcher.jpg) |

> **Hardware-Verifikation (`v0.1.0-lazy`, Samsung Galaxy Tab S8 Ultra `SM-X900` · Snapdragon 8 Gen 1 · Adreno 730 · 8 GB RAM · Android 16 · Auto System-Vulkan):**
> - **Start & Menüs:** Warmstart in ca. 12–24 s aus dem `wdjit-v1`-ARM64-Cache (`~313 MB`), sauberes Ubisoft-Intro, `Press Any Key` und 3D-Hauptmenü mit Aiden Pearce bei **30,0 FPS**.
> - **Echtzeit-3D-Gameplay:** Reflektiert über 4.600 Disrupt-SM5.0-Vertex-/Pixel-/Compute-Shader über Clean-Room `D3DReflect`, spielt Intro-Videosequenzen (`bink2w64.dll`) flüssig ab und läuft im spielbaren 3D-May-Stadium (`17–21,6 fps` auf Adreno 730 bei `720p` / `1280×800`, 48 kHz AAudio mit `0` Underruns im Dauerbetrieb).
> - **Steuerung, Spielstände & Lebenszyklus:** Verifiziert mit virtuellem linkem Stick, rechtem Kamera-Stick, Aktionstasten, Steuerkreuz, automatischem Ausblenden bei physischem Gamepad, echten Disrupt-`FCbn`-Spielständen inkl. `Continue`-Neuladen in `Android/media/ch.plum.wdrecomp/saves/` sowie sauberem Beenden & Neustart ohne „Stopp erzwingen“.
> - **Hinweis zum Adreno-730-Systemtreiber:** Samsungs älterer Qualcomm-`v512.530`-Vulkan-1.1-Treiber auf dem Tab S8 Ultra kann auf glänzenden Böden vereinzelte Kachelartefakte zeigen; neuere Adreno-7xx/8xx-Vulkan-1.3+-Treiber, Mali oder selbst importierte Custom-Vulkan-Treiber (`.zip`/`.so` direkt im Launcher) umgehen dies.

Siehe [port/RECOMP_STATUS.md](port/RECOMP_STATUS.md) für den vollständigen Verifikationsbericht.

## Funktionen & Architektur
- **On-Device Cranelift ARM64 Lazy JIT (`jit/`, `wdjit-v1`):** `iced-x86`-Decoder + Cranelift-`0.138`-ARM64-Backend mit automatischer Funktionsaufteilung, voller `XMM0–XMM15`-NEON-Vektorisierung, Inline-Atomics, fusionierten `CMP`/`TEST`-Sprüngen, ARM64-x86-TSO-Ordnung, Win64-SEH (`eh64.c`) + architektonischem `POPFQ`-Trap-Flag (`TF=0x100`) und persistentem Code-Cache.
- **Direct3D 11 + Clean-Room `D3DReflect` → Vulkan (`gfx/dxvk/`, `gfx/hp_d3d11.cpp`, `runtime/src/d3d_reflect.c`):** DXVK-Native `1.9.2b` mit vollständiger DXBC-SM5.0-Shader-Reflexion, Hardware-`robustBufferAccess`/`robustness2`, vollen Render-Pass-Barrieren, `d3d11.floatControls = False`, präzisem `30/60 FPS`-Frame-Pacer, mobiler DXGI-Adapter-Identität für `systemdetection64.dll` und `libadrenotools`-Treiber-Loader (`Auto`: gebündeltes Turnip auf Adreno 6xx, System-Vulkan auf Adreno 7xx/8xx & Mali, plus Custom-`.zip`/`.so`-Import).
- **Win64- & Offline-Ubisoft-Connect-Runtime (`runtime/src/`):** MSVC-2010-`MSVCR100.dll` + `MSVCP100.dll`-ABI-Kompatibilität, Clean-Room-PE-Authenticode-CN-Reader (`CryptQueryObject`), XAudio2 2.7 (`IXAudio2` → SDL3 AAudio 48 kHz Stereo-Float), XInput 1.3 + Raw Input und Offline-`uplay_r1_loader64.dll` mit zugänglichen Spielständen unter `Android/media/ch.plum.wdrecomp/saves/`.
- **Zweisprachiger Android-Launcher (`ch.plum.wdrecomp`):** Automatisch Deutsch & Englisch, SAF-Ordner- + ZIP/ZIP64- + SD-Karten-Import mit Validierung, `Niedrig / Ausgewogen / Hoch`-Presets (`GamerProfile.xml`), `540p / 720p / 900p / 1080p / Nativ`-Skalierung, `30 / 60 FPS`-Limit, Vulkan-Treiberwahl + `.zip`/`.so`-Import, JIT-Cache leeren, isolierter `:game`-Prozess für saubere Neustarts, 1-Tap-Log-Kopie und **Log für GitHub exportieren** via SAF.

## Benötigte PC-Dateien
Du benötigst deinen eigenen legalen PC-Installationsordner von **Watch_Dogs** (Win64 DirectX 11, ca. 14 GB) mit mindestens:
- `bin/watch_dogs.exe`
- `bin/Disrupt_b64.dll` (sowie `bink2w64.dll`, `systemdetection64.dll`, `GFSDK_SSAO.win64.dll`, `GFSDK_TXAA.win64.dll`)
- `data_win64/` (`common.dat`, `common.fat`, `worlds/`, `shaders/` usw.)

Import direkt im Launcher (**Ordner wählen** oder **Datenpaket (ZIP) wählen**) oder per USB/SD-Karte kopieren nach:
- Interner Speicher / SD-Karte: `Android/data/ch.plum.wdrecomp/files/game/`
- Oder OBB: `Android/obb/ch.plum.wdrecomp/`

Spielstände liegen frei zugänglich unter `Android/media/ch.plum.wdrecomp/saves/`.

## Selbst kompilieren (Docker — Linux, macOS & Windows/WSL2)

### Option A: Clean-Room Lazy-JIT-APK (ohne PC-Spieldateien)
```sh
./build.sh --lazy
```
Erzeugt eine 16-KiB-ausgerichtete, v2+v3-signierte Clean-Room-ARM64-APK (`0` geliftete Symbole) unter `out/WatchDogs-Android-Lazy-<version>.apk` inkl. `out/SHA256SUMS.txt`.

### Option B: Self-Build ARM64 AOT-APK (mit automatischem Lazy-JIT-Fallback)
Vorkompiliert deine eigene PC-Kopie in ein ASLR-sicheres relozierbares ARM64-AOT-Bundle direkt in deine persönliche APK. **AOT-APKs aus deiner eigenen Spielkopie niemals weitergeben:**
```sh
./build.sh --aot "/pfad/zu/Watch_Dogs"
# Optional mit ARMv8.1+ LSE/FP16/DotProd für moderne Snapdragon 8 Gen 1/2/3/Elite:
./build.sh --aot "/pfad/zu/Watch_Dogs" --caps 7
```

Vor jedem Commit den Clean-Tree-Audit ausführen:
```sh
python3 tools/audit_clean_tree.py
```

## Lizenz
Eigene Laufzeit, JIT-Glue, Android-Launcher und Tools stehen unter der [MIT-Lizenz](LICENSE). Drittanbieter-Abhängigkeiten (`dxvk-native`, `SDL3`, `libadrenotools`, `Mesa Turnip`, `Cranelift`, `iced-x86`) behalten ihre jeweiligen Open-Source-Lizenzen; Details siehe [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
