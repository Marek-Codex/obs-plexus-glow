# Changelog

## 1.2.0 — 2026-12-27

Stabilization fixes plus coordinated environments, shareable studio packs, and lightweight live automation:
- **Snapshot morph & persistence fixes**:
  - Recalled snapshots now write back directly into `obs_data_t` (and refresh open Properties UI), and unrelated property edits (`perf_profile`, `debug_view`, `audio_source`, etc.) no longer cancel an active OKLab morph transition or revert the recalled look.
  - Persistent UUID + renamed display-name writeback into `obs_data_t` for Reference, Reactive, and Audio sources, plus dropdown sync on Properties open so rename protection survives restarts and UI refreshes.
  - Replaced the placeholder snapshot test in `glow_check.cpp` with a real 3-point morph verification (`snapB != morphMid`, `snapA != morphMid`, `morphEnd == snapA`, and post-tweak persistence).
  - Updated GPU readback phrasing to accurately describe **double-buffered previous-frame readbacks** pending sustained GPU saturation benchmarks.
- **8 Coordinated Studio Environments** (`src/StudioEnvironment.cpp`): 1-click `Thunderstorm`, `Campfire`, `Underwater`, `Haunted`, `Outer Space`, `Cyberpunk Alley`, `Winter Cabin`, and `Concert Stage` (sweeping Stage Beams in haze with a steady warm spot on the Subject) configuring the compositor look plus idempotently updating/spawning `<SceneName> [Env Light]` and `<SceneName> [Env Atmosphere]`.
- **Shareable `.plexusglow.json` Studio Packs**: Zero-dep export/import using `libobs` safe JSON APIs (`obs_data_save_json_pretty_safe` / `obs_data_create_from_json_file_safe`) storing compositor look/profile/director settings, all 4 snapshots, and resolution-normalized lights + atmospheres.
- **Plexus Director (Live Automation)**: `Mic Voice Key Lift` (midrange envelope on Subject Exposure), `Bass Beat Triggers Atmosphere Burst` (1.25 s cooldown), `Scene Activation Fade-In` (`info.activate`), and a global `libobs` `proc_handler` endpoint `plexus_glow_trigger(target, action, out success)` supporting snapshots, bypass, bursts, and environments.
- **Photosensitivity guard**: `Police`, `Faulty Neon`, `Lightning`, `Candle`, and `TV` light behaviors are rate-capped so none exceeds 3 flashes per second at any Speed setting. `Police` is now a soft red/blue beacon sweep instead of a ~19 Hz strobe.
- **Shader correctness**:
  - Rim Light no longer floods the scene when no Subject is visible; `Master Intensity`, split view, and scene fade-in no longer fade protected chat / alerts.
  - `Light Wash` lights the canvas at normal sizes; `Directional` is a beam whose width follows the light size (use `Full-Scene Coverage` for the previous full fill).
  - Drop Shadows render without a Scene Light and when linked to Wash, Directional, and gobo lights.
  - Brightness / Contrast no longer turn highlights black, and Contrast pivots on perceptual mid-grey.
  - HDR canvases keep their exposure when the compositor activates.
  - Glow keeps its energy as `Light Spread` widens (glow looks retuned to suit); `Soft Light` and `Diffusion` no longer darken the picture.
  - Standalone Atmosphere shows the picked color; particle halos no longer end in a visible square; hearts and snow draw cleanly.
- **Drifting Fog** (Compositor): slow, layered fog that sits behind the Subject with only a thin veil in front. Lamps, screens, and the first Scene Light (including its gobo and the Subject's shadow) shine through it. Amount, color, height, drift speed, and light controls; off by default, resolution follows the Performance Profile.
- **Rim Light follows the body**: thicker where the Subject faces the light, tapering around the form and spilling softly inward, instead of an even outline.
- **Particle depth**: a few large out-of-focus particles near the lens, smaller hazier ones far away, with matching parallax. Rain, snow, and petals now fill the whole frame instead of bunching at the top. Large in-focus snow shows six-armed crystals; embers are hot streaks that cool from yellow to red.
- **Environment fixes**: each Studio Environment now loads its full particle recipe (rain is rain again, not soft dots), `Outer Space` and `Winter Cabin` particles really sit behind the Subject, and nothing carries over from the previously applied environment. Re-applying an environment resets its `[Env Light]` and `[Env Atmosphere]` sources.
- **Scenery Behind You** (Compositor), all off by default:
  - `Lightning Bolts`: forked bolts that light the room and strike in step with a Scene Light using the Lightning behavior, within the 3-flashes-per-second limit.
  - `Stage Beams`: 1–8 two-color moving heads, traced as real 3D cones of light. They glide between formations and hold them, brighten when they swing towards the camera, drift with haze, and land as pools on the wall and floor.
  - `Northern Lights`: folding curtains with adjustable colors, reach, and speed.
  - All three sit behind the Subject and glow through Drifting Fog. Their light also spills onto the Subject's outline, and beams and Northern Lights tint the room.
- **Glass & Lens** (Compositor), all off by default: `Rain on Glass` (droplets that refract the room and runners that wipe trails, behind the Subject unless you bring it in front), `Heat Shimmer`, `Underwater Ripple`, and anamorphic `Lens Streaks`.
- **More believable particles**: rain is a soft motion-blurred streak instead of a solid rod, embers are glowing chips instead of ribbons, and a new `Air Bubble` shape (used by `Underwater`) has a clear middle, bright rim, and reflections.
- **Chibi Cats** particle preset and `Cat Head` shape: sticker-style cat heads with four random faces, blush, and optional forehead stripes. The color picker sets the fur.
- **Caustics** now curve and pinch like real water instead of forming straight-edged cells.
- `Underwater`, `Cyberpunk Alley`, and `Concert Stage` use a thinner, softer rim light.
- **God rays redone**: smooth shafts that fan out from a spotlight or run parallel for directional light, thinning with distance, instead of blocky bands. Blinds, canopy, and grid patterns soften naturally in the air.
- **Spotlight falloff redone**: a hot center with a wide penumbra that follows `Softness`, so soft spotlights no longer show a visible ring. Hard spotlights stay crisp.
- `Thunderstorm`, `Campfire`, `Underwater`, `Haunted`, `Outer Space`, and `Cyberpunk Alley` use the new effects.
- Second and third Scene Lights now respect the Subject, Color Match, and canvas shape like the first one.
- **Pixel-correctness checks** in `glow_check.cpp`, plus a Rust flash-rate test covering all 9 light behaviors.

## 1.1.0 — 2026-12-27

Performance, reliability, and studio workflow upgrade for **OBS Plexus Glow**:
- **Double-buffered GPU readbacks**: Double-buffered `gs_stagesurf_t[2]` reading the previous frame for both Reactive Centroid tracking and the 80×45 Atmosphere Subject Collision Grid; collision readbacks are now automatically skipped when no Atmosphere particle source needs them and throttled by Performance Profile.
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
