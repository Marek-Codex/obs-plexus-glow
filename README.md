<div align="center">

![visitors](https://count.getloli.com/@Marek-Codex-obs-plexus-glow?name=Marek-Codex-obs-plexus-glow&theme=booru-lewd&padding=7&offset=0&align=top&scale=1&pixelated=1&darkmode=auto)

# OBS Plexus Glow

**HDR-ready OBS Studio 33+ scene compositing, multi-light studio rigs, reactive spatial ambilight, 8 light & gobo modes, optical light wrap, and 3D depth-participating atmosphere — zero Qt6 bloat.**

[![Release](https://img.shields.io/github/v/release/Marek-Codex/obs-plexus-glow?color=3CA0FF&style=flat-square)](https://github.com/Marek-Codex/obs-plexus-glow/releases)
[![CI](https://img.shields.io/github/actions/workflow/status/Marek-Codex/obs-plexus-glow/ci.yml?branch=main&style=flat-square)](https://github.com/Marek-Codex/obs-plexus-glow/actions)
![OBS Studio 33+](https://img.shields.io/badge/OBS%20Studio-33%2B-3CA0FF?style=flat-square&logo=obsstudio&logoColor=white)
![Rust + C++17](https://img.shields.io/badge/Built%20with-Rust%20%2B%20HLSL-A03CFF?style=flat-square&logo=rust&logoColor=white)
![HDR GS_RGBA16F](https://img.shields.io/badge/Pipeline-HDR%20GS__RGBA16F-4ED6A7?style=flat-square)
![Zero Qt6](https://img.shields.io/badge/Qt6-None%20(Zero%20Bloat)-4ED6A7?style=flat-square)
![Windows x64](https://img.shields.io/badge/Windows-x64-07111C?style=flat-square&logo=windows&logoColor=white)
[![License: MIT](https://img.shields.io/badge/license-MIT-A4A7AE?style=flat-square)](LICENSE)

</div>

---

A free, lightweight, open-source **OBS Studio 33+** lighting, compositing, and atmosphere plugin built by **Plexus Forge** (**MarekCodex**) — engineered around a zero-dependency Rust math & simulation core, a native C++17 `libobs` host with zero shadow-scene cloning, and 5 self-contained HLSL `.effect` shaders running in linear/OKLab HDR (`GS_RGBA16F`).

*(Inspired in concept by [parka6060/glowbox](https://github.com/parka6060/glowbox), built independently from scratch as part of the Plexus Forge suite alongside [**obs-plexus-fx**](https://github.com/Marek-Codex/obs-plexus-fx) and [**obs-plexus-blur**](https://github.com/Marek-Codex/obs-plexus-blur).)*

---

## What's Inside (4 Entries, 1 Tiny DLL)

| Entry in OBS | Type | Highlights |
| :--- | :--- | :--- |
| **`Plexus Glow Compositor`** | Effect Filter | Zero-clone direct scene & OBS Group compositor (`GS_RGBA16F` HDR + SDR linear/OKLab), **10 Quick Presets**, **Multi-Light Studio Rig (up to 3 simultaneous lights)**, **Optical Light Wrap**, **16×9 Spatial Ambilight** + Asymmetric Auto-Exposure + **Audio Boost / Beat Flash**, **5-Style Rim Light** (`360° Halo`, `Ignore Source Borders`, live `Reactive Source Centroid` tracking), linked 3D Drop Shadow, Dual-Kawase Screen Effects (`Soft Light`, `Diffusion`, `Highlight Glow`), Spectral Color Match, and Rational Tone Stage. Also works in **Direct Filter Mode** on standalone sources! |
| **`Plexus Scene Light`** | Source | Interactive drag/scale/rotate 512×512 OBS source with optional `#3CA0FF` placement gizmo, **8 Quick Presets**, **8 Light & Gobo Modes** (`Spotlight`, `Light Wash`, `Directional Beam`, procedural GPU `Foliage Canopy` w/ 6 presets & seed shuffle, `Window Blinds / Venetian Gobo`, `Cyber Slits / Grid Gobo`, `Water Caustics`, **`Custom Image Gobo`** w/ Cookie / Silhouette / Stained Glass modes), and **16-step gobo-modulated Volumetric God Rays**. |
| **`Plexus Atmosphere`** | Source | Works **standalone** in any scene *and* **3D-depth-integrated** inside `Plexus Glow Compositor`! **10 Presets** (`Dust`, `Fireflies`, `Rain` w/ Subject splashes & water sheen, `Snow`, `Embers` w/ cooling ash, `Sakura Petals`, analytical SDF `Hearts`, analytical SDF `Stars`, `Bokeh Orbs`, `Custom Image / Emote Folder` 4×4 sprite atlas), **Interactive Source-Box Region** (`Full Scene`, `Inside Source Box`, `Clipped to Source Box` w/ edge feather), **Audio Beat Flare**, 3D depth placement + bokeh defocus + Depth Guide, Subject bounce/push/avoidance, 3D particle Cast Light, One-Shot Burst hotkey, and Cross-Scene Link continuity. |
| **`Plexus Glow Controls`** | Effect Filter | Per-source & **inside-OBS-Group** policy filter: `Exclude from Scene Glow` (w/ real **Allow Glow Spill**), `Exclude + Color / Reactive Tweaks`, or `Customize Participation` (`Send to Screen Effects`, `Receive Screen Effects`, `Receive Scene Light`, `Receive God Rays`, Exposure/Sat/Tint, Color Match, and per-source `Custom Reactive Light`). |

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

## Quick Start & Installation

1. **Installer (recommended):** Download `obs-plexus-glow-1.0.0-windows-x64-installer.exe` and run it (close OBS Studio first).
2. **Portable ZIP:** Extract `obs-plexus-glow` (`obs-plexus-glow.dll` + `data\`) into:
   - Standard OBS Studio: `C:\ProgramData\obs-studio\plugins\`
   - **Portable OBS (`portable_mode` / `--portable`):** `<OBS root>\plugins\` *(portable OBS ignores `ProgramData`)*
3. Reopen OBS Studio and add **`Plexus Glow Compositor`** as an Effect Filter on your scene (or directly on a webcam/VTuber source), then add **`Plexus Scene Light`**, **`Plexus Atmosphere`**, or **`Plexus Glow Controls`** as needed.

---

## Building & Verifying from Source

Requires Windows x64, Rust (`stable-x86_64-pc-windows-msvc`), Visual Studio 2022 Build Tools (C++ + CMake + Ninja), and optionally [Inno Setup 6](https://jrsoftware.org/isinfo.php).

```powershell
# 1. Seed .deps\obs from sibling plugin workspace (no Qt6 required)
.\scripts\bootstrap-deps.ps1

# 2. Run Rust tests + clippy + release build (obs-plexus-glow.dll + glow_check.exe)
.\scripts\build.ps1

# 3. Run headless real-D3D11 libobs GPU verification across all 4 entries & 5 shaders
.\scripts\test-gpu.ps1

# 4. Full release package (build + GPU check + dumpbin PE audit + ZIP + installer + SHA256SUMS.txt)
.\installer\package.ps1

# 5. Install locally into C:\ProgramData\obs-studio\plugins\obs-plexus-glow\ (close OBS first)
.\install.ps1
```

---

## Architecture

```text
obs-plexus-glow/
├── crates/glow-core/     # Zero-dep pure-Rust: OKLab/sRGB, ToneModel, Spotlight/Rim/Kawase, Canopy mesh, 3D Particles, Presets
├── crates/obs-glow-ffi/  # Thin extern "C" staticlib bridge (obs_glow_ffi.lib)
├── include/glow_ffi.h    # Shared C99/C++17 ABI header
├── data/shaders/         # 5 self-contained HLSL .effect shaders (zero Python, zero #include, <= 8 textures/pass)
├── data/locale/          # OBS locale strings (en-US.ini)
├── src/                  # Native libobs C++17 filters & sources (zero Qt6, zero shadow-scene cloning)
├── tools/glow_check.cpp  # Headless libobs + libobs-d3d11 GPU E2E pixel verifier
└── installer/            # Inno Setup 6 script & PE-audited packaging script
```

## Star History

[![Star History Chart](https://api.star-history.com/svg?repos=Marek-Codex/obs-plexus-glow&type=Date)](https://star-history.com/#Marek-Codex/obs-plexus-glow&Date)

---

<div align="center"><sub>Built by <b>Marek (Plexus Forge)</b> · MIT License</sub></div>
