<div align="center">

# OBS Plexus Glow

<img src="https://count.getloli.com/@marek-codex.obs-plexus-glow?theme=booru-lewd" alt="README image loads — anime counter" width="480" />

<br />

[![Latest Release](https://img.shields.io/github/v/release/Marek-Codex/obs-plexus-glow?style=flat-square&color=3CA0FF&label=Release)](https://github.com/Marek-Codex/obs-plexus-glow/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Marek-Codex/obs-plexus-glow/total?style=flat-square&color=A03CFF&label=Downloads)](https://github.com/Marek-Codex/obs-plexus-glow/releases)
[![Stars](https://img.shields.io/github/stars/Marek-Codex/obs-plexus-glow?style=flat-square&color=F0B35A&label=Stars)](https://github.com/Marek-Codex/obs-plexus-glow/stargazers)
![OBS Studio 33+](https://img.shields.io/badge/OBS%20Studio-33%2B-3CA0FF?style=flat-square&logo=obsstudio&logoColor=white)
![Rust + HLSL](https://img.shields.io/badge/Built%20with-Rust%20%2B%20HLSL-A03CFF?style=flat-square&logo=rust&logoColor=white)
![HDR GS_RGBA16F](https://img.shields.io/badge/Pipeline-HDR%20GS__RGBA16F-4ED6A7?style=flat-square)
![Zero Qt6](https://img.shields.io/badge/Qt6-None%20(Zero%20Bloat)-4ED6A7?style=flat-square)
![Windows x64](https://img.shields.io/badge/Windows-x64-07111C?style=flat-square&logo=windows&logoColor=white)
[![License: MIT](https://img.shields.io/badge/license-MIT-4ED6A7?style=flat-square)](LICENSE)
[![Twitch](https://img.shields.io/badge/Twitch-marekcodex-A03CFF?style=flat-square&logo=twitch&logoColor=white)](https://twitch.tv/marekcodex)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20Plexus%20Forge-3CA0FF?style=flat-square&logo=kofi&logoColor=white)](https://ko-fi.com/marekcodex)

</div>

HDR-ready **OBS Studio 33+** scene compositing, multi-light studio rigs, reactive spatial ambilight, 8 light & gobo modes, optical light wrap, and 3D depth-participating atmosphere — built in Rust + C++17 + HLSL with **zero Qt6 bloat** by **Plexus Forge** (**MarekCodex**).

> Instead of duplicating your entire OBS scene into hidden shadow scenes or dragging down GPU frame times with bloated pipelines, **OBS Plexus Glow** composites everything directly in linear/OKLab HDR (`GS_RGBA16F`) with double-buffered previous-frame readbacks, live morphing snapshots, coordinated studio environments, shareable `.plexusglow.json` packs, and **Plexus Director** live automation.

---

## What's Inside (4 Entries, 1 Tiny DLL)

| Entry in OBS | Type | Highlights |
| :--- | :--- | :--- |
| **`Plexus Glow Compositor`** | Effect Filter | Zero-clone direct scene & OBS Group compositor (`GS_RGBA16F` HDR + 10-bit/8-bit SDR in linear/OKLab), **10 Quick Presets**, **8 Coordinated Studio Environments**, **Drifting Fog**, **Scenery** (`Lightning Bolts`, `Stage Beams`, `Northern Lights`), **Glass & Lens** (`Rain on Glass`, `Heat Shimmer`, `Underwater Ripple`, `Lens Streaks`), **4 Live Snapshots (A–D)** w/ OKLab morphing, **Shareable `.plexusglow.json` Packs**, **Plexus Director** automation, **Multi-Light Rig (up to 3 lights)** w/ 1-click **3-Point Studio Rig**, **Optical Light Wrap**, **16×9 Spatial Ambilight** + **3-Band Audio DSP**, **5-Style Rim Light**, linked 3D Drop Shadow, Dual-Kawase Screen Effects, Spectral Color Match, and **Direct Filter Mode** on standalone sources. |
| **`Plexus Scene Light`** | Source | Interactive drag/scale/rotate 512×512 OBS source with optional `#3CA0FF` placement gizmo, **8 Quick Presets**, **Studio Kelvin Color Temp (`2000K–12000K` + G/M tint)**, **`Solo` / `Mute`**, **9 Animated Light Behaviors** (`Candle`, `Faulty Neon`, `Lightning`, `Police`, `Breathing`, `TV`, `Lighthouse`, `Traffic`, `Aquarium`, all flash-rate guarded), **8 Light & Gobo Modes** (`Spotlight`, `Light Wash`, `Directional Beam`, procedural GPU `Foliage Canopy` w/ 6 presets & seed shuffle, `Window Blinds / Venetian Gobo`, `Cyber Slits / Grid Gobo`, `Water Caustics`, **`Custom Image Gobo`** w/ Cookie / Silhouette / Stained Glass), and profile-scaled **Volumetric God Rays**. |
| **`Plexus Atmosphere`** | Source | Works **standalone** in any scene *and* **3D-depth-integrated** inside `Plexus Glow Compositor`! **11 Presets** (`Dust`, `Fireflies`, `Rain` w/ Subject splashes & water sheen, `Snow`, `Embers`, `Sakura Petals`, `Hearts`, `Stars`, `Bokeh Orbs`, `Chibi Cats`, `Custom Image / Emote Folder` 4×4 sprite atlas) across **13 particle shapes**, **Interactive Source-Box Region** (`Full Scene`, `Inside Source Box`, `Clipped to Source Box` w/ edge feather), **Audio Beat Flare**, 3D depth parallax + bokeh defocus + Depth Guide, Subject bounce/push/avoidance, 3D particle Cast Light, One-Shot Burst hotkey, and Cross-Scene Link continuity. |
| **`Plexus Glow Controls`** | Effect Filter | Per-source & **inside-OBS-Group** policy filter: `Exclude from Scene Glow` (w/ real **Allow Glow Spill**), `Exclude + Color / Reactive Tweaks`, or `Customize Participation` (`Send to Screen Effects`, `Receive Screen Effects`, `Receive Scene Light`, `Receive God Rays`, Exposure/Sat/Tint, Color Match, and per-source `Custom Reactive Light`). |

---

## Highlights (v1.2.0)

- **8 Coordinated Studio Environments:** 1-click **`Thunderstorm`**, **`Campfire`**, **`Underwater`**, **`Haunted`**, **`Outer Space`**, **`Cyberpunk Alley`**, **`Winter Cabin`**, and **`Concert Stage`** — each configures the full compositor look and idempotently spawns/updates its matching `[Env Light]` and `[Env Atmosphere]` sources.
- **Drifting Fog, Scenery & Glass/Lens (`scenery.effect`):** Layered **Drifting Fog** lit by your lamps, screens & Scene Light; behind-subject **Scenery** (`Lightning Bolts`, 1–8 moving 3D `Stage Beams`, folding `Northern Lights`); and **Glass & Lens** (`Rain on Glass` with refracting droplets & wiper trails, `Heat Shimmer`, `Underwater Ripple`, anamorphic `Lens Streaks`) — all off by default.
- **Live Snapshots & Shareable Studio Packs:** Save/recall **4 Snapshots (A–D)** with smooth `0–5 s` OKLab morph transitions and **5 OBS Hotkeys** (including `Bypass All Lighting`), or export/import complete rigs as **`.plexusglow.json`** packs.
- **Plexus Director & External Triggers:** Built-in **Mic Voice Key Lift**, **Bass Beat Atmosphere Burst**, **Scene Activation Fade-In**, plus a global `libobs` `proc_handler` hook (`void plexus_glow_trigger(string target, string action, out bool success)`) supporting `snapshot_a`–`snapshot_d`, `save_snapshot_a`–`save_snapshot_d`, `env_1`–`env_8`, `burst`, `bypass_on`, `bypass_off`, and `bypass_toggle`.
- **11 Atmosphere Presets & 13 Particle Shapes:** Includes sticker-style **`Chibi Cats`** (`Cat Head`), refractive **`Air Bubble`**, six-armed in-focus snow crystals, motion-blurred rain streaks, glowing ember chips, and 3D depth-of-field parallax.
- **Photosensitivity Guard & True 10-bit / HDR Support:** All 9 animated light behaviors are hard-capped to **`<= 3` flashes/sec** at any speed (with a smooth red/blue `Police` beacon sweep), and 10-bit SDR & HDR (`PQ` / `GS_RGBA16F`) canvases preserve exposure cleanly.
- **Zero-Waste Engine:** Double-buffered previous-frame GPU readbacks (auto-skipped when unused), **3 Performance Profiles** (`Eco`, `Balanced`, `Quality / Cinematic`), **6 Diagnostic Views**, **3-Band Audio DSP** with weak-ref auto-recovery, persistent rename-proof **UUID source references**, and **zero Qt6 dependencies**.

---

## 10 Compositor Quick Presets

1. **Studio Rim & Key** — Clean dual-side soft rim, dropped background exposure, natural shadow separation & subtle light wrap
2. **Ambilight Gamer** — Live reactive spatial color matching, auto-exposure, reactive rim bleed, audio pulse & light wrap
3. **Dappled Sunlight Canopy** — Warm sunlight tone tuned for procedural GPU foliage shadows & canopy god rays
4. **Noir Window Blinds** — High-contrast monochrome with sharp venetian gobo lighting
5. **Cozy Rainy Night** — Cool blue nocturnal diffusion with soft atmospheric rim & light wrap
6. **Cyberpunk Neon Wash** — Vibrant highlight glow, 360° magenta halo rim, and audio-reactive boost
7. **Campfire Warmth** — Under-lit warm amber rim with dark moody background
8. **Dreamy Cinema Diffusion** — Broad Dual-Kawase halation with subsurface wrap & optical light wrap
9. **VTuber Stage Pop** — Crisp dual-side sharp `#3CA0FF` rim, vibrance lift, and audio reactivity
10. **Natural Color Match** — Spectral color-match integration with gentle reactive exposure & strong light wrap

---

## Installation

### Option A: Windows Installer (Recommended)
1. Download **`obs-plexus-glow-1.2.0-windows-x64-installer.exe`** from [Releases](https://github.com/Marek-Codex/obs-plexus-glow/releases).
2. Close OBS Studio and run the installer.
   - Uses the official **OBS Studio 33+ flattened layout** (`obs-plexus-glow\obs-plexus-glow.dll` + `data\`, no `bin\64bit\`).

### Option B: Portable ZIP
1. Download **`obs-plexus-glow-1.2.0-windows-x64.zip`** from [Releases](https://github.com/Marek-Codex/obs-plexus-glow/releases).
2. Close OBS Studio and extract the `obs-plexus-glow` folder into:
   - **Standard Windows OBS:** `C:\ProgramData\obs-studio\plugins\` → `C:\ProgramData\obs-studio\plugins\obs-plexus-glow\obs-plexus-glow.dll` + `data\`
   - **Portable OBS (`portable_mode` / `--portable`):** `<OBS root>\plugins\` *(portable OBS ignores `ProgramData`)*
3. If upgrading via ZIP from an older layout, delete any legacy `obs-plexus-glow\bin\64bit\` folder after extracting so OBS loads only the flattened DLL cleanly.
4. Reopen OBS Studio.

---

## Quick Setup

1. Add **`Plexus Glow Compositor`** as an **Effect Filter** on your Scene, OBS Group, or directly on a webcam/VTuber source.
2. Check your Subject sources (including inside nested OBS Groups), or pick a **Quick Preset** to get started immediately.
3. Add **`Plexus Scene Light`** sources for 3D volumetric gobos/spotlights, **`Plexus Atmosphere`** for depth-aware particles, or **`Plexus Glow Controls`** on HUD/overlays to exclude or customize participation.

---

## Under the Hood

- **Zero-dependency Rust core (`crates/glow-core`)**: OKLab/sRGB color math, Kelvin temperature (`2000K–12000K`), Rational ToneModel, 3-band Butterworth audio crossover + beat onset detector, procedural light behavior & canopy mesh generation, 3D particle simulation, and presets.
- **C ABI staticlib (`crates/obs-glow-ffi`)**: Thin `extern "C"` bridge compiled statically into `obs-plexus-glow.dll` (`10/10` required OBS exports).
- **Native C++17 `libobs` host (`src/`)**: Modular compositor split (`CompositorTypes.hpp`, `CompositorRenderer.cpp`, `StudioEnvironment.cpp`, `GlowCompositorFilter.cpp`), double-buffered previous-frame `gs_stagesurf_t` readbacks, persistent rename-proof UUID source tracking, weak-ref audio auto-recovery, and **zero Qt6 dependencies**.
- **6 standalone HLSL `.effect` shaders (`data/shaders/`)**: Self-contained HDR (`GS_RGBA16F`) & SDR Dual-Kawase light-field pyramid, volumetric god rays, reactive grid, canopy, scenery & lens (`scenery.effect`), and particle shaders with zero `#include` directives and `<= 8` textures per pass.

### Workspace Layout

```text
obs-plexus-glow/
├── crates/glow-core/     # Zero-dep pure-Rust: OKLab/sRGB, Audio DSP, ToneModel, Canopy mesh, 3D Particles, Presets
├── crates/obs-glow-ffi/  # Thin extern "C" staticlib bridge (obs_glow_ffi.lib)
├── include/glow_ffi.h    # Shared C99/C++17 ABI header
├── data/shaders/         # 6 self-contained HLSL .effect shaders (zero Python, zero #include, <= 8 textures/pass)
├── data/locale/          # OBS locale strings (en-US.ini)
├── src/                  # Native libobs C++17 compositor, lights, atmosphere & controls (zero Qt6)
├── tools/glow_check.cpp  # Headless libobs + libobs-d3d11 GPU E2E pixel verifier
└── installer/            # Inno Setup 6 script & PE-audited packaging script
```

---

## Building & Packaging from Source

Requires Windows x64, Rust (`stable-x86_64-pc-windows-msvc`), Visual Studio 2022 Build Tools (C++ + CMake + Ninja), and optionally [Inno Setup 6](https://jrsoftware.org/isinfo.php) for the `.exe` installer.

```powershell
# 1. Seed .deps\obs from sibling plugin workspace (no Qt6 required)
.\scripts\bootstrap-deps.ps1

# 2. Run Rust tests + clippy + release build (obs-plexus-glow.dll + glow_check.exe)
.\scripts\build.ps1

# 3. Run headless real-D3D11 libobs GPU verification across all 4 entries & 6 shaders
.\scripts\test-gpu.ps1

# 4. Full release package (build + GPU check + dumpbin PE audit + ZIP + installer + SHA256SUMS.txt)
.\installer\package.ps1

# 5. Optional local install into C:\ProgramData\obs-studio\plugins\obs-plexus-glow\ (close OBS first)
.\install.ps1
```

---

## Credits & Inspiration

- Inspired in concept by [parka6060/glowbox](https://github.com/parka6060/glowbox), built independently from scratch as part of the Plexus Forge suite alongside [**obs-plexus-fx**](https://github.com/Marek-Codex/obs-plexus-fx) and [**obs-plexus-blur**](https://github.com/Marek-Codex/obs-plexus-blur).

---

## Stats & Star History

<div align="center">
<a href="https://star-history.com/#Marek-Codex/obs-plexus-glow&Date">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=Marek-Codex/obs-plexus-glow&type=Date&theme=dark" />
    <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=Marek-Codex/obs-plexus-glow&type=Date" />
    <img alt="OBS Plexus Glow Star History Chart" src="https://api.star-history.com/svg?repos=Marek-Codex/obs-plexus-glow&type=Date" width="600" />
  </picture>
</a>

<br />

![Last Commit](https://img.shields.io/github/last-commit/Marek-Codex/obs-plexus-glow?style=flat-square&color=3CA0FF&label=Last%20Commit)
![Repo Size](https://img.shields.io/github/repo-size/Marek-Codex/obs-plexus-glow?style=flat-square&color=A03CFF&label=Repo%20Size)
![Commit Activity](https://img.shields.io/github/commit-activity/m/Marek-Codex/obs-plexus-glow?style=flat-square&color=4ED6A7&label=Commits%2Fmo)

</div>

> The README badges and anime counter are external images served by Shields.io and Moe Counter; the counter tracks image loads, not unique installs.

---

## Community & Support

Built by **MarekCodex** under **Plexus Forge** for the **Codex Plexus** community (*Guardians of Codex*).

- **Twitch:** [twitch.tv/marekcodex](https://twitch.tv/marekcodex)
- **Hub:** [marekcodex.tv](https://marekcodex.tv)
- **Ko-fi:** [ko-fi.com/marekcodex](https://ko-fi.com/marekcodex)

Licensed under the [MIT License](LICENSE).
