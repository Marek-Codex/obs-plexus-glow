#include "GlowCompositorFilter.hpp"
#include "CompositorTypes.hpp"

#include <graphics/matrix4.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace plexus::glow;
using namespace plexus::glow::comp;

void write_look_to_data(obs_data_t *s, const CompLookState &l)
{
    obs_data_set_double(s, kSubjectDepth, l.subject_depth);
    obs_data_set_double(s, kMasterIntensity, l.master_intensity);

    obs_data_set_int(s, kScreenMode, l.screen_mode);
    obs_data_set_double(s, kScreenIntensity, l.screen_intensity);
    obs_data_set_double(s, kScreenOpacity, l.screen_opacity);
    obs_data_set_double(s, kScreenSpread, l.screen_spread);
    obs_data_set_double(s, kScreenThreshold, l.screen_threshold);
    obs_data_set_double(s, kScreenContrast, l.screen_contrast);
    obs_data_set_double(s, kLightWrap, l.light_wrap);

    obs_data_set_double(s, kExposure, l.exposure_ev);
    obs_data_set_double(s, kSubjectExp, l.subject_exposure_ev);
    obs_data_set_double(s, kBgExp, l.background_exposure_ev);
    obs_data_set_double(s, kBrightness, l.brightness);
    obs_data_set_double(s, kContrast, l.contrast);
    obs_data_set_double(s, kSaturation, l.saturation);
    obs_data_set_double(s, kVibrance, l.vibrance);
    obs_data_set_int(s, kTintColor, l.tint_abgr);

    obs_data_set_double(s, kColorMatch, l.color_match);
    obs_data_set_double(s, kReactiveStrength, l.reactive_strength);
    obs_data_set_bool(s, kReactiveBg, l.reactive_bg);
    obs_data_set_bool(s, kFollowBrightness, l.follow_brightness);
    obs_data_set_double(s, kFollowDarken, l.follow_darken);
    obs_data_set_double(s, kFollowBrighten, l.follow_brighten);
    obs_data_set_bool(s, kFollowBg, l.follow_bg);
    obs_data_set_double(s, kReactiveSmooth, l.reactive_smoothing);
    obs_data_set_double(s, kAudioGain, l.audio_gain);
    obs_data_set_int(s, kAudioBandMode, l.audio_band_mode);

    obs_data_set_bool(s, kRimEnabled, l.rim_enabled);
    obs_data_set_int(s, kRimStyle, l.rim_style);
    obs_data_set_int(s, kRimFollow, l.rim_follow_mode);
    obs_data_set_double(s, kRimAngle, l.rim_angle_deg);
    obs_data_set_double(s, kRimSize, l.rim_size);
    obs_data_set_double(s, kRimOpacity, l.rim_opacity);
    obs_data_set_double(s, kRimBrightness, l.rim_brightness);
    obs_data_set_double(s, kRimContrast, l.rim_contrast);
    obs_data_set_bool(s, kRimIgnoreBorders, l.rim_ignore_borders);
    obs_data_set_int(s, kRimColor, l.rim_color_abgr);
    obs_data_set_double(s, kRimSourceColor, l.rim_source_color);
    obs_data_set_double(s, kRimSourceSat, l.rim_source_sat);
    obs_data_set_int(s, kRimBlend, l.rim_blend);

    obs_data_set_bool(s, kShadowEnabled, l.shadow_enabled);
    obs_data_set_bool(s, kShadowFollow, l.shadow_follow);
    obs_data_set_double(s, kShadowOpacity, l.shadow_opacity);
    obs_data_set_double(s, kShadowSoftness, l.shadow_softness);
    obs_data_set_double(s, kShadowScale, l.shadow_scale);
    obs_data_set_double(s, kShadowDistance, l.shadow_distance);
    obs_data_set_double(s, kShadowAngle, l.shadow_angle_deg);
    obs_data_set_double(s, kShadowSourceColor, l.shadow_source_color);
}

CompLookState read_look_from_data(obs_data_t *s)
{
    CompLookState l;
    l.subject_depth = static_cast<float>(obs_data_get_double(s, kSubjectDepth));
    l.master_intensity = static_cast<float>(std::clamp(obs_data_get_double(s, kMasterIntensity), 0.0, 1.0));

    l.screen_mode = static_cast<int>(obs_data_get_int(s, kScreenMode));
    l.screen_intensity = static_cast<float>(obs_data_get_double(s, kScreenIntensity));
    l.screen_opacity = static_cast<float>(obs_data_get_double(s, kScreenOpacity));
    l.screen_spread = static_cast<float>(obs_data_get_double(s, kScreenSpread));
    l.screen_threshold = static_cast<float>(obs_data_get_double(s, kScreenThreshold));
    l.screen_contrast = static_cast<float>(obs_data_get_double(s, kScreenContrast));
    l.light_wrap = static_cast<float>(obs_data_get_double(s, kLightWrap));

    l.exposure_ev = static_cast<float>(obs_data_get_double(s, kExposure));
    l.subject_exposure_ev = static_cast<float>(obs_data_get_double(s, kSubjectExp));
    l.background_exposure_ev = static_cast<float>(obs_data_get_double(s, kBgExp));
    l.brightness = static_cast<float>(obs_data_get_double(s, kBrightness));
    l.contrast = static_cast<float>(obs_data_get_double(s, kContrast));
    l.saturation = static_cast<float>(obs_data_get_double(s, kSaturation));
    l.vibrance = static_cast<float>(obs_data_get_double(s, kVibrance));
    l.tint_abgr = static_cast<uint32_t>(obs_data_get_int(s, kTintColor));

    l.color_match = static_cast<float>(obs_data_get_double(s, kColorMatch));
    l.reactive_strength = static_cast<float>(obs_data_get_double(s, kReactiveStrength));
    l.reactive_bg = obs_data_get_bool(s, kReactiveBg);
    l.follow_brightness = obs_data_get_bool(s, kFollowBrightness);
    l.follow_darken = static_cast<float>(obs_data_get_double(s, kFollowDarken));
    l.follow_brighten = static_cast<float>(obs_data_get_double(s, kFollowBrighten));
    l.follow_bg = obs_data_get_bool(s, kFollowBg);
    l.reactive_smoothing = static_cast<float>(obs_data_get_double(s, kReactiveSmooth));
    l.audio_gain = static_cast<float>(obs_data_get_double(s, kAudioGain));
    l.audio_band_mode = static_cast<int>(obs_data_get_int(s, kAudioBandMode));

    l.rim_enabled = obs_data_get_bool(s, kRimEnabled);
    l.rim_style = static_cast<int>(obs_data_get_int(s, kRimStyle));
    l.rim_follow_mode = static_cast<int>(obs_data_get_int(s, kRimFollow));
    l.rim_angle_deg = static_cast<float>(obs_data_get_double(s, kRimAngle));
    l.rim_size = static_cast<float>(obs_data_get_double(s, kRimSize));
    l.rim_opacity = static_cast<float>(obs_data_get_double(s, kRimOpacity));
    l.rim_brightness = static_cast<float>(obs_data_get_double(s, kRimBrightness));
    l.rim_contrast = static_cast<float>(obs_data_get_double(s, kRimContrast));
    l.rim_ignore_borders = obs_data_get_bool(s, kRimIgnoreBorders);
    l.rim_color_abgr = static_cast<uint32_t>(obs_data_get_int(s, kRimColor));
    l.rim_source_color = static_cast<float>(obs_data_get_double(s, kRimSourceColor));
    l.rim_source_sat = static_cast<float>(obs_data_get_double(s, kRimSourceSat));
    l.rim_blend = static_cast<int>(obs_data_get_int(s, kRimBlend));

    l.shadow_enabled = obs_data_get_bool(s, kShadowEnabled);
    l.shadow_follow = obs_data_get_bool(s, kShadowFollow);
    l.shadow_opacity = static_cast<float>(obs_data_get_double(s, kShadowOpacity));
    l.shadow_softness = static_cast<float>(obs_data_get_double(s, kShadowSoftness));
    l.shadow_scale = static_cast<float>(obs_data_get_double(s, kShadowScale));
    l.shadow_distance = static_cast<float>(obs_data_get_double(s, kShadowDistance));
    l.shadow_angle_deg = static_cast<float>(obs_data_get_double(s, kShadowAngle));
    l.shadow_source_color = static_cast<float>(obs_data_get_double(s, kShadowSourceColor));
    return l;
}

void save_snapshot_slot(CompData *d, int slot)
{
    if (!d || slot < 0 || slot >= 4)
        return;
    CompLookState look;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        look = d->pending.look;
        d->saved_snapshots[slot] = look;
        d->has_snapshot[slot] = true;
    }
    if (d->source) {
        obs_data_t *s = obs_source_get_settings(d->source);
        obs_data_t *sub = obs_data_create();
        write_look_to_data(sub, look);
        const std::string key = "snapshot_" + std::to_string(slot);
        obs_data_set_obj(s, key.c_str(), sub);
        obs_data_release(sub);
        obs_data_release(s);
    }
}

void recall_snapshot_slot(CompData *d, int slot)
{
    if (!d || slot < 0 || slot >= 4)
        return;
    std::lock_guard<std::mutex> lk(d->mutex);
    if (!d->has_snapshot[slot])
        return;
    if (d->morph_active && d->morph_duration > 0.001f) {
        const float u = std::clamp(d->morph_elapsed / d->morph_duration, 0.0f, 1.0f);
        const float su = u * u * (3.0f - 2.0f * u);
        d->morph_from = lerp_look_oklab(d->morph_from, d->morph_to, su);
    } else {
        d->morph_from = d->pending.look;
    }
    d->morph_to = d->saved_snapshots[slot];
    d->morph_duration = std::clamp(d->pending.snapshot_duration, 0.0f, 5.0f);
    d->morph_elapsed = 0.0f;
    if (d->morph_duration <= 0.01f) {
        d->pending.look = d->morph_to;
        d->morph_active = false;
    } else {
        d->morph_active = true;
    }
}

void hotkey_bypass_cb(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
    if (!pressed)
        return;
    auto *d = static_cast<CompData *>(data);
    if (d)
        d->bypass_active.store(!d->bypass_active.load(std::memory_order_relaxed),
                               std::memory_order_relaxed);
}

void hotkey_snap_cb(void *data, obs_hotkey_id id, obs_hotkey_t *, bool pressed)
{
    if (!pressed)
        return;
    auto *d = static_cast<CompData *>(data);
    if (!d)
        return;
    for (int i = 0; i < 4; ++i) {
        if (d->hk_snap[i] == id) {
            recall_snapshot_slot(d, i);
            break;
        }
    }
}

void comp_defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, kPreset, 0);
    obs_data_set_default_bool(s, kShowAdvanced, false);
    obs_data_set_default_double(s, kSubjectDepth, 0.45);
    obs_data_set_default_double(s, kMasterIntensity, 1.0);
    obs_data_set_default_int(s, kPerfProfile, 1); // Balanced
    obs_data_set_default_int(s, kDebugView, 0);

    obs_data_set_default_int(s, kSnapshotSlot, 0);
    obs_data_set_default_double(s, kSnapshotDuration, 1.0);
    obs_data_set_default_int(s, kTriggerSnapshotCmd, 0);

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
    obs_data_set_default_string(s, kRefSourceUuid, "");
    obs_data_set_default_double(s, kColorMatch, 0.0);

    obs_data_set_default_string(s, kReactiveSource, "");
    obs_data_set_default_string(s, kReactiveSourceUuid, "");
    obs_data_set_default_double(s, kReactiveStrength, 0.0);
    obs_data_set_default_bool(s, kReactiveBg, false);
    obs_data_set_default_bool(s, kFollowBrightness, false);
    obs_data_set_default_double(s, kFollowDarken, 1.0);
    obs_data_set_default_double(s, kFollowBrighten, 0.6);
    obs_data_set_default_bool(s, kFollowBg, false);
    obs_data_set_default_double(s, kReactiveSmooth, 50.0);
    obs_data_set_default_string(s, kAudioSource, "");
    obs_data_set_default_string(s, kAudioSourceUuid, "");
    obs_data_set_default_double(s, kAudioGain, 0.0);
    obs_data_set_default_int(s, kAudioBandMode, 0);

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
    n.look = read_look_from_data(s);
    n.perf_profile = static_cast<int>(obs_data_get_int(s, kPerfProfile));
    n.debug_view = static_cast<int>(obs_data_get_int(s, kDebugView));
    n.snapshot_duration = static_cast<float>(std::clamp(obs_data_get_double(s, kSnapshotDuration), 0.0, 5.0));

    // Read dynamic subject_<id> and subject_grp_<uuid>_<id> checkboxes
    obs_data_item_t *it = obs_data_first(s);
    while (it) {
        const char *name = obs_data_item_get_name(it);
        if (name && std::strncmp(name, "subject_", 8) == 0 && obs_data_item_get_bool(it))
            n.subject_keys.emplace(name);
        obs_data_item_next(&it);
    }

    const char *rs = obs_data_get_string(s, kRefSource);
    const char *rsu = obs_data_get_string(s, kRefSourceUuid);
    n.ref_source_name = rs ? rs : "";
    n.ref_source_uuid = rsu ? rsu : "";

    const char *re = obs_data_get_string(s, kReactiveSource);
    const char *reu = obs_data_get_string(s, kReactiveSourceUuid);
    n.reactive_source_name = re ? re : "";
    n.reactive_source_uuid = reu ? reu : "";

    const char *as = obs_data_get_string(s, kAudioSource);
    const char *asu = obs_data_get_string(s, kAudioSourceUuid);
    n.audio_source_name = as ? as : "";
    n.audio_source_uuid = asu ? asu : "";

    const int snap_cmd = static_cast<int>(obs_data_get_int(s, kTriggerSnapshotCmd));

    {
        std::lock_guard<std::mutex> lk(d->mutex);
        // Clear stale UUIDs when the user selects a different display name
        if (n.reactive_source_name != d->pending.reactive_source_name &&
            n.reactive_source_uuid == d->pending.reactive_source_uuid)
            n.reactive_source_uuid.clear();
        if (n.ref_source_name != d->pending.ref_source_name &&
            n.ref_source_uuid == d->pending.ref_source_uuid)
            n.ref_source_uuid.clear();
        if (n.audio_source_name != d->pending.audio_source_name &&
            n.audio_source_uuid == d->pending.audio_source_uuid)
            n.audio_source_uuid.clear();

        d->pending = std::move(n);
        d->morph_active = false;

        // Hydrate persisted Snapshot slots A..D
        for (int i = 0; i < 4; ++i) {
            const std::string key = "snapshot_" + std::to_string(i);
            obs_data_t *sub = obs_data_get_obj(s, key.c_str());
            if (sub) {
                d->saved_snapshots[i] = read_look_from_data(sub);
                d->has_snapshot[i] = true;
                obs_data_release(sub);
            }
        }
    }

    if (snap_cmd != 0) {
        obs_data_set_int(s, kTriggerSnapshotCmd, 0);
        if (snap_cmd <= -1 && snap_cmd >= -4)
            save_snapshot_slot(d, (-snap_cmd) - 1);
        else if (snap_cmd >= 1 && snap_cmd <= 4)
            recall_snapshot_slot(d, snap_cmd - 1);
    }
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

    d->hk_bypass = obs_hotkey_register_source(source, "plexus_glow.bypass",
                                              "Plexus Glow: Toggle Bypass All Lighting",
                                              hotkey_bypass_cb, d);
    const char *snap_ids[4] = {
        "plexus_glow.snapshot_a", "plexus_glow.snapshot_b",
        "plexus_glow.snapshot_c", "plexus_glow.snapshot_d",
    };
    const char *snap_labels[4] = {
        "Plexus Glow: Recall Snapshot A", "Plexus Glow: Recall Snapshot B",
        "Plexus Glow: Recall Snapshot C", "Plexus Glow: Recall Snapshot D",
    };
    for (int i = 0; i < 4; ++i)
        d->hk_snap[i] = obs_hotkey_register_source(source, snap_ids[i], snap_labels[i],
                                                   hotkey_snap_cb, d);
    return d;
}

void comp_destroy(void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (d->hk_bypass != OBS_INVALID_HOTKEY_ID)
        obs_hotkey_unregister(d->hk_bypass);
    for (int i = 0; i < 4; ++i) {
        if (d->hk_snap[i] != OBS_INVALID_HOTKEY_ID)
            obs_hotkey_unregister(d->hk_snap[i]);
    }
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
    std::string audio_name, audio_uuid;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        audio_name = d->pending.audio_source_name;
        audio_uuid = d->pending.audio_source_uuid;
        if (d->morph_active) {
            d->morph_elapsed += d->last_dt;
            if (d->morph_elapsed >= d->morph_duration) {
                d->pending.look = d->morph_to;
                d->morph_active = false;
            }
        }
    }
    std::string res_uuid, res_name;
    d->audio.update_attachment(audio_name, audio_uuid, &res_uuid, &res_name);
    if (!res_uuid.empty() && res_uuid != audio_uuid) {
        std::lock_guard<std::mutex> lk(d->mutex);
        d->pending.audio_source_uuid = res_uuid;
        if (!res_name.empty())
            d->pending.audio_source_name = res_name;
    }
    d->audio.tick_smooth(d->last_dt);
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

bool gen_studio_rig_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *parent = d && d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (!scene)
        return false;
    const float cw = static_cast<float>(std::max(1u, obs_source_get_width(parent)));
    const float ch = static_cast<float>(std::max(1u, obs_source_get_height(parent)));
    const std::string base = obs_source_get_name(parent);

    auto spawn = [&](const char *suffix, int mode, double kelvin, double ev, double wash,
                     float px, float py, float sc) {
        obs_data_t *ld = obs_data_create();
        obs_data_set_int(ld, "light_mode", mode);
        obs_data_set_int(ld, "color_mode", 1);
        obs_data_set_double(ld, "kelvin_temp", kelvin);
        obs_data_set_double(ld, "brightness_ev", ev);
        obs_data_set_double(ld, "wash_intensity", wash);
        obs_data_set_double(ld, "darkness", 1.8);
        obs_data_set_double(ld, "rays_amount", mode == GLOW_LIGHT_BLINDS ? 0.35 : 0.0);
        obs_source_t *l = obs_source_create("plexus_glow_light_source", (base + suffix).c_str(), ld, nullptr);
        obs_data_release(ld);
        if (!l)
            return;
        obs_sceneitem_t *it = obs_scene_add(scene, l);
        if (it) {
            obs_transform_info ti{};
            ti.alignment = OBS_ALIGN_CENTER;
            ti.pos.x = cw * px;
            ti.pos.y = ch * py;
            ti.scale.x = ti.scale.y = std::max(0.45f, ch * sc / 512.0f);
            obs_sceneitem_set_info2(it, &ti);
        }
        obs_source_release(l);
    };

    // Spawn Back/Rim first, Fill second, Key last so Key is topmost (Primary Key Light [0])!
    spawn(" Back Rim (3800K)", GLOW_LIGHT_BLINDS, 3800.0, 0.85, 0.0, 0.80f, 0.28f, 0.65f);
    spawn(" Fill Wash (6500K)", GLOW_LIGHT_WASH, 6500.0, 0.40, 0.32, 0.20f, 0.55f, 0.90f);
    spawn(" Key Light (5200K)", GLOW_LIGHT_SPOTLIGHT, 5200.0, 0.90, 0.0, 0.50f, 0.38f, 0.72f);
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

bool snap_save_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const int slot = static_cast<int>(std::clamp<long long>(obs_data_get_int(s, kSnapshotSlot), 0, 3));
    obs_data_release(s);
    save_snapshot_slot(d, slot);
    return false;
}

bool snap_recall_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const int slot = static_cast<int>(std::clamp<long long>(obs_data_get_int(s, kSnapshotSlot), 0, 3));
    obs_data_release(s);
    recall_snapshot_slot(d, slot);
    return false;
}

void enum_subject_items_recursive(obs_scene_t *scene, obs_properties_t *sc,
                                  const std::string &prefix, bool is_root, unsigned depth)
{
    if (!scene || depth > 16)
        return;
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
            const char *lbl = obs_source_get_name(src);
            const std::string full_lbl = prefix + (lbl && *lbl ? lbl : "Scene Item");
            if (obs_sceneitem_is_group(it)) {
                enum_subject_items_recursive(obs_sceneitem_group_get_scene(it), sc,
                                             full_lbl + " / ", false, depth + 1);
            } else {
                const std::string key = subject_setting_key_qualified(scene, it, is_root);
                obs_properties_add_bool(sc, key.c_str(), full_lbl.c_str());
            }
        }
        obs_sceneitem_release(it);
    }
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

    obs_properties_add_float_slider(p, kMasterIntensity, "Master Intensity", 0.0, 1.0, 0.01);

    obs_property_t *pp = obs_properties_add_list(p, kPerfProfile, "Performance Profile",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pp, "Eco (180p Fields, 8 Rays, 15 Hz Grid)", 0);
    obs_property_list_add_int(pp, "Balanced (270p Fields, 16 Rays, 30 Hz Grid)", 1);
    obs_property_list_add_int(pp, "Quality / Cinematic (360p Fields, 24 Rays, 60 Hz Grid)", 2);

    obs_property_t *dv = obs_properties_add_list(p, kDebugView, "Diagnostic View",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(dv, "Final Output", 0);
    obs_property_list_add_int(dv, "50/50 Before / After Split", 1);
    obs_property_list_add_int(dv, "Subject / Rim / Light Mask", 2);
    obs_property_list_add_int(dv, "Dual-Kawase Bloom Field", 3);
    obs_property_list_add_int(dv, "16x9 Reactive Ambilight Grid", 4);
    obs_property_list_add_int(dv, "Shadow & God-Rays Field", 5);

    obs_properties_t *sn = obs_properties_create();
    obs_property_t *sl = obs_properties_add_list(sn, kSnapshotSlot, "Snapshot Slot",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(sl, "Snapshot A", 0);
    obs_property_list_add_int(sl, "Snapshot B", 1);
    obs_property_list_add_int(sl, "Snapshot C", 2);
    obs_property_list_add_int(sl, "Snapshot D", 3);
    obs_property_t *sd = obs_properties_add_float_slider(sn, kSnapshotDuration, "Morph Transition", 0.0, 5.0, 0.05);
    obs_property_float_set_suffix(sd, " s");
    obs_properties_add_button2(sn, "btn_snap_save", "Save Current Look to Slot", snap_save_clicked, data);
    obs_properties_add_button2(sn, "btn_snap_recall", "Morph to Selected Slot", snap_recall_clicked, data);
    obs_properties_add_group(p, "grp_snapshots", "Live Lighting Snapshots (Hotkeys A-D)", OBS_GROUP_NORMAL, sn);

    obs_properties_t *sc = obs_properties_create();
    obs_properties_add_float_slider(sc, kSubjectDepth, "Subject Separation", 0.0, 1.0, 0.01);
    obs_source_t *parent = d && d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (scene) {
        enum_subject_items_recursive(scene, sc, "", true, 0);
        obs_properties_add_button2(sc, "btn_add_light", "Add Plexus Scene Light", add_light_clicked, data);
        obs_properties_add_button2(sc, "btn_gen_rig", "Generate 3-Point Studio Rig", gen_studio_rig_clicked, data);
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
    obs_property_t *bm = obs_properties_add_list(re, kAudioBandMode, "Audio Frequency Band",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(bm, "Full Spectrum (RMS)", 0);
    obs_property_list_add_int(bm, "Bass / Kick (< 180 Hz)", 1);
    obs_property_list_add_int(bm, "Voice / Midrange (180-2200 Hz)", 2);
    obs_property_list_add_int(bm, "Treble / Sparkle (> 2200 Hz)", 3);
    obs_property_list_add_int(bm, "Multi-Band Split (Bass=Glow, Mid=Ambi, High=Rim/Atmo)", 4);
    obs_properties_add_group(p, "grp_reactive", "Reactive Lighting & 3-Band Audio", OBS_GROUP_NORMAL, re);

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

} // namespace

void register_plexus_glow_compositor_filter()
{
    static obs_source_info info{};
    info.id = kSourceId;
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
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
