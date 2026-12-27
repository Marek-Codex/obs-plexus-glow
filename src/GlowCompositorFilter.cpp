#include "GlowCompositorFilter.hpp"
#include "AtmosphereSource.hpp"
#include "GlowCommon.hpp"
#include "SceneLightSource.hpp"
#include "ScenePlan.hpp"
#include "glow_ffi.h"

#include <util/bmem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

using namespace plexus::glow;

constexpr const char *kSourceId = "plexus_glow_compositor_filter";
constexpr const char *kPreset = "quick_preset";
constexpr const char *kShowAdvanced = "show_advanced";
constexpr const char *kSubjectDepth = "subject_depth";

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

// Color Match
constexpr const char *kRefSource = "reference_source";
constexpr const char *kColorMatch = "color_match";

// Reactive Lighting & Audio
constexpr const char *kReactiveSource = "reactive_source";
constexpr const char *kReactiveStrength = "reactive_strength";
constexpr const char *kReactiveBg = "reactive_background";
constexpr const char *kFollowBrightness = "follow_brightness";
constexpr const char *kFollowDarken = "follow_darken";
constexpr const char *kFollowBrighten = "follow_brighten";
constexpr const char *kFollowBg = "follow_background";
constexpr const char *kReactiveSmooth = "reactive_smoothing";
constexpr const char *kAudioSource = "audio_source";
constexpr const char *kAudioGain = "audio_gain";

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

struct CompSnapshot {
    float subject_depth = 0.45f;
    std::unordered_set<std::string> subject_keys;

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

    std::string ref_source_name;
    float color_match = 0.0f;

    std::string reactive_source_name;
    float reactive_strength = 0.0f;
    bool reactive_bg = false;
    bool follow_brightness = false;
    float follow_darken = 1.0f;
    float follow_brighten = 0.6f;
    bool follow_bg = false;
    float reactive_smoothing = 50.0f;
    std::string audio_source_name;
    float audio_gain = 1.0f;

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

struct CompData {
    obs_source_t *source = nullptr;

    // Strict leaf lock: never invoke obs_* graph calls while locked.
    std::mutex mutex;
    CompSnapshot pending{};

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
    gs_texrender_t *atmo_rt = nullptr;
    gs_texrender_t *atmo_light_rt = nullptr;
    gs_texrender_t *subject_grid_rt = nullptr;
    gs_stagesurf_t *subject_grid_stage = nullptr;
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

    // Reactive & Color Match history
    gs_texrender_t *reactive_input_rt = nullptr;
    gs_texrender_t *reactive_spatial_rt[2]{};
    gs_texrender_t *reactive_stats_rt[2]{};
    int reactive_idx = 0;
    bool reactive_has_history = false;
    gs_stagesurf_t *stats_stage = nullptr;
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
        destroy_target(atmo_rt);
        destroy_target(atmo_light_rt);
        destroy_target(subject_grid_rt);
        if (subject_grid_stage) {
            gs_stagesurface_destroy(subject_grid_stage);
            subject_grid_stage = nullptr;
        }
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
        if (stats_stage) {
            gs_stagesurface_destroy(stats_stage);
            stats_stage = nullptr;
        }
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

void set_i(gs_effect_t *fx, const char *n, int v)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_int(p, v);
}
void set_f(gs_effect_t *fx, const char *n, float v)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_float(p, v);
}
void set_v2(gs_effect_t *fx, const char *n, float x, float y)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec2 v = {x, y};
        gs_effect_set_vec2(p, &v);
    }
}
void set_v3(gs_effect_t *fx, const char *n, const float rgb[3])
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec3 v;
        vec3_set(&v, rgb[0], rgb[1], rgb[2]);
        gs_effect_set_vec3(p, &v);
    }
}
void set_v4(gs_effect_t *fx, const char *n, const float q[4])
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec4 v = {q[0], q[1], q[2], q[3]};
        gs_effect_set_vec4(p, &v);
    }
}
void set_tx(gs_effect_t *fx, const char *n, gs_texture_t *t, gs_texture_t *fb)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_texture(p, t ? t : fb);
}

void comp_defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, kPreset, 0);
    obs_data_set_default_bool(s, kShowAdvanced, false);
    obs_data_set_default_double(s, kSubjectDepth, 0.45);

    obs_data_set_default_int(s, kScreenMode, GLOW_SCREEN_NONE);
    obs_data_set_default_double(s, kScreenIntensity, 0.30);
    obs_data_set_default_double(s, kScreenOpacity, 0.0);
    obs_data_set_default_double(s, kScreenSpread, 2.0);
    obs_data_set_default_double(s, kScreenThreshold, 0.72);
    obs_data_set_default_double(s, kScreenContrast, 0.25);
    obs_data_set_default_double(s, kLightWrap, 0.0);

    obs_data_set_default_double(s, kExposure, 0.0);
    obs_data_set_default_double(s, kSubjectExp, 0.0);
    obs_data_set_default_double(s, kBgExp, 0.0);
    obs_data_set_default_double(s, kBrightness, 0.0);
    obs_data_set_default_double(s, kContrast, 0.0);
    obs_data_set_default_double(s, kSaturation, 0.0);
    obs_data_set_default_double(s, kVibrance, 0.0);
    obs_data_set_default_int(s, kTintColor, argb_to_obs_abgr(0xFFFFFFFF));

    obs_data_set_default_string(s, kRefSource, "");
    obs_data_set_default_double(s, kColorMatch, 0.0);

    obs_data_set_default_string(s, kReactiveSource, "");
    obs_data_set_default_double(s, kReactiveStrength, 0.0);
    obs_data_set_default_bool(s, kReactiveBg, false);
    obs_data_set_default_bool(s, kFollowBrightness, false);
    obs_data_set_default_double(s, kFollowDarken, 1.0);
    obs_data_set_default_double(s, kFollowBrighten, 0.6);
    obs_data_set_default_bool(s, kFollowBg, false);
    obs_data_set_default_double(s, kReactiveSmooth, 50.0);
    obs_data_set_default_string(s, kAudioSource, "");
    obs_data_set_default_double(s, kAudioGain, 0.0);

    obs_data_set_default_bool(s, kRimEnabled, false);
    obs_data_set_default_int(s, kRimStyle, GLOW_RIM_ONE_SOFT);
    obs_data_set_default_int(s, kRimFollow, 0);
    obs_data_set_default_double(s, kRimAngle, -45.0);
    obs_data_set_default_double(s, kRimSize, 0.55);
    obs_data_set_default_double(s, kRimOpacity, 0.85);
    obs_data_set_default_double(s, kRimBrightness, 1.5);
    obs_data_set_default_double(s, kRimContrast, 0.0);
    obs_data_set_default_bool(s, kRimIgnoreBorders, false);
    obs_data_set_default_int(s, kRimColor, argb_to_obs_abgr(0xFF3CA0FF));
    obs_data_set_default_double(s, kRimSourceColor, 0.0);
    obs_data_set_default_double(s, kRimSourceSat, 1.5);
    obs_data_set_default_int(s, kRimBlend, 1);

    obs_data_set_default_bool(s, kShadowEnabled, false);
    obs_data_set_default_bool(s, kShadowFollow, true);
    obs_data_set_default_double(s, kShadowOpacity, 0.45);
    obs_data_set_default_double(s, kShadowSoftness, 0.35);
    obs_data_set_default_double(s, kShadowScale, 1.0);
    obs_data_set_default_double(s, kShadowDistance, 0.035);
    obs_data_set_default_double(s, kShadowAngle, 135.0);
    obs_data_set_default_double(s, kShadowSourceColor, 0.0);
}

void comp_update(void *data, obs_data_t *s)
{
    auto *d = static_cast<CompData *>(data);
    CompSnapshot n;
    n.subject_depth = static_cast<float>(obs_data_get_double(s, kSubjectDepth));

    // Read dynamic subject_<id> checkboxes
    obs_data_item_t *it = obs_data_first(s);
    while (it) {
        const char *name = obs_data_item_get_name(it);
        if (name && std::strncmp(name, "subject_", 8) == 0 && obs_data_item_get_bool(it))
            n.subject_keys.emplace(name);
        obs_data_item_next(&it);
    }

    n.screen_mode = static_cast<int>(obs_data_get_int(s, kScreenMode));
    n.screen_intensity = static_cast<float>(obs_data_get_double(s, kScreenIntensity));
    n.screen_opacity = static_cast<float>(obs_data_get_double(s, kScreenOpacity));
    n.screen_spread = static_cast<float>(obs_data_get_double(s, kScreenSpread));
    n.screen_threshold = static_cast<float>(obs_data_get_double(s, kScreenThreshold));
    n.screen_contrast = static_cast<float>(obs_data_get_double(s, kScreenContrast));
    n.light_wrap = static_cast<float>(obs_data_get_double(s, kLightWrap));

    n.exposure_ev = static_cast<float>(obs_data_get_double(s, kExposure));
    n.subject_exposure_ev = static_cast<float>(obs_data_get_double(s, kSubjectExp));
    n.background_exposure_ev = static_cast<float>(obs_data_get_double(s, kBgExp));
    n.brightness = static_cast<float>(obs_data_get_double(s, kBrightness));
    n.contrast = static_cast<float>(obs_data_get_double(s, kContrast));
    n.saturation = static_cast<float>(obs_data_get_double(s, kSaturation));
    n.vibrance = static_cast<float>(obs_data_get_double(s, kVibrance));
    n.tint_abgr = static_cast<uint32_t>(obs_data_get_int(s, kTintColor));

    const char *rs = obs_data_get_string(s, kRefSource);
    n.ref_source_name = rs ? rs : "";
    n.color_match = static_cast<float>(obs_data_get_double(s, kColorMatch));

    const char *re = obs_data_get_string(s, kReactiveSource);
    n.reactive_source_name = re ? re : "";
    n.reactive_strength = static_cast<float>(obs_data_get_double(s, kReactiveStrength));
    n.reactive_bg = obs_data_get_bool(s, kReactiveBg);
    n.follow_brightness = obs_data_get_bool(s, kFollowBrightness);
    n.follow_darken = static_cast<float>(obs_data_get_double(s, kFollowDarken));
    n.follow_brighten = static_cast<float>(obs_data_get_double(s, kFollowBrighten));
    n.follow_bg = obs_data_get_bool(s, kFollowBg);
    n.reactive_smoothing = static_cast<float>(obs_data_get_double(s, kReactiveSmooth));
    const char *as = obs_data_get_string(s, kAudioSource);
    n.audio_source_name = as ? as : "";
    n.audio_gain = static_cast<float>(obs_data_get_double(s, kAudioGain));

    n.rim_enabled = obs_data_get_bool(s, kRimEnabled);
    n.rim_style = static_cast<int>(obs_data_get_int(s, kRimStyle));
    n.rim_follow_mode = static_cast<int>(obs_data_get_int(s, kRimFollow));
    n.rim_angle_deg = static_cast<float>(obs_data_get_double(s, kRimAngle));
    n.rim_size = static_cast<float>(obs_data_get_double(s, kRimSize));
    n.rim_opacity = static_cast<float>(obs_data_get_double(s, kRimOpacity));
    n.rim_brightness = static_cast<float>(obs_data_get_double(s, kRimBrightness));
    n.rim_contrast = static_cast<float>(obs_data_get_double(s, kRimContrast));
    n.rim_ignore_borders = obs_data_get_bool(s, kRimIgnoreBorders);
    n.rim_color_abgr = static_cast<uint32_t>(obs_data_get_int(s, kRimColor));
    n.rim_source_color = static_cast<float>(obs_data_get_double(s, kRimSourceColor));
    n.rim_source_sat = static_cast<float>(obs_data_get_double(s, kRimSourceSat));
    n.rim_blend = static_cast<int>(obs_data_get_int(s, kRimBlend));

    n.shadow_enabled = obs_data_get_bool(s, kShadowEnabled);
    n.shadow_follow = obs_data_get_bool(s, kShadowFollow);
    n.shadow_opacity = static_cast<float>(obs_data_get_double(s, kShadowOpacity));
    n.shadow_softness = static_cast<float>(obs_data_get_double(s, kShadowSoftness));
    n.shadow_scale = static_cast<float>(obs_data_get_double(s, kShadowScale));
    n.shadow_distance = static_cast<float>(obs_data_get_double(s, kShadowDistance));
    n.shadow_angle_deg = static_cast<float>(obs_data_get_double(s, kShadowAngle));
    n.shadow_source_color = static_cast<float>(obs_data_get_double(s, kShadowSourceColor));

    std::lock_guard<std::mutex> lk(d->mutex);
    d->pending = std::move(n);
}

void *comp_create(obs_data_t *s, obs_source_t *source)
{
    auto *d = new CompData();
    d->source = source;
    obs_enter_graphics();
    d->comp_fx = load_effect_checked("shaders/compositor.effect");
    d->field_fx = load_effect_checked("shaders/light_field.effect");
    d->react_fx = load_effect_checked("shaders/reactive.effect");
    d->canopy_fx = load_effect_checked("shaders/canopy.effect");
    d->atmo_fx = load_effect_checked("shaders/atmosphere.effect");
    obs_leave_graphics();
    comp_update(d, s);
    return d;
}

void comp_destroy(void *data)
{
    auto *d = static_cast<CompData *>(data);
    d->audio.detach();
    obs_enter_graphics();
    d->release_gpu();
    obs_leave_graphics();
    delete d;
}

void comp_tick(void *data, float seconds)
{
    auto *d = static_cast<CompData *>(data);
    d->last_dt = std::clamp(seconds, 0.0f, 0.1f);
    std::string audio_name;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        audio_name = d->pending.audio_source_name;
    }
    d->audio.update_attachment(audio_name);
    d->audio.tick_smooth(d->last_dt);
}

enum gs_color_space comp_get_color_space(void *data, size_t count,
                                         const enum gs_color_space *preferred)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *target = obs_filter_get_target(d->source);
    return target ? obs_source_get_color_space(target, count, preferred) : GS_CS_SRGB;
}

bool comp_preset_changed(obs_properties_t *, obs_property_t *, obs_data_t *s)
{
    const int pid = static_cast<int>(obs_data_get_int(s, kPreset));
    if (pid <= 0)
        return false;
    GlowCompositorPresetOut p{};
    if (!glow_apply_compositor_preset(pid, &p))
        return false;
    obs_data_set_double(s, kSubjectDepth, p.subject_depth);
    obs_data_set_int(s, kScreenMode, p.screen_mode);
    obs_data_set_double(s, kScreenIntensity, p.screen_intensity);
    obs_data_set_double(s, kScreenOpacity, p.screen_opacity);
    obs_data_set_double(s, kScreenSpread, p.screen_spread);
    obs_data_set_double(s, kScreenThreshold, p.screen_threshold);
    obs_data_set_double(s, kScreenContrast, p.screen_contrast);
    obs_data_set_double(s, kLightWrap, p.light_wrap);
    obs_data_set_double(s, kExposure, p.exposure_ev);
    obs_data_set_double(s, kSubjectExp, p.subject_exposure_ev);
    obs_data_set_double(s, kBgExp, p.background_exposure_ev);
    obs_data_set_double(s, kBrightness, p.brightness);
    obs_data_set_double(s, kContrast, p.contrast);
    obs_data_set_double(s, kSaturation, p.saturation);
    obs_data_set_double(s, kVibrance, p.vibrance);
    obs_data_set_int(s, kTintColor, argb_to_obs_abgr(p.tint_argb));
    obs_data_set_double(s, kColorMatch, p.color_match);
    obs_data_set_bool(s, kRimEnabled, p.rim_enabled);
    obs_data_set_int(s, kRimStyle, p.rim_style);
    obs_data_set_double(s, kRimAngle, p.rim_angle_deg);
    obs_data_set_double(s, kRimSize, p.rim_size);
    obs_data_set_double(s, kRimOpacity, p.rim_opacity);
    obs_data_set_double(s, kRimBrightness, p.rim_brightness);
    obs_data_set_double(s, kRimSourceColor, p.rim_source_color);
    obs_data_set_int(s, kRimColor, argb_to_obs_abgr(p.rim_color_argb));
    obs_data_set_int(s, kRimBlend, p.rim_blend);
    obs_data_set_bool(s, kShadowEnabled, p.shadow_enabled);
    obs_data_set_double(s, kShadowOpacity, p.shadow_opacity);
    obs_data_set_double(s, kShadowSoftness, p.shadow_softness);
    obs_data_set_double(s, kShadowDistance, p.shadow_distance);
    obs_data_set_double(s, kShadowAngle, p.shadow_angle_deg);
    obs_data_set_double(s, kReactiveStrength, p.reactive_strength);
    obs_data_set_bool(s, kReactiveBg, p.reactive_background);
    obs_data_set_bool(s, kFollowBrightness, p.follow_brightness);
    obs_data_set_double(s, kAudioGain, p.audio_boost);
    obs_data_set_int(s, kPreset, 0);
    return true;
}

bool add_light_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *parent = d && d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (!scene)
        return false;
    std::string name = std::string(obs_source_get_name(parent)) + " Light";
    obs_source_t *light = obs_source_create("plexus_glow_light_source", name.c_str(), nullptr, nullptr);
    if (!light)
        return false;
    obs_sceneitem_t *item = obs_scene_add(scene, light);
    if (item) {
        obs_transform_info ti{};
        ti.alignment = OBS_ALIGN_CENTER;
        ti.pos.x = static_cast<float>(obs_source_get_width(parent)) * 0.5f;
        ti.pos.y = static_cast<float>(obs_source_get_height(parent)) * 0.4f;
        ti.scale.x = ti.scale.y = std::max(0.5f, static_cast<float>(obs_source_get_height(parent)) * 0.7f / 512.0f);
        obs_sceneitem_set_info2(item, &ti);
    }
    obs_source_release(light);
    return false;
}

bool add_atmo_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *parent = d && d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (!scene)
        return false;
    std::string name = std::string(obs_source_get_name(parent)) + " Atmosphere";
    obs_source_t *atmo = obs_source_create("plexus_glow_atmosphere_source", name.c_str(), nullptr, nullptr);
    if (!atmo)
        return false;
    obs_scene_add(scene, atmo);
    obs_source_release(atmo);
    return false;
}

bool comp_adv_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const bool adv = obs_data_get_bool(s, kShowAdvanced);
    for (const char *k : {"grp_layer_exp", "grp_color_match", kScreenContrast, kRimContrast,
                          kShadowScale, kShadowDistance, kShadowAngle, kShadowSourceColor,
                          kFollowDarken, kFollowBrighten, kReactiveSmooth}) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, adv);
    }
    return true;
}

obs_properties_t *comp_properties(void *data)
{
    auto *d = static_cast<CompData *>(data);
    obs_properties_t *p = obs_properties_create();

    obs_property_t *pr = obs_properties_add_list(p, kPreset, "Quick Preset",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pr, "-- Select Preset --", 0);
    for (int i = 1; i <= 10; ++i) {
        GlowCompositorPresetOut cp{};
        if (glow_apply_compositor_preset(i, &cp))
            obs_property_list_add_int(pr, cp.name, i);
    }
    obs_property_set_modified_callback(pr, comp_preset_changed);

    obs_properties_t *sc = obs_properties_create();
    obs_properties_add_float_slider(sc, kSubjectDepth, "Subject Separation", 0.0, 1.0, 0.01);
    obs_source_t *parent = d && d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (scene) {
        std::vector<obs_sceneitem_t *> items;
        obs_scene_enum_items(
            scene,
            [](obs_scene_t *, obs_sceneitem_t *it, void *param) {
                obs_sceneitem_addref(it);
                static_cast<std::vector<obs_sceneitem_t *> *>(param)->push_back(it);
                return true;
            },
            &items);
        for (obs_sceneitem_t *it : items) {
            obs_source_t *src = obs_sceneitem_get_source(it);
            if (src && !is_glow_light_source(src) && !is_glow_atmosphere_source(src)) {
                const std::string key = subject_setting_key(it);
                const char *lbl = obs_source_get_name(src);
                obs_properties_add_bool(sc, key.c_str(), lbl && *lbl ? lbl : "Scene Item");
            }
            obs_sceneitem_release(it);
        }
        obs_properties_add_button2(sc, "btn_add_light", "Add Plexus Scene Light", add_light_clicked, data);
        obs_properties_add_button2(sc, "btn_add_atmo", "Add Plexus Atmosphere", add_atmo_clicked, data);
    }
    obs_properties_add_group(p, "grp_scene", "Scene Setup & Subject", OBS_GROUP_NORMAL, sc);

    obs_properties_t *rim = obs_properties_create();
    obs_property_t *rt = obs_properties_add_list(rim, kRimStyle, "Style",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(rt, "One Side, Soft", GLOW_RIM_ONE_SOFT);
    obs_property_list_add_int(rt, "Two Sides, Soft", GLOW_RIM_TWO_SOFT);
    obs_property_list_add_int(rt, "One Side, Sharp", GLOW_RIM_ONE_SHARP);
    obs_property_list_add_int(rt, "Two Sides, Sharp", GLOW_RIM_TWO_SHARP);
    obs_property_list_add_int(rt, "360° Halo / Subsurface Wrap", GLOW_RIM_HALO_360);
    obs_property_t *rf = obs_properties_add_list(rim, kRimFollow, "Direction Link",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(rf, "Manual Angle", 0);
    obs_property_list_add_int(rf, "Reactive Source Centroid", 1);
    obs_property_list_add_int(rf, "Plexus Scene Light", 2);
    obs_properties_add_float_slider(rim, kRimAngle, "Angle", -180.0, 180.0, 1.0);
    obs_properties_add_float_slider(rim, kRimOpacity, "Opacity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(rim, kRimSize, "Rim Width", 0.0, 1.0, 0.01);
    obs_properties_add_bool(rim, kRimIgnoreBorders, "Ignore Source Borders (Cropped Webcams)");
    obs_properties_add_float_slider(rim, kRimBrightness, "Brightness Boost", 0.0, 10.0, 0.05);
    obs_properties_add_float_slider(rim, kRimContrast, "Surface Contrast", 0.0, 1.0, 0.01);
    obs_properties_add_color(rim, kRimColor, "Color");
    obs_properties_add_float_slider(rim, kRimSourceColor, "Reactive Color Bleed", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(rim, kRimSourceSat, "Reactive Color Sat", 0.0, 2.0, 0.02);
    obs_property_t *rb = obs_properties_add_list(rim, kRimBlend, "Blend Mode",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(rb, "Normal", 0);
    obs_property_list_add_int(rb, "Screen", 1);
    obs_property_list_add_int(rb, "Add", 2);
    obs_property_list_add_int(rb, "Soft Light", 3);
    obs_property_list_add_int(rb, "Overlay", 4);
    obs_property_list_add_int(rb, "Color Dodge", 5);
    obs_properties_add_group(p, kRimEnabled, "Rim Light", OBS_GROUP_CHECKABLE, rim);

    obs_properties_t *sh = obs_properties_create();
    obs_properties_add_bool(sh, kShadowFollow, "Link to Plexus Scene Light");
    obs_properties_add_float_slider(sh, kShadowOpacity, "Opacity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sh, kShadowSoftness, "Softness", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sh, kShadowScale, "Scale", 0.5, 2.0, 0.01);
    obs_properties_add_float_slider(sh, kShadowDistance, "Distance", 0.0, 0.3, 0.002);
    obs_properties_add_float_slider(sh, kShadowAngle, "Angle", -180.0, 180.0, 1.0);
    obs_properties_add_float_slider(sh, kShadowSourceColor, "Reactive Shadow Tint", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, kShadowEnabled, "Drop Shadow", OBS_GROUP_CHECKABLE, sh);

    obs_properties_t *scr = obs_properties_create();
    obs_property_t *sm = obs_properties_add_list(scr, kScreenMode, "Effect",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(sm, "None", GLOW_SCREEN_NONE);
    obs_property_list_add_int(sm, "Soft Light", GLOW_SCREEN_SOFT_LIGHT);
    obs_property_list_add_int(sm, "Diffusion", GLOW_SCREEN_DIFFUSION);
    obs_property_list_add_int(sm, "Highlight Glow", GLOW_SCREEN_GLOW);
    obs_properties_add_float_slider(scr, kScreenIntensity, "Intensity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(scr, kScreenOpacity, "Opacity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(scr, kScreenSpread, "Light Spread", 0.25, 6.0, 0.05);
    obs_properties_add_float_slider(scr, kScreenThreshold, "Highlight Threshold", 0.0, 0.99, 0.01);
    obs_properties_add_float_slider(scr, kScreenContrast, "Diffusion Contrast", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(scr, kLightWrap, "Optical Light Wrap", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_screen", "Screen Effects (Dual-Kawase HDR)", OBS_GROUP_NORMAL, scr);

    obs_properties_t *re = obs_properties_create();
    obs_property_t *rl = obs_properties_add_list(re, kReactiveSource, "React To Video Source",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    add_video_source_entries(rl, true, "Off");
    obs_properties_add_float_slider(re, kReactiveStrength, "Color Strength", 0.0, 4.0, 0.05);
    obs_properties_add_bool(re, kReactiveBg, "Also Color Background");
    obs_properties_add_bool(re, kFollowBrightness, "Follow Source Brightness");
    obs_properties_add_float_slider(re, kFollowDarken, "Max Darkening (EV)", 0.0, 2.0, 0.02);
    obs_properties_add_float_slider(re, kFollowBrighten, "Max Brightening (EV)", 0.0, 1.5, 0.02);
    obs_properties_add_bool(re, kFollowBg, "Also Adjust Background Brightness");
    obs_properties_add_int_slider(re, kReactiveSmooth, "Response Smoothing", 0, 100, 1);
    obs_property_t *al = obs_properties_add_list(re, kAudioSource, "Audio Boost Source",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    add_audio_source_entries(al, true, "Off");
    obs_properties_add_float_slider(re, kAudioGain, "Audio Pulse Gain", 0.0, 4.0, 0.05);
    obs_properties_add_group(p, "grp_reactive", "Reactive Lighting & Audio", OBS_GROUP_NORMAL, re);

    obs_properties_t *col = obs_properties_create();
    obs_property_t *ev = obs_properties_add_float_slider(col, kExposure, "Exposure", -3.0, 3.0, 0.05);
    obs_property_float_set_suffix(ev, " EV");
    obs_properties_add_float_slider(col, kBrightness, "Brightness", -1.0, 1.0, 0.01);
    obs_properties_add_float_slider(col, kContrast, "Contrast", -1.0, 1.0, 0.01);
    obs_properties_add_float_slider(col, kSaturation, "Saturation", -1.0, 1.0, 0.01);
    obs_properties_add_float_slider(col, kVibrance, "Skin-Safe Vibrance", -1.0, 1.0, 0.01);
    obs_properties_add_color(col, kTintColor, "Tint");
    obs_properties_add_group(p, "grp_color", "Scene Color", OBS_GROUP_NORMAL, col);

    obs_property_t *adv = obs_properties_add_bool(p, kShowAdvanced, "Show Advanced Settings");
    obs_property_set_modified_callback(adv, comp_adv_changed);

    obs_properties_t *cm = obs_properties_create();
    obs_property_t *rfl = obs_properties_add_list(cm, kRefSource, "Match From",
                                                  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
    add_video_source_entries(rfl, true, "Scene Background");
    obs_properties_add_float_slider(cm, kColorMatch, "Match Amount", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_color_match", "Color Match", OBS_GROUP_NORMAL, cm);

    obs_properties_t *le = obs_properties_create();
    obs_property_t *sev = obs_properties_add_float_slider(le, kSubjectExp, "Subject Exposure", -3.0, 3.0, 0.05);
    obs_property_float_set_suffix(sev, " EV");
    obs_property_t *bev = obs_properties_add_float_slider(le, kBgExp, "Background Exposure", -3.0, 3.0, 0.05);
    obs_property_float_set_suffix(bev, " EV");
    obs_properties_add_group(p, "grp_layer_exp", "Layer Exposure", OBS_GROUP_NORMAL, le);

    obs_data_t *s = d && d->source ? obs_source_get_settings(d->source) : obs_data_create();
    if (!d)
        comp_defaults(s);
    comp_adv_changed(p, nullptr, s);
    obs_data_release(s);
    return p;
}

bool run_kawase_pyramid(gs_effect_t *fx,
                        gs_texture_t *lit_tex,
                        gs_texture_t *aux_policy_tex,
                        bool is_highlight,
                        float threshold,
                        uint32_t base_w,
                        uint32_t base_h,
                        float spread,
                        gs_texrender_t *down[4],
                        gs_texrender_t *up[4],
                        gs_texture_t **out_tex)
{
    GlowKawasePlan kp{};
    glow_plan_kawase(base_w, base_h, spread, &kp);
    const int lv = std::clamp(kp.levels, 2, 4);

    // Extract
    ensure_target(down[0], GS_RGBA16F);
    gs_texrender_reset(down[0]);
    if (!gs_texrender_begin(down[0], kp.widths[0], kp.heights[0]))
        return false;
    gs_ortho(0.0f, static_cast<float>(kp.widths[0]), 0.0f, static_cast<float>(kp.heights[0]), -10.0f, 10.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
    set_tx(fx, "input_tex", lit_tex, lit_tex);
    set_tx(fx, "aux_policy_tex", aux_policy_tex, lit_tex);
    set_i(fx, "has_aux_policy", aux_policy_tex ? 1 : 0);
    set_v2(fx, "texel_size", 1.0f / static_cast<float>(base_w), 1.0f / static_cast<float>(base_h));
    set_f(fx, "glow_threshold", threshold);
    const char *ex_tech = is_highlight ? "ExtractHighlight" : "ExtractMonitor";
    while (gs_effect_loop(fx, ex_tech))
        gs_draw_sprite(lit_tex, 0, kp.widths[0], kp.heights[0]);
    gs_blend_state_pop();
    gs_texrender_end(down[0]);

    // Downsample chain
    for (int i = 1; i < lv; ++i) {
        gs_texture_t *prev = gs_texrender_get_texture(down[i - 1]);
        ensure_target(down[i], GS_RGBA16F);
        gs_texrender_reset(down[i]);
        if (!gs_texrender_begin(down[i], kp.widths[i], kp.heights[i]))
            return false;
        gs_ortho(0.0f, static_cast<float>(kp.widths[i]), 0.0f, static_cast<float>(kp.heights[i]), -10.0f, 10.0f);
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        set_tx(fx, "input_tex", prev, prev);
        set_v2(fx, "texel_size", 1.0f / static_cast<float>(kp.widths[i - 1]),
               1.0f / static_cast<float>(kp.heights[i - 1]));
        set_f(fx, "spread_offset", kp.spread_offset);
        while (gs_effect_loop(fx, i == 1 ? "KawaseDownFirst" : "KawaseDown"))
            gs_draw_sprite(prev, 0, kp.widths[i], kp.heights[i]);
        gs_blend_state_pop();
        gs_texrender_end(down[i]);
    }

    // Upsample & weighted mix back to level 0
    gs_texture_t *accum = gs_texrender_get_texture(down[lv - 1]);
    for (int i = lv - 2; i >= 0; --i) {
        gs_texture_t *curr = gs_texrender_get_texture(down[i]);
        ensure_target(up[i], GS_RGBA16F);
        gs_texrender_reset(up[i]);
        if (!gs_texrender_begin(up[i], kp.widths[i], kp.heights[i]))
            return false;
        gs_ortho(0.0f, static_cast<float>(kp.widths[i]), 0.0f, static_cast<float>(kp.heights[i]), -10.0f, 10.0f);
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        set_tx(fx, "input_tex", accum, accum);
        set_tx(fx, "prev_tex", curr, curr);
        set_v2(fx, "texel_size", 1.0f / static_cast<float>(kp.widths[i + 1]),
               1.0f / static_cast<float>(kp.heights[i + 1]));
        set_f(fx, "spread_offset", kp.spread_offset);
        set_f(fx, "mix_curr_weight", kp.weights[i + 1]);
        set_f(fx, "mix_prev_weight", kp.weights[i]);
        while (gs_effect_loop(fx, "KawaseUpMix"))
            gs_draw_sprite(accum, 0, kp.widths[i], kp.heights[i]);
        gs_blend_state_pop();
        gs_texrender_end(up[i]);
        accum = gs_texrender_get_texture(up[i]);
    }
    *out_tex = accum;
    return accum != nullptr;
}

void comp_render(void *data, gs_effect_t *)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *raw_target = obs_filter_get_target(d->source);
    obs_source_t *parent = obs_filter_get_parent(d->source);
    if (!raw_target || !parent || !d->comp_fx || !d->field_fx || !d->react_fx) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    const uint32_t w = obs_source_get_base_width(raw_target);
    const uint32_t h = obs_source_get_base_height(raw_target);
    if (w == 0 || h == 0) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    CompSnapshot snap;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        snap = d->pending;
    }

    const enum gs_color_space cs = comp_get_color_space(d, 0, nullptr);
    const enum gs_color_format fmt = pick_target_format(cs);
    const bool srgb = is_srgb_space(cs);

    obs_scene_t *scene = obs_scene_from_source(parent);
    const bool is_scene_mode = (scene != nullptr && raw_target == parent);

    // Resolve up to 3 Scene Lights (lights[0] = Primary Key Light) & Atmosphere presence
    ResolvedSceneLight lights[kMaxSceneLights]{};
    size_t light_count = 0;
    if (scene) {
        light_count = resolve_scene_lights(scene, w, h, snap.subject_depth,
                                           snap.shadow_enabled ? snap.shadow_opacity : 0.0f,
                                           snap.shadow_follow, snap.shadow_scale,
                                           snap.shadow_distance, snap.shadow_angle_deg,
                                           snap.shadow_softness, lights);
    }
    const ResolvedSceneLight &light = lights[0];
    const bool has_lights = (light_count > 0);
    const bool has_atmo_src = scene && scene_has_atmosphere(scene);

    // Build tone uniforms and fast neutral check
    float tint_rgb[3]{};
    obs_abgr_to_rgb_floats(snap.tint_abgr, tint_rgb);
    GlowToneInput ti{};
    ti.global_exposure_ev = snap.exposure_ev;
    ti.subject_exposure_ev = snap.subject_exposure_ev;
    ti.background_exposure_ev = snap.background_exposure_ev;
    ti.brightness = snap.brightness;
    ti.contrast = snap.contrast;
    ti.saturation = snap.saturation;
    ti.vibrance = snap.vibrance;
    ti.tint_r = tint_rgb[0];
    ti.tint_g = tint_rgb[1];
    ti.tint_b = tint_rgb[2];
    ti.has_subject = is_scene_mode && !snap.subject_keys.empty();
    GlowToneUniforms tu{};
    glow_build_tone_uniforms(&ti, &tu);

    const bool screen_active = (snap.screen_mode > 0 && snap.screen_opacity > 0.001f);
    const bool rim_active = (snap.rim_enabled && snap.rim_opacity > 0.001f && snap.rim_size > 0.001f);
    const bool shadow_active = (snap.shadow_enabled && snap.shadow_opacity > 0.001f && is_scene_mode);
    const bool react_active = (!snap.reactive_source_name.empty() &&
                               (snap.reactive_strength > 0.001f || snap.follow_brightness ||
                                snap.rim_source_color > 0.001f || snap.shadow_source_color > 0.001f ||
                                snap.rim_follow_mode == 1));
    const bool match_active = (snap.color_match > 0.001f);

    if (tu.is_neutral && !screen_active && !rim_active && !shadow_active &&
        !react_active && !match_active && !has_lights && !has_atmo_src &&
        snap.light_wrap <= 0.001f) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    // Build scene layer plan (zero shadow scene clones!)
    ScenePlan plan;
    bool captured_scene = false;
    bool has_aux_policy = false;
    gs_texture_t *color_ref_prev = d->color_ref_has_history
                                       ? gs_texrender_get_texture(d->color_ref_hist_rt[d->color_ref_idx])
                                       : nullptr;

    GlowRimInput rim_in{};
    rim_in.manual_angle_deg = snap.rim_angle_deg;
    rim_in.rim_size = snap.rim_size;
    rim_in.canvas_w = static_cast<float>(w);
    rim_in.canvas_h = static_cast<float>(h);
    rim_in.rim_style = snap.rim_style;
    if (snap.rim_follow_mode == 2 && light.present) {
        rim_in.has_link = true;
        rim_in.linked_angle_deg = light.direction_deg;
        rim_in.link_weight = 1.0f;
    } else if (snap.rim_follow_mode == 1 && d->reactive_centroid_valid) {
        rim_in.has_link = true;
        rim_in.linked_angle_deg = d->reactive_centroid_angle_deg;
        rim_in.link_weight = 1.0f;
    }
    GlowRimUniforms ru{};
    glow_build_rim_uniforms(&rim_in, &ru);

    if (is_scene_mode) {
        build_scene_plan(scene, snap.subject_keys, plan);
        has_aux_policy = plan.has_aux_policy;
        captured_scene = capture_scene_layers(plan, d->comp_fx, w, h, fmt,
                                              snap.rim_ignore_borders, ru.reach_x, ru.reach_y,
                                              snap.reactive_bg,
                                              color_ref_prev, d->color_ref_has_history,
                                              d->base_rt, d->cov_rt, d->aux_policy_rt,
                                              d->protected_rt, d->bg_ref_rt, d->item_scratch_pool);
        plan.release();
    } else {
        // Direct Filter Mode (works on a standalone webcam/VTuber OR behind another filter!)
        captured_scene = capture_filter_input(d->source, d->base_rt, w, h, fmt);
        if (captured_scene) {
            gs_texture_t *src_t = gs_texrender_get_texture(d->base_rt);
            ensure_target(d->cov_rt, GS_RGBA);
            gs_texrender_reset(d->cov_rt);
            if (gs_texrender_begin(d->cov_rt, w, h)) {
                const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
                gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
                gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
                gs_blend_state_push();
                gs_enable_blending(true);
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
                set_tx(d->comp_fx, "scene_tex", src_t, src_t);
                while (gs_effect_loop(d->comp_fx, "DirectCoverage"))
                    gs_draw_sprite(src_t, 0, w, h);
                gs_blend_state_pop();
                gs_texrender_end(d->cov_rt);
            }
        }
    }

    if (!captured_scene) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    gs_texture_t *base_tex = gs_texrender_get_texture(d->base_rt);
    gs_texture_t *cov_tex = gs_texrender_get_texture(d->cov_rt);
    if (!base_tex || !cov_tex) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    // 1) Reactive Spatial Ambilight & Stats Analysis
    GlowReactiveParams rp{
        d->last_dt,
        snap.reactive_smoothing,
        d->audio.smooth_rms.load(std::memory_order_relaxed),
        d->audio.smooth_peak.load(std::memory_order_relaxed),
        snap.audio_gain,
    };
    GlowReactiveTiming rt_time{};
    glow_compute_reactive_timing(&rp, &rt_time);

    gs_texture_t *reactive_spatial_tex = nullptr;
    gs_texture_t *reactive_stats_tex = nullptr;
    if (react_active) {
        gs_texture_t *r_src = nullptr;
        if (render_external_source_safe(d->source, snap.reactive_source_name,
                                        d->reactive_input_rt, 64, 36, fmt, &r_src)) {
            const int next = 1 - d->reactive_idx;
            ensure_target(d->reactive_spatial_rt[next], GS_RGBA16F);
            ensure_target(d->reactive_stats_rt[next], GS_RGBA16F);
            gs_texture_t *prev_sp = d->reactive_has_history
                                        ? gs_texrender_get_texture(d->reactive_spatial_rt[d->reactive_idx])
                                        : r_src;
            gs_texture_t *prev_st = d->reactive_has_history
                                        ? gs_texrender_get_texture(d->reactive_stats_rt[d->reactive_idx])
                                        : r_src;

            gs_texrender_reset(d->reactive_spatial_rt[next]);
            if (gs_texrender_begin(d->reactive_spatial_rt[next], 16, 9)) {
                gs_ortho(0.0f, 16.0f, 0.0f, 9.0f, -10.0f, 10.0f);
                gs_blend_state_push();
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
                set_tx(d->react_fx, "source_tex", r_src, r_src);
                set_tx(d->react_fx, "prev_tex", prev_sp, r_src);
                set_i(d->react_fx, "source_is_srgb", srgb ? 1 : 0);
                set_i(d->react_fx, "has_history", d->reactive_has_history ? 1 : 0);
                set_f(d->react_fx, "attack_alpha", rt_time.attack_alpha);
                set_f(d->react_fx, "release_alpha", rt_time.release_alpha);
                while (gs_effect_loop(d->react_fx, "SpatialAnalyze"))
                    gs_draw_sprite(r_src, 0, 16, 9);
                gs_blend_state_pop();
                gs_texrender_end(d->reactive_spatial_rt[next]);
            }

            gs_texrender_reset(d->reactive_stats_rt[next]);
            if (gs_texrender_begin(d->reactive_stats_rt[next], 4, 1)) {
                gs_ortho(0.0f, 4.0f, 0.0f, 1.0f, -10.0f, 10.0f);
                gs_blend_state_push();
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
                set_tx(d->react_fx, "source_tex", r_src, r_src);
                set_tx(d->react_fx, "prev_tex", prev_st, r_src);
                set_i(d->react_fx, "source_is_srgb", srgb ? 1 : 0);
                set_i(d->react_fx, "has_history", d->reactive_has_history ? 1 : 0);
                set_f(d->react_fx, "attack_alpha", rt_time.attack_alpha);
                set_f(d->react_fx, "exposure_up_alpha", rt_time.exposure_up_alpha);
                set_f(d->react_fx, "exposure_down_alpha", rt_time.exposure_down_alpha);
                set_f(d->react_fx, "max_darken", snap.follow_darken);
                set_f(d->react_fx, "max_brighten", snap.follow_brighten);
                while (gs_effect_loop(d->react_fx, "GlobalStatsAnalyze"))
                    gs_draw_sprite(r_src, 0, 4, 1);
                gs_blend_state_pop();
                gs_texrender_end(d->reactive_stats_rt[next]);
            }

            d->reactive_idx = next;
            d->reactive_has_history = true;
            reactive_spatial_tex = gs_texrender_get_texture(d->reactive_spatial_rt[next]);
            reactive_stats_tex = gs_texrender_get_texture(d->reactive_stats_rt[next]);

            // Tiny 4x1 stage readback only when Rim tracks Reactive Source Centroid
            if (snap.rim_follow_mode == 1 && reactive_stats_tex) {
                if (!d->stats_stage)
                    d->stats_stage = gs_stagesurface_create(4, 1, GS_RGBA16F);
                if (d->stats_stage) {
                    gs_stage_texture(d->stats_stage, reactive_stats_tex);
                    uint8_t *ptr = nullptr;
                    uint32_t ls = 0;
                    if (gs_stagesurface_map(d->stats_stage, &ptr, &ls)) {
                        // Slot (3,0) in GS_RGBA16F = 3 * 8 bytes = offset 24: (cx, cy, angle_rad, conf)
                        uint16_t raw[4]{};
                        std::memcpy(raw, ptr + 24, sizeof(raw));
                        gs_stagesurface_unmap(d->stats_stage);
                        const float ang_rad = half_to_float(raw[2]);
                        const float conf = half_to_float(raw[3]);
                        if (std::isfinite(ang_rad) && std::isfinite(conf) && conf > 0.02f) {
                            const float target_deg = ang_rad * 57.295779513f;
                            if (!d->reactive_centroid_valid) {
                                d->reactive_centroid_angle_deg = target_deg;
                                d->reactive_centroid_valid = true;
                            } else {
                                float delta = target_deg - d->reactive_centroid_angle_deg;
                                while (delta > 180.0f)
                                    delta -= 360.0f;
                                while (delta < -180.0f)
                                    delta += 360.0f;
                                d->reactive_centroid_angle_deg += delta * std::clamp(rt_time.attack_alpha, 0.05f, 1.0f);
                            }
                        }
                    }
                }
            }
        }
    }

    // 2) Color Match 1x1 Reference Analysis
    gs_texture_t *color_ref_tex = nullptr;
    if (match_active) {
        gs_texture_t *ref_src = nullptr;
        if (!snap.ref_source_name.empty()) {
            render_external_source_safe(d->source, snap.ref_source_name,
                                        d->color_ref_input_rt, 64, 36, GS_RGBA, &ref_src);
        } else if (d->bg_ref_rt) {
            ref_src = gs_texrender_get_texture(d->bg_ref_rt);
        } else {
            ref_src = base_tex;
        }
        if (ref_src) {
            const int next = 1 - d->color_ref_idx;
            ensure_target(d->color_ref_hist_rt[next], GS_RGBA);
            gs_texture_t *prev_r = d->color_ref_has_history
                                       ? gs_texrender_get_texture(d->color_ref_hist_rt[d->color_ref_idx])
                                       : ref_src;
            gs_texrender_reset(d->color_ref_hist_rt[next]);
            if (gs_texrender_begin(d->color_ref_hist_rt[next], 1, 1)) {
                gs_ortho(0.0f, 1.0f, 0.0f, 1.0f, -10.0f, 10.0f);
                gs_blend_state_push();
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
                set_tx(d->react_fx, "source_tex", ref_src, ref_src);
                set_tx(d->react_fx, "prev_tex", prev_r, ref_src);
                set_i(d->react_fx, "has_history", d->color_ref_has_history ? 1 : 0);
                set_f(d->react_fx, "ref_alpha", 0.14f);
                while (gs_effect_loop(d->react_fx, "ColorRefAnalyze"))
                    gs_draw_sprite(ref_src, 0, 1, 1);
                gs_blend_state_pop();
                gs_texrender_end(d->color_ref_hist_rt[next]);
            }
            d->color_ref_idx = next;
            d->color_ref_has_history = true;
            color_ref_tex = gs_texrender_get_texture(d->color_ref_hist_rt[next]);
        }
    }

    // 3) Procedural Foliage Canopy / Custom Image Gobo texture for Primary Key Light
    gs_texture_t *gobo_tex = nullptr;
    GlowSpotlightUniforms su{};
    if (light.present) {
        glow_build_spotlight_uniforms(&light.input, &su);
        if (su.gobo_mode == 1 && d->canopy_fx) {
            gobo_tex = ensure_canopy_texture(d->canopy_fx, light,
                                             glow_animation_seconds());
        } else if (su.gobo_mode == 5) {
            gobo_tex = light.custom_gobo_tex;
        }
    }

    // 4) Downsampled 80x45 Subject Grid for Atmosphere CPU bounce/push/splash
    if (has_atmo_src && d->atmo_fx && ti.has_subject) {
        ensure_target(d->subject_grid_rt, GS_RGBA);
        gs_texrender_reset(d->subject_grid_rt);
        if (gs_texrender_begin(d->subject_grid_rt, GLOW_SUBJECT_GRID_W, GLOW_SUBJECT_GRID_H)) {
            gs_ortho(0.0f, static_cast<float>(GLOW_SUBJECT_GRID_W),
                     0.0f, static_cast<float>(GLOW_SUBJECT_GRID_H), -10.0f, 10.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            set_tx(d->atmo_fx, "coverage_tex", cov_tex, cov_tex);
            while (gs_effect_loop(d->atmo_fx, "SubjectGrid"))
                gs_draw_sprite(cov_tex, 0, GLOW_SUBJECT_GRID_W, GLOW_SUBJECT_GRID_H);
            gs_blend_state_pop();
            gs_texrender_end(d->subject_grid_rt);

            gs_texture_t *gt = gs_texrender_get_texture(d->subject_grid_rt);
            if (gt) {
                if (!d->subject_grid_stage)
                    d->subject_grid_stage = gs_stagesurface_create(GLOW_SUBJECT_GRID_W, GLOW_SUBJECT_GRID_H, GS_RGBA);
                if (d->subject_grid_stage) {
                    gs_stage_texture(d->subject_grid_stage, gt);
                    uint8_t *mapped = nullptr;
                    uint32_t ls = 0;
                    if (gs_stagesurface_map(d->subject_grid_stage, &mapped, &ls)) {
                        d->subject_grid_cpu.resize(GLOW_SUBJECT_GRID_W * GLOW_SUBJECT_GRID_H);
                        for (uint32_t gy = 0; gy < GLOW_SUBJECT_GRID_H; ++gy) {
                            const uint8_t *row = mapped + gy * ls;
                            for (uint32_t gx = 0; gx < GLOW_SUBJECT_GRID_W; ++gx) {
                                d->subject_grid_cpu[gy * GLOW_SUBJECT_GRID_W + gx] =
                                    static_cast<float>(row[gx * 4]) / 255.0f;
                            }
                        }
                        d->has_subject_grid = true;
                        gs_stagesurface_unmap(d->subject_grid_stage);
                    }
                }
            }
        }
    } else {
        d->has_subject_grid = false;
    }

    // 5) Render 3D Depth-Participating Atmosphere + Particle Cast-Light field
    bool atmo_rendered = false;
    bool has_particle_light = false;
    if (has_atmo_src && d->atmo_fx) {
        AtmosphereRenderCtx actx;
        actx.atmo_fx = d->atmo_fx;
        actx.coverage_tex = cov_tex;
        actx.scene_tex = base_tex;
        actx.canvas_w = w;
        actx.canvas_h = h;
        actx.subject_plane_scale = su.subject_plane_scale > 0.1f ? su.subject_plane_scale
                                                                 : (1.0f - 0.45f * snap.subject_depth);
        actx.has_subject = ti.has_subject;
        actx.light = light.present ? &light : nullptr;
        actx.subject_grid_80x45 = d->has_subject_grid ? d->subject_grid_cpu.data() : nullptr;
        actx.has_subject_grid = d->has_subject_grid;
        actx.audio_boost = rt_time.audio_boost;
        actx.audio_flash = rt_time.audio_flash;
        atmo_rendered = render_scene_atmosphere(scene, actx, d->atmo_rt, d->atmo_light_rt,
                                                &has_particle_light, fmt);
    }

    // 6) Linked 3D Drop Shadow Field (270p)
    gs_texture_t *shadow_field_tex = nullptr;
    if (shadow_active && light.present && snap.shadow_follow) {
        const uint32_t sh = std::min(h, 270u);
        const uint32_t sw = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * sh / h));
        ensure_target(d->shadow_rt[0], GS_RGBA);
        ensure_target(d->shadow_rt[1], GS_RGBA);

        gs_texrender_reset(d->shadow_rt[0]);
        if (gs_texrender_begin(d->shadow_rt[0], sw, sh)) {
            gs_ortho(0.0f, static_cast<float>(sw), 0.0f, static_cast<float>(sh), -10.0f, 10.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            set_tx(d->field_fx, "coverage_tex", cov_tex, cov_tex);
            set_v2(d->field_fx, "texel_size", 1.0f / static_cast<float>(sw), 1.0f / static_cast<float>(sh));
            set_v2(d->field_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
            set_f(d->field_fx, "subject_plane_scale", su.subject_plane_scale);
            set_v2(d->field_fx, "light_emitter", su.emitter_uv[0], su.emitter_uv[1]);
            set_f(d->field_fx, "shadow_follow", su.shadow_follow);
            set_f(d->field_fx, "shadow_scale", su.shadow_scale);
            set_v2(d->field_fx, "shadow_offset", su.shadow_offset[0], su.shadow_offset[1]);
            while (gs_effect_loop(d->field_fx, "ShadowCapture"))
                gs_draw_sprite(cov_tex, 0, sw, sh);
            gs_blend_state_pop();
            gs_texrender_end(d->shadow_rt[0]);

            for (int axis = 0; axis < 2; ++axis) {
                gs_texture_t *in_s = gs_texrender_get_texture(d->shadow_rt[axis]);
                gs_texrender_reset(d->shadow_rt[1 - axis]);
                if (gs_texrender_begin(d->shadow_rt[1 - axis], sw, sh)) {
                    gs_ortho(0.0f, static_cast<float>(sw), 0.0f, static_cast<float>(sh), -10.0f, 10.0f);
                    gs_blend_state_push();
                    gs_blend_op(GS_BLEND_OP_ADD);
                    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
                    set_tx(d->field_fx, "input_tex", in_s, in_s);
                    set_v2(d->field_fx, "shadow_blur_step",
                           axis == 0 ? (1.0f / static_cast<float>(sw)) : 0.0f,
                           axis == 1 ? (1.0f / static_cast<float>(sh)) : 0.0f);
                    set_f(d->field_fx, "shadow_blur_sigma", su.shadow_blur_sigma);
                    while (gs_effect_loop(d->field_fx, "ShadowBlur"))
                        gs_draw_sprite(in_s, 0, sw, sh);
                    gs_blend_state_pop();
                    gs_texrender_end(d->shadow_rt[1 - axis]);
                }
            }
            shadow_field_tex = gs_texrender_get_texture(d->shadow_rt[0]);
        }
    }

    // 7) Volumetric God Rays (270p)
    gs_texture_t *rays_tex = nullptr;
    if (light.present && su.rays_amount > 0.001f) {
        const uint32_t rh = std::min(h, 270u);
        const uint32_t rw = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * rh / h));
        ensure_target(d->rays_rt, GS_RGBA);
        gs_texrender_reset(d->rays_rt);
        if (gs_texrender_begin(d->rays_rt, rw, rh)) {
            gs_ortho(0.0f, static_cast<float>(rw), 0.0f, static_cast<float>(rh), -10.0f, 10.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            set_tx(d->field_fx, "coverage_tex", cov_tex, cov_tex);
            set_tx(d->field_fx, "canopy_tex", gobo_tex, cov_tex);
            set_i(d->field_fx, "has_canopy", gobo_tex ? 1 : 0);
            set_i(d->field_fx, "custom_gobo_style", light.custom_gobo_style);
            set_v2(d->field_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
            set_f(d->field_fx, "subject_plane_scale", su.subject_plane_scale);
            set_v2(d->field_fx, "light_pos", su.position_uv[0], su.position_uv[1]);
            set_v2(d->field_fx, "light_emitter", su.emitter_uv[0], su.emitter_uv[1]);
            set_v3(d->field_fx, "light_axis", su.axis);
            set_f(d->field_fx, "light_height", su.height);
            set_v2(d->field_fx, "light_travel", su.light_travel[0], su.light_travel[1]);
            set_f(d->field_fx, "light_size", su.size);
            set_f(d->field_fx, "light_softness", su.softness);
            set_i(d->field_fx, "light_mode", su.light_mode);
            set_i(d->field_fx, "gobo_mode", su.gobo_mode);
            set_f(d->field_fx, "gobo_scale", su.gobo_scale);
            set_f(d->field_fx, "gobo_amount", su.gobo_amount);
            set_f(d->field_fx, "slat_count", su.slat_count);
            set_f(d->field_fx, "slat_open", su.slat_open);
            set_f(d->field_fx, "slat_fan", su.slat_fan);
            set_f(d->field_fx, "caustic_time", su.caustic_time);
            set_f(d->field_fx, "light_coverage_full", su.coverage_full);
            set_f(d->field_fx, "rays_width", su.rays_width);
            set_f(d->field_fx, "rays_detail", su.rays_detail);
            set_f(d->field_fx, "rays_time", su.rays_time);
            set_f(d->field_fx, "rays_drift", su.rays_drift);
            set_f(d->field_fx, "rays_opposing", su.rays_opposing);
            set_f(d->field_fx, "rays_fading", su.rays_fading);
            while (gs_effect_loop(d->field_fx, "GodRaysCapture"))
                gs_draw_sprite(cov_tex, 0, rw, rh);
            gs_blend_state_pop();
            gs_texrender_end(d->rays_rt);
            rays_tex = gs_texrender_get_texture(d->rays_rt);
        }
    }

    // 8) PrepareAndLight pass -> lit_rt (GS_RGBA16F linear HDR!)
    ensure_target(d->lit_rt, GS_RGBA16F);
    gs_texrender_reset(d->lit_rt);
    if (!gs_texrender_begin(d->lit_rt, w, h)) {
        obs_source_skip_video_filter(d->source);
        return;
    }
    gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

    float rim_rgb[3]{};
    obs_abgr_to_rgb_floats(snap.rim_color_abgr, rim_rgb);
    gs_texture_t *p_light_tex = has_particle_light && d->atmo_light_rt
                                    ? gs_texrender_get_texture(d->atmo_light_rt)
                                    : nullptr;

    set_tx(d->comp_fx, "scene_tex", base_tex, base_tex);
    set_tx(d->comp_fx, "coverage_tex", cov_tex, base_tex);
    set_tx(d->comp_fx, "reactive_spatial_tex", reactive_spatial_tex, base_tex);
    set_tx(d->comp_fx, "reactive_stats_tex", reactive_stats_tex, base_tex);
    set_tx(d->comp_fx, "color_ref_tex", color_ref_tex, base_tex);
    set_tx(d->comp_fx, "shadow_field_tex", shadow_field_tex, base_tex);
    set_tx(d->comp_fx, "canopy_tex", gobo_tex, base_tex);
    set_tx(d->comp_fx, "particle_light_tex", p_light_tex, base_tex);

    set_v2(d->comp_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
    set_i(d->comp_fx, "input_is_srgb", srgb ? 1 : 0);
    set_i(d->comp_fx, "output_is_srgb", srgb ? 1 : 0);
    set_i(d->comp_fx, "has_subject", ti.has_subject ? 1 : 0);
    set_f(d->comp_fx, "global_gain", tu.global_gain);
    set_f(d->comp_fx, "subject_gain", tu.subject_gain);
    set_f(d->comp_fx, "background_gain", tu.background_gain);
    set_f(d->comp_fx, "color_match", snap.color_match);
    set_i(d->comp_fx, "use_color_ref", color_ref_tex ? 1 : 0);

    set_f(d->comp_fx, "reactive_strength", snap.reactive_strength);
    set_i(d->comp_fx, "reactive_background", snap.reactive_bg ? 1 : 0);
    set_i(d->comp_fx, "has_reactive", reactive_spatial_tex ? 1 : 0);
    set_f(d->comp_fx, "follow_amount", snap.follow_brightness ? 1.0f : 0.0f);
    set_i(d->comp_fx, "follow_background", snap.follow_bg ? 1 : 0);
    set_f(d->comp_fx, "audio_boost", rt_time.audio_boost);
    set_f(d->comp_fx, "audio_flash", rt_time.audio_flash);

    set_i(d->comp_fx, "rim_enabled", rim_active ? 1 : 0);
    set_i(d->comp_fx, "rim_style", snap.rim_style);
    set_f(d->comp_fx, "rim_size", snap.rim_size);
    set_f(d->comp_fx, "rim_opacity", snap.rim_opacity);
    set_f(d->comp_fx, "rim_brightness", snap.rim_brightness);
    set_f(d->comp_fx, "rim_contrast", snap.rim_contrast);
    set_v3(d->comp_fx, "rim_color", rim_rgb);
    set_f(d->comp_fx, "rim_source_color", snap.rim_source_color);
    set_f(d->comp_fx, "rim_source_sat", snap.rim_source_sat);
    set_i(d->comp_fx, "rim_blend_mode", snap.rim_blend);
    set_v2(d->comp_fx, "rim_axis_single", ru.axis_single[0], ru.axis_single[1]);
    set_v2(d->comp_fx, "rim_axis_left", ru.axis_left[0], ru.axis_left[1]);
    set_v2(d->comp_fx, "rim_axis_right", ru.axis_right[0], ru.axis_right[1]);

    set_i(d->comp_fx, "light_active", light.present ? 1 : 0);
    set_i(d->comp_fx, "light_mode", su.light_mode);
    set_i(d->comp_fx, "gobo_mode", su.gobo_mode);
    set_f(d->comp_fx, "subject_plane_scale", light.present ? su.subject_plane_scale : (1.0f - 0.45f * snap.subject_depth));
    set_v2(d->comp_fx, "light_pos", su.position_uv[0], su.position_uv[1]);
    set_v2(d->comp_fx, "light_emitter", su.emitter_uv[0], su.emitter_uv[1]);
    set_v3(d->comp_fx, "light_axis", su.axis);
    set_f(d->comp_fx, "light_height", su.height);
    set_v2(d->comp_fx, "light_travel", su.light_travel[0], su.light_travel[1]);
    set_f(d->comp_fx, "light_size", su.size);
    set_f(d->comp_fx, "light_softness", su.softness);
    set_f(d->comp_fx, "light_falloff", su.falloff);
    set_f(d->comp_fx, "light_brightness_ev", su.brightness_ev);
    set_f(d->comp_fx, "light_darkness", su.darkness);
    set_f(d->comp_fx, "light_energy", su.light_energy);
    set_f(d->comp_fx, "light_surface_opacity", su.surface_opacity);
    set_f(d->comp_fx, "light_opacity", su.light_opacity);
    set_f(d->comp_fx, "light_coverage_full", su.coverage_full);
    set_v3(d->comp_fx, "light_color", su.light_color_lin);
    set_v3(d->comp_fx, "light_edge_color", su.edge_color_lin);
    set_f(d->comp_fx, "wash_intensity", su.wash_intensity);
    set_i(d->comp_fx, "wash_blend_mode", su.wash_blend);
    set_f(d->comp_fx, "gobo_scale", su.gobo_scale);
    set_f(d->comp_fx, "gobo_amount", su.gobo_amount);
    set_f(d->comp_fx, "slat_count", su.slat_count);
    set_f(d->comp_fx, "slat_open", su.slat_open);
    set_f(d->comp_fx, "slat_fan", su.slat_fan);
    set_f(d->comp_fx, "caustic_time", su.caustic_time);
    set_i(d->comp_fx, "has_canopy", gobo_tex ? 1 : 0);
    set_i(d->comp_fx, "custom_gobo_style", light.custom_gobo_style);
    set_v3(d->comp_fx, "leaf_shadow_color", su.leaf_shadow_color_lin);
    set_v3(d->comp_fx, "leaf_tint", su.leaf_tint_lin);
    set_f(d->comp_fx, "leaf_shadow_level", light.leaf_shadow_level);
    set_f(d->comp_fx, "leaf_edge_amount", light.leaf_edge_amount);
    set_f(d->comp_fx, "leaf_variation", light.leaf_variation);

    set_f(d->comp_fx, "shadow_amount", shadow_active ? snap.shadow_opacity : 0.0f);
    set_f(d->comp_fx, "shadow_follow", light.present ? su.shadow_follow : 0.0f);
    set_f(d->comp_fx, "shadow_scale", light.present ? su.shadow_scale : snap.shadow_scale);
    const float sh_ang = snap.shadow_angle_deg * 0.0174532925f;
    set_v2(d->comp_fx, "shadow_offset",
           light.present ? su.shadow_offset[0] : (std::sin(sh_ang) * snap.shadow_distance),
           light.present ? su.shadow_offset[1] : (-std::cos(sh_ang) * snap.shadow_distance));
    set_f(d->comp_fx, "shadow_softness", snap.shadow_softness);
    set_i(d->comp_fx, "has_shadow_field", shadow_field_tex ? 1 : 0);
    set_f(d->comp_fx, "shadow_source_color", snap.shadow_source_color);

    set_i(d->comp_fx, "has_particle_light", p_light_tex ? 1 : 0);
    set_v2(d->comp_fx, "particle_light_texel",
           1.0f / static_cast<float>(std::max(1u, w / 4)),
           1.0f / static_cast<float>(std::max(1u, h / 4)));

    while (gs_effect_loop(d->comp_fx, "PrepareAndLight"))
        gs_draw_sprite(base_tex, 0, w, h);

    gs_blend_state_pop();
    gs_texrender_end(d->lit_rt);

    gs_texrender_t *cur_lit_rt = d->lit_rt;
    gs_texture_t *lit_tex = gs_texrender_get_texture(cur_lit_rt);
    if (!lit_tex) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    // 8b) Multi-Light Studio Rig: composite additional Scene Lights (2nd & 3rd) in linear HDR!
    if (light_count >= 2) {
        const double now_sec = glow_animation_seconds();
        for (size_t li = 1; li < light_count; ++li) {
            const ResolvedSceneLight &xl = lights[li];
            GlowSpotlightUniforms xu{};
            glow_build_spotlight_uniforms(&xl.input, &xu);
            gs_texture_t *xg_tex = nullptr;
            if (xu.gobo_mode == 1 && d->canopy_fx)
                xg_tex = ensure_canopy_texture(d->canopy_fx, xl, now_sec);
            else if (xu.gobo_mode == 5)
                xg_tex = xl.custom_gobo_tex;

            gs_texrender_t *dst_rt = (cur_lit_rt == d->lit_rt) ? d->lit_extra_rt : d->lit_rt;
            ensure_target(dst_rt, GS_RGBA16F);
            if (cur_lit_rt == d->lit_rt)
                d->lit_extra_rt = dst_rt;
            else
                d->lit_rt = dst_rt;

            gs_texrender_reset(dst_rt);
            if (!gs_texrender_begin(dst_rt, w, h))
                break;
            gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
            gs_blend_state_push();
            gs_enable_blending(true);
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

            set_tx(d->comp_fx, "lit_tex", lit_tex, base_tex);
            set_tx(d->comp_fx, "scene_tex", base_tex, base_tex);
            set_tx(d->comp_fx, "coverage_tex", cov_tex, base_tex);
            set_tx(d->comp_fx, "canopy_tex", xg_tex, base_tex);
            set_tx(d->comp_fx, "color_ref_tex", color_ref_tex, base_tex);

            set_i(d->comp_fx, "light_active", 1);
            set_i(d->comp_fx, "light_mode", xu.light_mode);
            set_i(d->comp_fx, "gobo_mode", xu.gobo_mode);
            set_f(d->comp_fx, "subject_plane_scale", xu.subject_plane_scale);
            set_v2(d->comp_fx, "light_pos", xu.position_uv[0], xu.position_uv[1]);
            set_v2(d->comp_fx, "light_emitter", xu.emitter_uv[0], xu.emitter_uv[1]);
            set_v3(d->comp_fx, "light_axis", xu.axis);
            set_f(d->comp_fx, "light_height", xu.height);
            set_v2(d->comp_fx, "light_travel", xu.light_travel[0], xu.light_travel[1]);
            set_f(d->comp_fx, "light_size", xu.size);
            set_f(d->comp_fx, "light_softness", xu.softness);
            set_f(d->comp_fx, "light_falloff", xu.falloff);
            set_f(d->comp_fx, "light_brightness_ev", xu.brightness_ev);
            set_f(d->comp_fx, "light_energy", xu.light_energy);
            set_f(d->comp_fx, "light_surface_opacity", xu.surface_opacity);
            set_f(d->comp_fx, "light_opacity", xu.light_opacity);
            set_f(d->comp_fx, "light_coverage_full", xu.coverage_full);
            set_v3(d->comp_fx, "light_color", xu.light_color_lin);
            set_v3(d->comp_fx, "light_edge_color", xu.edge_color_lin);
            set_f(d->comp_fx, "wash_intensity", xu.wash_intensity);
            set_i(d->comp_fx, "wash_blend_mode", xu.wash_blend);
            set_f(d->comp_fx, "gobo_scale", xu.gobo_scale);
            set_f(d->comp_fx, "gobo_amount", xu.gobo_amount);
            set_f(d->comp_fx, "slat_count", xu.slat_count);
            set_f(d->comp_fx, "slat_open", xu.slat_open);
            set_f(d->comp_fx, "slat_fan", xu.slat_fan);
            set_f(d->comp_fx, "caustic_time", xu.caustic_time);
            set_i(d->comp_fx, "has_canopy", xg_tex ? 1 : 0);
            set_i(d->comp_fx, "custom_gobo_style", xl.custom_gobo_style);

            while (gs_effect_loop(d->comp_fx, "ApplyExtraLight"))
                gs_draw_sprite(lit_tex, 0, w, h);

            gs_blend_state_pop();
            gs_texrender_end(dst_rt);

            cur_lit_rt = dst_rt;
            lit_tex = gs_texrender_get_texture(cur_lit_rt);
            if (!lit_tex)
                break;
        }
        if (!lit_tex) {
            obs_source_skip_video_filter(d->source);
            return;
        }
    }

    // 9) Dual-Kawase HDR Light-Field Pyramid
    gs_texture_t *aux_policy_tex = (has_aux_policy && d->aux_policy_rt)
                                       ? gs_texrender_get_texture(d->aux_policy_rt)
                                       : nullptr;
    gs_texture_t *bloom_tex = nullptr;
    gs_texture_t *hi_tex = nullptr;
    if (screen_active) {
        run_kawase_pyramid(d->field_fx, lit_tex, aux_policy_tex, false, snap.screen_threshold,
                           w, h, snap.screen_spread, d->bloom_down, d->bloom_up, &bloom_tex);
        if (snap.screen_mode == GLOW_SCREEN_GLOW) {
            run_kawase_pyramid(d->field_fx, lit_tex, aux_policy_tex, true, snap.screen_threshold,
                               w, h, snap.screen_spread, d->hi_down, d->hi_up, &hi_tex);
        }
    }

    // 10) FinishComposite — draw directly into OBS output!
    gs_texture_t *atmo_tex = atmo_rendered && d->atmo_rt ? gs_texrender_get_texture(d->atmo_rt) : nullptr;
    gs_texture_t *prot_tex = is_scene_mode && d->protected_rt ? gs_texrender_get_texture(d->protected_rt) : nullptr;

    set_tx(d->comp_fx, "lit_tex", lit_tex, lit_tex);
    set_tx(d->comp_fx, "aux_policy_tex", aux_policy_tex, lit_tex);
    set_tx(d->comp_fx, "coverage_tex", cov_tex, lit_tex);
    set_tx(d->comp_fx, "bloom_tex", bloom_tex, lit_tex);
    set_tx(d->comp_fx, "highlight_tex", hi_tex ? hi_tex : bloom_tex, lit_tex);
    set_tx(d->comp_fx, "rays_tex", rays_tex, lit_tex);
    set_tx(d->comp_fx, "atmo_tex", atmo_tex, lit_tex);
    set_tx(d->comp_fx, "protected_tex", prot_tex, lit_tex);

    set_i(d->comp_fx, "input_is_srgb", srgb ? 1 : 0);
    set_i(d->comp_fx, "output_is_srgb", srgb ? 1 : 0);
    set_i(d->comp_fx, "has_subject", ti.has_subject ? 1 : 0);
    set_i(d->comp_fx, "has_aux_policy", aux_policy_tex ? 1 : 0);
    set_i(d->comp_fx, "screen_mode", snap.screen_mode);
    set_f(d->comp_fx, "screen_intensity", snap.screen_intensity);
    set_f(d->comp_fx, "screen_opacity", snap.screen_opacity);
    set_f(d->comp_fx, "screen_contrast", snap.screen_contrast);
    set_f(d->comp_fx, "light_wrap", snap.light_wrap);
    set_f(d->comp_fx, "audio_boost", rt_time.audio_boost);
    set_f(d->comp_fx, "audio_flash", rt_time.audio_flash);

    set_i(d->comp_fx, "has_rays", rays_tex ? 1 : 0);
    set_f(d->comp_fx, "rays_amount", light.present ? su.rays_amount : 0.0f);
    set_v3(d->comp_fx, "light_color", su.light_color_lin);
    set_f(d->comp_fx, "light_opacity", light.present ? su.light_opacity : 0.0f);
    set_f(d->comp_fx, "light_energy", light.present ? su.light_energy : 0.0f);

    set_i(d->comp_fx, "has_atmo", atmo_tex ? 1 : 0);
    set_i(d->comp_fx, "has_protected", prot_tex ? 1 : 0);

    set_v4(d->comp_fx, "tone_brightness_curve", tu.brightness_curve);
    set_v4(d->comp_fx, "tone_contrast_curve", tu.contrast_curve);
    set_v2(d->comp_fx, "tone_darken", tu.darken_response[0], tu.darken_response[1]);
    set_v3(d->comp_fx, "tone_tint_low", tu.tint_low);
    set_v3(d->comp_fx, "tone_tint_rise", tu.tint_rise);
    set_f(d->comp_fx, "tone_brightness", tu.brightness);
    set_f(d->comp_fx, "tone_contrast", tu.contrast);
    set_f(d->comp_fx, "tone_saturation", tu.saturation_gain);
    set_f(d->comp_fx, "tone_vibrance", tu.vibrance);
    set_i(d->comp_fx, "tone_white_tint", tu.is_white_tint ? 1 : 0);

    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    while (gs_effect_loop(d->comp_fx, "FinishComposite"))
        gs_draw_sprite(lit_tex, 0, w, h);
    gs_blend_state_pop();
}

} // namespace

void register_plexus_glow_compositor_filter()
{
    static obs_source_info info{};
    info.id = kSourceId;
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = [](void *) { return obs_module_text("Compositor.Name"); };
    info.create = comp_create;
    info.destroy = comp_destroy;
    info.update = comp_update;
    info.video_tick = comp_tick;
    info.video_render = comp_render;
    info.video_get_color_space = comp_get_color_space;
    info.get_defaults = comp_defaults;
    info.get_properties = comp_properties;
    obs_register_source(&info);
}
