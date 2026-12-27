# Changelog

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
