# Changelog

## 1.1.0 — 2026-12-27

Performance, reliability, and studio workflow upgrade for **OBS Plexus Glow**:
- **Zero-stall GPU readbacks**: Double-buffered `gs_stagesurf_t[2]` for both Reactive Centroid tracking and the 80×45 Atmosphere Subject Collision Grid; collision readbacks are now automatically skipped when no Atmosphere particle source needs them and throttled by Performance Profile.
- **Hardened Subject, Group & Source references**:
  - Scene-qualified subject keys supporting recursive selection inside nested OBS Groups, with plan-derived `has_subject` (hidden/deleted subjects cleanly disable subject-dependent passes).
  - Rename-proof UUID + display-name source references for Reference, Reactive, and Audio sources (with backward-compatible migration).
  - Audio meter upgraded with weak-reference validation, UUID tracking, automatic reconnection on recreate, and a 120 ms silence decay timeout.
- **3-Band Frequency-Separated Audio DSP (`crates/glow-core/src/audio.rs`)**: Butterworth 2nd-order crossover separating **Bass (<180 Hz)**, **Mid (180–2200 Hz)**, and **Treble (>2200 Hz)** plus a beat onset detector (90 ms refractory window) assignable in the Compositor.
- **4 Live Lighting Snapshots (A–D) + OKLab Morph Transitions**: Save/recall looks with smooth `0–5 s` OKLab easing and **5 OBS Hotkeys** (`Snapshot A–D` + `Bypass All Lighting`).
- **9 Animated Light Behaviors** on `Plexus Scene Light`: `Candle`, `Faulty Neon`, `Lightning`, `Police`, `Breathing`, `TV`, `Lighthouse`, `Traffic`, and `Aquarium` with speed, amount, and phase controls.
- **Studio Lighting Controls**: Kelvin Color Temperature (`2000K–12000K` + G/M tint), per-light `Solo` / `Mute`, and 1-click **Generate 3-Point Studio Rig**.
- **Compositor Workflow & Diagnostics**: `Master Intensity` (`0–100%`), **3 Performance Profiles** (`Eco`, `Balanced`, `Quality / Cinematic` scaling light-field resolution, god-ray steps, and collision rate), and **6 Diagnostic Views** (`Final Output`, `50/50 Split`, `Subject / Rim / Light Mask`, `Bloom Field`, `16×9 Reactive Grid`, `Shadow & God-Rays Field`).
- **Modular 3-file Compositor split**: Separated `CompositorTypes.hpp`, `CompositorRenderer.cpp`, and `GlowCompositorFilter.cpp`.

## 1.0.0 — 2026-12-27

Initial release of **OBS Plexus Glow** by Marek (Plexus Forge):
- Zero-clone direct scene & OBS Group compositor supporting both **SDR** and **HDR (`GS_RGBA16F`)** color spaces, plus **Direct Filter Mode** on standalone sources.
- Packed 4-channel participation mask (`Subject`, `Rim Boundary w/ Ignore Source Borders`, `Light Receive`, `Reactive Weight`) plus on-demand `aux_policy_rt` (`Send Screen`, `Receive God Rays`, `Receive Screen`, `Protected Glow Spill`).
- 5 self-contained HLSL `.effect` shaders with **Dual-Kawase HDR light-field pyramid** (zero Python build step, ≤ 8 textures per pass).
- **4 OBS entries** in 1 zero-Qt6 DLL:
  - `Plexus Glow Compositor` (10 Quick Presets, **Multi-Light Studio Rig** up to 3 simultaneous lights, **Optical Light Wrap**, 5-style Rim Light incl. `360° Halo` & live `Reactive Source Centroid` tracking, 16×9 Spatial Ambilight, Audio Boost & Beat Flash, Spectral Color Match, Rational Tone Stage)
  - `Plexus Scene Light` (8 Quick Presets, **8 Light & Gobo modes** incl. GPU procedural `Foliage Canopy`, `Window Blinds`, `Cyber Slits / Grid`, `Water Caustics`, **`Custom Image Gobo`** w/ Cookie / Silhouette / Stained Glass modes, and 16-step gobo-modulated Volumetric God Rays)
  - `Plexus Atmosphere` (standalone + 3D depth-integrated, 10 modes incl. analytical SDF `Hearts` & `Stars`, fractured `Embers`, `Rain` w/ Subject splashes, splash variation & water sheen, 4×4 Custom Image/Emote atlas, **Interactive Source-Box Region** w/ edge feather, **Audio Beat Flare**, 3D Cast Light, Depth Guide, One-Shot Burst hotkey, Cross-Scene Link, and expandable `Show Advanced Settings`)
  - `Plexus Glow Controls` (per-source & inside-Group exclusion w/ real `Allow Glow Spill`, `Send/Receive Screen`, `Receive Light/Rays`, color tweaks, Color Match, and per-source `Custom Reactive Light`)
- Real-D3D11 headless GPU verification (`glow_check.exe`), PE export/import audit, OBS 33+ flattened ZIP, and Inno Setup 6 installer.
