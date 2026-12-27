#pragma once

#include "GlowCommon.hpp"
#include "glow_ffi.h"

#include <obs-module.h>
#include <graphics/graphics.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace plexus::glow::comp {

// Setting keys shared between GlowCompositorFilter.cpp and CompositorRenderer.cpp
constexpr const char *kSourceId = "plexus_glow_compositor_filter";
constexpr const char *kPreset = "quick_preset";
constexpr const char *kShowAdvanced = "show_advanced";
constexpr const char *kSubjectDepth = "subject_depth";
constexpr const char *kMasterIntensity = "master_intensity";
constexpr const char *kPerfProfile = "perf_profile"; // 0=Eco, 1=Balanced, 2=Quality
constexpr const char *kDebugView = "debug_view";     // 0..5

// Live Lighting Snapshots (4 slots + smooth OKLab morph)
constexpr const char *kSnapshotSlot = "snapshot_slot";         // 0..3
constexpr const char *kSnapshotDuration = "snapshot_duration"; // 0.0..5.0 s
constexpr const char *kTriggerSnapshotCmd = "trigger_snapshot_cmd";

// Screen Effects
constexpr const char *kScreenMode = "screen_mode";
constexpr const char *kScreenIntensity = "screen_intensity";
constexpr const char *kScreenOpacity = "screen_opacity";
constexpr const char *kScreenSpread = "screen_spread";
constexpr const char *kScreenThreshold = "screen_threshold";
constexpr const char *kScreenContrast = "screen_contrast";
constexpr const char *kLightWrap = "light_wrap";

// Scene Color
constexpr const char *kExposure = "exposure_ev";
constexpr const char *kSubjectExp = "subject_exposure_ev";
constexpr const char *kBgExp = "background_exposure_ev";
constexpr const char *kBrightness = "brightness";
constexpr const char *kContrast = "contrast";
constexpr const char *kSaturation = "saturation";
constexpr const char *kVibrance = "vibrance";
constexpr const char *kTintColor = "tint_color";

// Color Match (name + rename-proof UUID)
constexpr const char *kRefSource = "reference_source";
constexpr const char *kRefSourceUuid = "reference_source_uuid";
constexpr const char *kColorMatch = "color_match";

// Reactive Lighting & 3-Band Audio (name + rename-proof UUID)
constexpr const char *kReactiveSource = "reactive_source";
constexpr const char *kReactiveSourceUuid = "reactive_source_uuid";
constexpr const char *kReactiveStrength = "reactive_strength";
constexpr const char *kReactiveBg = "reactive_background";
constexpr const char *kFollowBrightness = "follow_brightness";
constexpr const char *kFollowDarken = "follow_darken";
constexpr const char *kFollowBrighten = "follow_brighten";
constexpr const char *kFollowBg = "follow_background";
constexpr const char *kReactiveSmooth = "reactive_smoothing";
constexpr const char *kAudioSource = "audio_source";
constexpr const char *kAudioSourceUuid = "audio_source_uuid";
constexpr const char *kAudioGain = "audio_gain";
constexpr const char *kAudioBandMode = "audio_band_mode"; // 0=Full, 1=Bass, 2=Mid, 3=Treble, 4=Split

// Rim Light
constexpr const char *kRimEnabled = "rim_enabled";
constexpr const char *kRimStyle = "rim_style";
constexpr const char *kRimFollow = "rim_follow_mode"; // 0=Manual, 1=ReactiveCentroid, 2=SceneLight
constexpr const char *kRimAngle = "rim_angle_deg";
constexpr const char *kRimSize = "rim_size";
constexpr const char *kRimOpacity = "rim_opacity";
constexpr const char *kRimBrightness = "rim_brightness";
constexpr const char *kRimContrast = "rim_contrast";
constexpr const char *kRimIgnoreBorders = "rim_ignore_borders";
constexpr const char *kRimColor = "rim_color";
constexpr const char *kRimSourceColor = "rim_source_color";
constexpr const char *kRimSourceSat = "rim_source_sat";
constexpr const char *kRimBlend = "rim_blend";

// Drop Shadow
constexpr const char *kShadowEnabled = "shadow_enabled";
constexpr const char *kShadowFollow = "shadow_follow";
constexpr const char *kShadowOpacity = "shadow_opacity";
constexpr const char *kShadowSoftness = "shadow_softness";
constexpr const char *kShadowScale = "shadow_scale";
constexpr const char *kShadowDistance = "shadow_distance";
constexpr const char *kShadowAngle = "shadow_angle_deg";
constexpr const char *kShadowSourceColor = "shadow_source_color";

// Morphable visual look state (saved inside Snapshot slots A..D and smoothly interpolated in OKLab)
struct CompLookState {
    float subject_depth = 0.45f;
    float master_intensity = 1.0f;

    int screen_mode = 0;
    float screen_intensity = 0.30f;
    float screen_opacity = 0.0f;
    float screen_spread = 2.0f;
    float screen_threshold = 0.72f;
    float screen_contrast = 0.25f;
    float light_wrap = 0.0f;

    float exposure_ev = 0.0f;
    float subject_exposure_ev = 0.0f;
    float background_exposure_ev = 0.0f;
    float brightness = 0.0f;
    float contrast = 0.0f;
    float saturation = 0.0f;
    float vibrance = 0.0f;
    uint32_t tint_abgr = 0xFFFFFFFF;

    float color_match = 0.0f;
    float reactive_strength = 0.0f;
    bool reactive_bg = false;
    bool follow_brightness = false;
    float follow_darken = 1.0f;
    float follow_brighten = 0.6f;
    bool follow_bg = false;
    float reactive_smoothing = 50.0f;
    float audio_gain = 0.0f;
    int audio_band_mode = 0;

    bool rim_enabled = false;
    int rim_style = 0;
    int rim_follow_mode = 0;
    float rim_angle_deg = -45.0f;
    float rim_size = 0.55f;
    float rim_opacity = 0.85f;
    float rim_brightness = 1.5f;
    float rim_contrast = 0.0f;
    bool rim_ignore_borders = false;
    uint32_t rim_color_abgr = 0xFFFFA03C;
    float rim_source_color = 0.0f;
    float rim_source_sat = 1.5f;
    int rim_blend = 1;

    bool shadow_enabled = false;
    bool shadow_follow = true;
    float shadow_opacity = 0.45f;
    float shadow_softness = 0.35f;
    float shadow_scale = 1.0f;
    float shadow_distance = 0.035f;
    float shadow_angle_deg = 135.0f;
    float shadow_source_color = 0.0f;
};

inline uint32_t lerp_abgr_oklab(uint32_t abgr_a, uint32_t abgr_b, float t)
{
    if (t <= 0.0f || abgr_a == abgr_b)
        return t >= 1.0f ? abgr_b : abgr_a;
    if (t >= 1.0f)
        return abgr_b;
    float ra[3]{}, rb[3]{};
    obs_abgr_to_rgb_floats(abgr_a, ra);
    obs_abgr_to_rgb_floats(abgr_b, rb);
    const float a4[4] = {ra[0], ra[1], ra[2], 1.0f};
    const float b4[4] = {rb[0], rb[1], rb[2], 1.0f};
    float out4[4]{};
    glow_oklab_lerp_rgba(a4, b4, t, out4);
    const uint32_t r = static_cast<uint32_t>(std::clamp(out4[0], 0.0f, 1.0f) * 255.0f + 0.5f);
    const uint32_t g = static_cast<uint32_t>(std::clamp(out4[1], 0.0f, 1.0f) * 255.0f + 0.5f);
    const uint32_t b = static_cast<uint32_t>(std::clamp(out4[2], 0.0f, 1.0f) * 255.0f + 0.5f);
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}

inline CompLookState lerp_look_oklab(const CompLookState &a, const CompLookState &b, float t_raw)
{
    const float t = std::clamp(t_raw, 0.0f, 1.0f);
    if (t <= 0.0f)
        return a;
    if (t >= 1.0f)
        return b;
    auto lf = [t](float x, float y) { return x + (y - x) * t; };
    auto la = [t](float x, float y) {
        float d = y - x;
        while (d > 180.0f)
            d -= 360.0f;
        while (d < -180.0f)
            d += 360.0f;
        return x + d * t;
    };

    CompLookState out = (t < 0.5f) ? a : b;
    out.subject_depth = lf(a.subject_depth, b.subject_depth);
    out.master_intensity = lf(a.master_intensity, b.master_intensity);

    out.screen_intensity = lf(a.screen_intensity, b.screen_intensity);
    out.screen_opacity = lf(a.screen_opacity, b.screen_opacity);
    out.screen_spread = lf(a.screen_spread, b.screen_spread);
    out.screen_threshold = lf(a.screen_threshold, b.screen_threshold);
    out.screen_contrast = lf(a.screen_contrast, b.screen_contrast);
    out.light_wrap = lf(a.light_wrap, b.light_wrap);

    out.exposure_ev = lf(a.exposure_ev, b.exposure_ev);
    out.subject_exposure_ev = lf(a.subject_exposure_ev, b.subject_exposure_ev);
    out.background_exposure_ev = lf(a.background_exposure_ev, b.background_exposure_ev);
    out.brightness = lf(a.brightness, b.brightness);
    out.contrast = lf(a.contrast, b.contrast);
    out.saturation = lf(a.saturation, b.saturation);
    out.vibrance = lf(a.vibrance, b.vibrance);
    out.tint_abgr = lerp_abgr_oklab(a.tint_abgr, b.tint_abgr, t);

    out.color_match = lf(a.color_match, b.color_match);
    out.reactive_strength = lf(a.reactive_strength, b.reactive_strength);
    out.follow_darken = lf(a.follow_darken, b.follow_darken);
    out.follow_brighten = lf(a.follow_brighten, b.follow_brighten);
    out.reactive_smoothing = lf(a.reactive_smoothing, b.reactive_smoothing);
    out.audio_gain = lf(a.audio_gain, b.audio_gain);

    out.rim_angle_deg = la(a.rim_angle_deg, b.rim_angle_deg);
    out.rim_size = lf(a.rim_size, b.rim_size);
    out.rim_opacity = lf(a.rim_opacity, b.rim_opacity);
    out.rim_brightness = lf(a.rim_brightness, b.rim_brightness);
    out.rim_contrast = lf(a.rim_contrast, b.rim_contrast);
    out.rim_color_abgr = lerp_abgr_oklab(a.rim_color_abgr, b.rim_color_abgr, t);
    out.rim_source_color = lf(a.rim_source_color, b.rim_source_color);
    out.rim_source_sat = lf(a.rim_source_sat, b.rim_source_sat);

    out.shadow_opacity = lf(a.shadow_opacity, b.shadow_opacity);
    out.shadow_softness = lf(a.shadow_softness, b.shadow_softness);
    out.shadow_scale = lf(a.shadow_scale, b.shadow_scale);
    out.shadow_distance = lf(a.shadow_distance, b.shadow_distance);
    out.shadow_angle_deg = la(a.shadow_angle_deg, b.shadow_angle_deg);
    out.shadow_source_color = lf(a.shadow_source_color, b.shadow_source_color);
    return out;
}

struct CompSnapshot {
    CompLookState look{};
    std::unordered_set<std::string> subject_keys;

    int perf_profile = 1; // 0=Eco, 1=Balanced, 2=Quality
    int debug_view = 0;   // 0=Final, 1=Split, 2=Mask, 3=Bloom, 4=Reactive, 5=ShadowRays
    float snapshot_duration = 1.0f;

    std::string ref_source_name;
    std::string ref_source_uuid;
    std::string reactive_source_name;
    std::string reactive_source_uuid;
    std::string audio_source_name;
    std::string audio_source_uuid;
};

struct CompData {
    obs_source_t *source = nullptr;

    // Strict leaf lock: never invoke obs_* graph calls while locked.
    std::mutex mutex;
    CompSnapshot pending{};

    // Snapshot morph transition state (protected by mutex)
    bool morph_active = false;
    float morph_elapsed = 0.0f;
    float morph_duration = 1.0f;
    CompLookState morph_from{};
    CompLookState morph_to{};
    std::array<CompLookState, 4> saved_snapshots{};
    std::array<bool, 4> has_snapshot{};

    // Bypass toggle (hotkey)
    std::atomic<bool> bypass_active{false};
    obs_hotkey_id hk_bypass = OBS_INVALID_HOTKEY_ID;
    obs_hotkey_id hk_snap[4]{OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID,
                             OBS_INVALID_HOTKEY_ID, OBS_INVALID_HOTKEY_ID};

    // Audio meter owned by video_tick / destroy
    AudioMeterState audio{};
    float last_dt = 1.0f / 60.0f;

    // Graphics-thread-only state
    gs_effect_t *comp_fx = nullptr;
    gs_effect_t *field_fx = nullptr;
    gs_effect_t *react_fx = nullptr;
    gs_effect_t *canopy_fx = nullptr;
    gs_effect_t *atmo_fx = nullptr;

    gs_texrender_t *base_rt = nullptr;
    gs_texrender_t *cov_rt = nullptr;
    gs_texrender_t *aux_policy_rt = nullptr;
    gs_texrender_t *protected_rt = nullptr;
    gs_texrender_t *bg_ref_rt = nullptr;
    std::vector<gs_texrender_t *> item_scratch_pool;
    gs_texrender_t *lit_rt = nullptr;
    gs_texrender_t *lit_extra_rt = nullptr;
    gs_texrender_t *mix_rt = nullptr;
    gs_texrender_t *atmo_rt = nullptr;
    gs_texrender_t *atmo_light_rt = nullptr;

    // Double-buffered zero-stall subject collision readback
    gs_texrender_t *subject_grid_rt = nullptr;
    gs_stagesurf_t *subject_grid_stage[2]{nullptr, nullptr};
    int subject_grid_idx = 0;
    bool subject_grid_primed = false;
    uint32_t subject_grid_frame = 0;
    std::vector<float> subject_grid_cpu;
    bool has_subject_grid = false;

    // Dual-Kawase pyramid (max 4 levels)
    gs_texrender_t *bloom_down[4]{};
    gs_texrender_t *bloom_up[4]{};
    gs_texrender_t *hi_down[4]{};
    gs_texrender_t *hi_up[4]{};

    // Shadow & god rays
    gs_texrender_t *shadow_rt[2]{};
    gs_texrender_t *rays_rt = nullptr;

    // Reactive & Color Match history + double-buffered zero-stall centroid readback
    gs_texrender_t *reactive_input_rt = nullptr;
    gs_texrender_t *reactive_spatial_rt[2]{};
    gs_texrender_t *reactive_stats_rt[2]{};
    int reactive_idx = 0;
    bool reactive_has_history = false;
    gs_stagesurf_t *stats_stage[2]{nullptr, nullptr};
    int stats_stage_idx = 0;
    bool stats_stage_primed = false;
    float reactive_centroid_angle_deg = -45.0f;
    bool reactive_centroid_valid = false;

    gs_texrender_t *color_ref_input_rt = nullptr;
    gs_texrender_t *color_ref_hist_rt[2]{};
    int color_ref_idx = 0;
    bool color_ref_has_history = false;

    void release_gpu()
    {
        destroy_target(base_rt);
        destroy_target(cov_rt);
        destroy_target(aux_policy_rt);
        destroy_target(protected_rt);
        destroy_target(bg_ref_rt);
        for (auto *&tr : item_scratch_pool)
            destroy_target(tr);
        item_scratch_pool.clear();
        destroy_target(lit_rt);
        destroy_target(lit_extra_rt);
        destroy_target(mix_rt);
        destroy_target(atmo_rt);
        destroy_target(atmo_light_rt);
        destroy_target(subject_grid_rt);
        for (int i = 0; i < 2; ++i) {
            if (subject_grid_stage[i]) {
                gs_stagesurface_destroy(subject_grid_stage[i]);
                subject_grid_stage[i] = nullptr;
            }
            if (stats_stage[i]) {
                gs_stagesurface_destroy(stats_stage[i]);
                stats_stage[i] = nullptr;
            }
        }
        subject_grid_primed = false;
        stats_stage_primed = false;
        for (int i = 0; i < 4; ++i) {
            destroy_target(bloom_down[i]);
            destroy_target(bloom_up[i]);
            destroy_target(hi_down[i]);
            destroy_target(hi_up[i]);
        }
        destroy_target(shadow_rt[0]);
        destroy_target(shadow_rt[1]);
        destroy_target(rays_rt);
        destroy_target(reactive_input_rt);
        destroy_target(reactive_spatial_rt[0]);
        destroy_target(reactive_spatial_rt[1]);
        destroy_target(reactive_stats_rt[0]);
        destroy_target(reactive_stats_rt[1]);
        destroy_target(color_ref_input_rt);
        destroy_target(color_ref_hist_rt[0]);
        destroy_target(color_ref_hist_rt[1]);
        gs_effect_destroy(comp_fx);
        gs_effect_destroy(field_fx);
        gs_effect_destroy(react_fx);
        gs_effect_destroy(canopy_fx);
        gs_effect_destroy(atmo_fx);
        comp_fx = field_fx = react_fx = canopy_fx = atmo_fx = nullptr;
    }
};

enum gs_color_space comp_get_color_space(void *data, size_t count,
                                         const enum gs_color_space *preferred);
void comp_render(void *data, gs_effect_t *);

} // namespace plexus::glow::comp
