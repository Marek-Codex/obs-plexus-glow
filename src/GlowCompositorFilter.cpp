#include "GlowCompositorFilter.hpp"
#include "AtmosphereSource.hpp"
#include "CompositorTypes.hpp"
#include "StudioEnvironment.hpp"

#include <graphics/matrix4.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace plexus::glow::comp {

CompLookState current_effective_look_locked(const CompData *d)
{
    if (!d)
        return CompLookState{};
    if (d->morph_active && d->morph_duration > 0.001f) {
        const float u = std::clamp(d->morph_elapsed / d->morph_duration, 0.0f, 1.0f);
        const float su = u * u * (3.0f - 2.0f * u);
        return lerp_look_oklab(d->morph_from, d->morph_to, su);
    }
    return d->pending.look;
}

void persist_source_ref_settings(obs_source_t *filter_src,
                                 const char *name_key, const std::string &resolved_name,
                                 const char *uuid_key, const std::string &resolved_uuid)
{
    if (!filter_src)
        return;
    obs_data_t *s = obs_source_get_settings(filter_src);
    if (!s)
        return;
    if (uuid_key && !resolved_uuid.empty()) {
        const char *cur = obs_data_get_string(s, uuid_key);
        if (!cur || resolved_uuid != cur)
            obs_data_set_string(s, uuid_key, resolved_uuid.c_str());
    }
    if (name_key && !resolved_name.empty()) {
        const char *cur = obs_data_get_string(s, name_key);
        if (!cur || resolved_name != cur)
            obs_data_set_string(s, name_key, resolved_name.c_str());
    }
    obs_data_release(s);
}

void sync_resolved_source_ref(CompData *d,
                              std::string CompSnapshot::*name_member,
                              std::string CompSnapshot::*uuid_member,
                              const std::string &prev_name,
                              const std::string &prev_uuid,
                              const char *name_key, const std::string &resolved_name,
                              const char *uuid_key, const std::string &resolved_uuid)
{
    const bool uuid_changed = !resolved_uuid.empty() && resolved_uuid != prev_uuid;
    const bool name_changed = !resolved_name.empty() && resolved_name != prev_name;
    if (!uuid_changed && !name_changed)
        return;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        if (!resolved_uuid.empty())
            d->pending.*uuid_member = resolved_uuid;
        if (!resolved_name.empty())
            d->pending.*name_member = resolved_name;
    }
    persist_source_ref_settings(d->source, name_key, resolved_name, uuid_key, resolved_uuid);
}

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

    obs_data_set_double(s, kFogAmount, l.fog_amount);
    obs_data_set_int(s, kFogColor, l.fog_color_abgr);
    obs_data_set_double(s, kFogHeight, l.fog_height);
    obs_data_set_double(s, kFogSpeed, l.fog_speed);
    obs_data_set_double(s, kFogLight, l.fog_light);

#define X(name, def) obs_data_set_double(s, #name, l.name);
    PLEXUS_SCENERY_FLOATS(X)
#undef X
#define X(name, def) obs_data_set_int(s, #name, l.name);
    PLEXUS_SCENERY_COLORS(X)
#undef X
    obs_data_set_int(s, kWaveMode, l.wave_mode);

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

    // Snapshots and packs saved before fog existed lack these keys: keep the defaults
    if (obs_data_has_user_value(s, kFogAmount))
        l.fog_amount = static_cast<float>(std::clamp(obs_data_get_double(s, kFogAmount), 0.0, 1.0));
    if (obs_data_has_user_value(s, kFogColor))
        l.fog_color_abgr = static_cast<uint32_t>(obs_data_get_int(s, kFogColor));
    if (obs_data_has_user_value(s, kFogHeight))
        l.fog_height = static_cast<float>(obs_data_get_double(s, kFogHeight));
    if (obs_data_has_user_value(s, kFogSpeed))
        l.fog_speed = static_cast<float>(obs_data_get_double(s, kFogSpeed));
    if (obs_data_has_user_value(s, kFogLight))
        l.fog_light = static_cast<float>(obs_data_get_double(s, kFogLight));

#define X(name, def)                       \
    if (obs_data_has_user_value(s, #name)) \
        l.name = static_cast<float>(obs_data_get_double(s, #name));
    PLEXUS_SCENERY_FLOATS(X)
#undef X
#define X(name, def)                       \
    if (obs_data_has_user_value(s, #name)) \
        l.name = static_cast<uint32_t>(obs_data_get_int(s, #name));
    PLEXUS_SCENERY_COLORS(X)
#undef X
    l.wave_mode = std::clamp(static_cast<int>(obs_data_get_int(s, kWaveMode)), 0, 2);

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
        look = current_effective_look_locked(d);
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

bool recall_snapshot_slot(CompData *d, int slot)
{
    if (!d || slot < 0 || slot >= 4)
        return false;
    CompLookState target{};
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        if (!d->has_snapshot[slot])
            return false;
        d->morph_from = current_effective_look_locked(d);
        d->morph_to = d->saved_snapshots[slot];
        d->pending.look = d->morph_to;
        d->morph_duration = std::clamp(d->pending.snapshot_duration, 0.0f, 5.0f);
        d->morph_elapsed = 0.0f;
        d->morph_active = (d->morph_duration > 0.01f);
        target = d->morph_to;
    }
    if (d->source) {
        obs_data_t *s = obs_source_get_settings(d->source);
        write_look_to_data(s, target);
        obs_data_release(s);
    }
    return true;
}

} // namespace plexus::glow::comp

namespace {

using namespace plexus::glow;
using namespace plexus::glow::comp;

std::mutex g_instances_mutex;
std::vector<CompData *> g_instances;
bool g_proc_registered = false;

void refresh_renamed_source_names_in_settings(obs_source_t *filter_src)
{
    if (!filter_src)
        return;
    obs_data_t *s = obs_source_get_settings(filter_src);
    if (!s)
        return;
    auto sync_one = [&](const char *name_key, const char *uuid_key) {
        const char *u = obs_data_get_string(s, uuid_key);
        if (!u || !*u)
            return;
        obs_source_t *src = obs_get_source_by_uuid(u);
        if (!src)
            return;
        if (!obs_source_removed(src)) {
            const char *cur_name = obs_source_get_name(src);
            const char *saved_name = obs_data_get_string(s, name_key);
            if (cur_name && *cur_name && (!saved_name || std::strcmp(cur_name, saved_name) != 0))
                obs_data_set_string(s, name_key, cur_name);
        }
        obs_source_release(src);
    };
    sync_one(kRefSource, kRefSourceUuid);
    sync_one(kReactiveSource, kReactiveSourceUuid);
    sync_one(kAudioSource, kAudioSourceUuid);
    obs_data_release(s);
}

void plexus_glow_trigger_proc(void *, calldata_t *cd)
{
    const char *target = nullptr;
    const char *action = nullptr;
    calldata_get_string(cd, "target", &target);
    calldata_get_string(cd, "action", &action);
    const std::string t_str = target ? target : "";
    const std::string a_str = action ? action : "";
    bool ok = false;

    std::vector<CompData *> matched;
    {
        std::lock_guard<std::mutex> lk(g_instances_mutex);
        for (CompData *inst : g_instances) {
            if (!inst || !inst->source)
                continue;
            if (t_str.empty()) {
                matched.push_back(inst);
                continue;
            }
            const char *sn = obs_source_get_name(inst->source);
            obs_source_t *parent = obs_filter_get_parent(inst->source);
            const char *pn = parent ? obs_source_get_name(parent) : nullptr;
            if ((sn && t_str == sn) || (pn && t_str == pn))
                matched.push_back(inst);
        }
    }

    for (CompData *d : matched) {
        if (a_str == "snapshot_a") ok |= recall_snapshot_slot(d, 0);
        else if (a_str == "snapshot_b") ok |= recall_snapshot_slot(d, 1);
        else if (a_str == "snapshot_c") ok |= recall_snapshot_slot(d, 2);
        else if (a_str == "snapshot_d") ok |= recall_snapshot_slot(d, 3);
        else if (a_str == "save_snapshot_a") { save_snapshot_slot(d, 0); ok = true; }
        else if (a_str == "save_snapshot_b") { save_snapshot_slot(d, 1); ok = true; }
        else if (a_str == "save_snapshot_c") { save_snapshot_slot(d, 2); ok = true; }
        else if (a_str == "save_snapshot_d") { save_snapshot_slot(d, 3); ok = true; }
        else if (a_str == "bypass_on") {
            d->bypass_active.store(true, std::memory_order_relaxed);
            ok = true;
        } else if (a_str == "bypass_off") {
            d->bypass_active.store(false, std::memory_order_relaxed);
            ok = true;
        } else if (a_str == "bypass_toggle") {
            d->bypass_active.store(!d->bypass_active.load(std::memory_order_relaxed),
                                   std::memory_order_relaxed);
            ok = true;
        } else if (a_str == "burst") {
            obs_source_t *parent = obs_filter_get_parent(d->source);
            obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
            if (scene)
                ok |= trigger_scene_atmosphere_burst(scene);
        } else if (a_str.rfind("env_", 0) == 0 && a_str.size() == 5) {
            const int eid = a_str[4] - '0';
            if (eid >= 1 && eid <= kStudioEnvironmentCount)
                ok |= apply_studio_environment(d, eid);
        }
    }
    calldata_set_bool(cd, "success", ok);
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
    const CompLookState ld{};
    obs_data_set_default_int(s, kPreset, 0);
    obs_data_set_default_bool(s, kShowAdvanced, false);
    obs_data_set_default_double(s, kSubjectDepth, ld.subject_depth);
    obs_data_set_default_double(s, kMasterIntensity, ld.master_intensity);
    obs_data_set_default_int(s, kPerfProfile, 1); // Balanced
    obs_data_set_default_int(s, kDebugView, 0);

    obs_data_set_default_int(s, kSnapshotSlot, 0);
    obs_data_set_default_double(s, kSnapshotDuration, 1.0);
    obs_data_set_default_int(s, kTriggerSnapshotCmd, 0);

    obs_data_set_default_int(s, kStudioEnv, 0);
    obs_data_set_default_int(s, kApplyEnvCmd, 0);
    obs_data_set_default_string(s, kStudioPackPath, "");
    obs_data_set_default_int(s, kStudioPackCmd, 0);

    obs_data_set_default_double(s, kDirectorMicLift, 0.0);
    obs_data_set_default_bool(s, kDirectorBeatBurst, false);
    obs_data_set_default_double(s, kDirectorSceneFade, 0.0);

    obs_data_set_default_int(s, kScreenMode, ld.screen_mode);
    obs_data_set_default_double(s, kScreenIntensity, ld.screen_intensity);
    obs_data_set_default_double(s, kScreenOpacity, ld.screen_opacity);
    obs_data_set_default_double(s, kScreenSpread, ld.screen_spread);
    obs_data_set_default_double(s, kScreenThreshold, ld.screen_threshold);
    obs_data_set_default_double(s, kScreenContrast, ld.screen_contrast);
    obs_data_set_default_double(s, kLightWrap, ld.light_wrap);

    obs_data_set_default_double(s, kFogAmount, ld.fog_amount);
    obs_data_set_default_int(s, kFogColor, ld.fog_color_abgr);
    obs_data_set_default_double(s, kFogHeight, ld.fog_height);
    obs_data_set_default_double(s, kFogSpeed, ld.fog_speed);
    obs_data_set_default_double(s, kFogLight, ld.fog_light);
#define X(name, def) obs_data_set_default_double(s, #name, ld.name);
    PLEXUS_SCENERY_FLOATS(X)
#undef X
#define X(name, def) obs_data_set_default_int(s, #name, ld.name);
    PLEXUS_SCENERY_COLORS(X)
#undef X
    obs_data_set_default_int(s, kWaveMode, ld.wave_mode);

    obs_data_set_default_double(s, kExposure, ld.exposure_ev);
    obs_data_set_default_double(s, kSubjectExp, ld.subject_exposure_ev);
    obs_data_set_default_double(s, kBgExp, ld.background_exposure_ev);
    obs_data_set_default_double(s, kBrightness, ld.brightness);
    obs_data_set_default_double(s, kContrast, ld.contrast);
    obs_data_set_default_double(s, kSaturation, ld.saturation);
    obs_data_set_default_double(s, kVibrance, ld.vibrance);
    obs_data_set_default_int(s, kTintColor, ld.tint_abgr);

    obs_data_set_default_string(s, kRefSource, "");
    obs_data_set_default_string(s, kRefSourceUuid, "");
    obs_data_set_default_double(s, kColorMatch, ld.color_match);

    obs_data_set_default_string(s, kReactiveSource, "");
    obs_data_set_default_string(s, kReactiveSourceUuid, "");
    obs_data_set_default_double(s, kReactiveStrength, ld.reactive_strength);
    obs_data_set_default_bool(s, kReactiveBg, ld.reactive_bg);
    obs_data_set_default_bool(s, kFollowBrightness, ld.follow_brightness);
    obs_data_set_default_double(s, kFollowDarken, ld.follow_darken);
    obs_data_set_default_double(s, kFollowBrighten, ld.follow_brighten);
    obs_data_set_default_bool(s, kFollowBg, ld.follow_bg);
    obs_data_set_default_double(s, kReactiveSmooth, ld.reactive_smoothing);
    obs_data_set_default_string(s, kAudioSource, "");
    obs_data_set_default_string(s, kAudioSourceUuid, "");
    obs_data_set_default_double(s, kAudioGain, ld.audio_gain);
    obs_data_set_default_int(s, kAudioBandMode, ld.audio_band_mode);

    obs_data_set_default_bool(s, kRimEnabled, ld.rim_enabled);
    obs_data_set_default_int(s, kRimStyle, ld.rim_style);
    obs_data_set_default_int(s, kRimFollow, ld.rim_follow_mode);
    obs_data_set_default_double(s, kRimAngle, ld.rim_angle_deg);
    obs_data_set_default_double(s, kRimSize, ld.rim_size);
    obs_data_set_default_double(s, kRimOpacity, ld.rim_opacity);
    obs_data_set_default_double(s, kRimBrightness, ld.rim_brightness);
    obs_data_set_default_double(s, kRimContrast, ld.rim_contrast);
    obs_data_set_default_bool(s, kRimIgnoreBorders, ld.rim_ignore_borders);
    obs_data_set_default_int(s, kRimColor, ld.rim_color_abgr);
    obs_data_set_default_double(s, kRimSourceColor, ld.rim_source_color);
    obs_data_set_default_double(s, kRimSourceSat, ld.rim_source_sat);
    obs_data_set_default_int(s, kRimBlend, ld.rim_blend);

    obs_data_set_default_bool(s, kShadowEnabled, ld.shadow_enabled);
    obs_data_set_default_bool(s, kShadowFollow, ld.shadow_follow);
    obs_data_set_default_double(s, kShadowOpacity, ld.shadow_opacity);
    obs_data_set_default_double(s, kShadowSoftness, ld.shadow_softness);
    obs_data_set_default_double(s, kShadowScale, ld.shadow_scale);
    obs_data_set_default_double(s, kShadowDistance, ld.shadow_distance);
    obs_data_set_default_double(s, kShadowAngle, ld.shadow_angle_deg);
    obs_data_set_default_double(s, kShadowSourceColor, ld.shadow_source_color);
}

void comp_update(void *data, obs_data_t *s)
{
    auto *d = static_cast<CompData *>(data);
    CompSnapshot n;
    n.look = read_look_from_data(s);
    n.perf_profile = static_cast<int>(obs_data_get_int(s, kPerfProfile));
    n.debug_view = static_cast<int>(obs_data_get_int(s, kDebugView));
    n.snapshot_duration = static_cast<float>(std::clamp(obs_data_get_double(s, kSnapshotDuration), 0.0, 5.0));

    n.director_mic_lift = static_cast<float>(std::clamp(obs_data_get_double(s, kDirectorMicLift), 0.0, 1.5));
    n.director_beat_burst = obs_data_get_bool(s, kDirectorBeatBurst);
    n.director_scene_fade = static_cast<float>(std::clamp(obs_data_get_double(s, kDirectorSceneFade), 0.0, 3.0));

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
    const int env_cmd = static_cast<int>(obs_data_get_int(s, kApplyEnvCmd));
    const int pack_cmd = static_cast<int>(obs_data_get_int(s, kStudioPackCmd));
    const char *pack_path_raw = obs_data_get_string(s, kStudioPackPath);
    const std::string pack_path = pack_path_raw ? pack_path_raw : "";

    auto resolve_ref_on_change = [&](const std::string &new_name, std::string &new_uuid,
                                     const std::string &old_name, bool was_init,
                                     const char *uuid_key) {
        if (new_name.empty()) {
            new_uuid.clear();
            obs_data_set_string(s, uuid_key, "");
        } else if (was_init && new_name != old_name) {
            obs_source_t *src = obs_get_source_by_name(new_name.c_str());
            if (src && !obs_source_removed(src)) {
                const char *u = obs_source_get_uuid(src);
                new_uuid = u ? u : "";
            } else {
                new_uuid.clear();
            }
            if (src)
                obs_source_release(src);
            obs_data_set_string(s, uuid_key, new_uuid.c_str());
        }
    };

    bool was_init = false;
    std::string old_ref_name, old_react_name, old_audio_name;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        was_init = d->initialized;
        old_ref_name = d->pending.ref_source_name;
        old_react_name = d->pending.reactive_source_name;
        old_audio_name = d->pending.audio_source_name;
    }

    // Resolve UUIDs cleanly outside d->mutex (never call obs_* while locked!)
    resolve_ref_on_change(n.ref_source_name, n.ref_source_uuid, old_ref_name, was_init, kRefSourceUuid);
    resolve_ref_on_change(n.reactive_source_name, n.reactive_source_uuid, old_react_name, was_init, kReactiveSourceUuid);
    resolve_ref_on_change(n.audio_source_name, n.audio_source_uuid, old_audio_name, was_init, kAudioSourceUuid);

    {
        std::lock_guard<std::mutex> lk(d->mutex);
        const bool keep_morph = d->morph_active && approx_same_look(n.look, d->morph_to);
        d->pending = std::move(n);
        d->morph_active = keep_morph;
        d->initialized = true;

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
    if (env_cmd >= 1 && env_cmd <= kStudioEnvironmentCount) {
        obs_data_set_int(s, kApplyEnvCmd, 0);
        apply_studio_environment(d, env_cmd);
    }
    if (pack_cmd != 0) {
        obs_data_set_int(s, kStudioPackCmd, 0);
        if (pack_cmd == 1 && !pack_path.empty())
            export_studio_pack(d, pack_path.c_str());
        else if (pack_cmd == 2 && !pack_path.empty())
            import_studio_pack(d, pack_path.c_str());
    }
}

void *comp_create(obs_data_t *s, obs_source_t *source)
{
    auto *d = new CompData();
    d->source = source;
    obs_enter_graphics();
    d->comp_fx = load_effect_checked("shaders/compositor.effect");
    d->field_fx = load_effect_checked("shaders/light_field.effect");
    d->scenery_fx = load_effect_checked("shaders/scenery.effect");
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
    {
        std::lock_guard<std::mutex> lk(g_instances_mutex);
        g_instances.push_back(d);
    }
    return d;
}

void comp_destroy(void *data)
{
    auto *d = static_cast<CompData *>(data);
    {
        std::lock_guard<std::mutex> lk(g_instances_mutex);
        auto it = std::find(g_instances.begin(), g_instances.end(), d);
        if (it != g_instances.end())
            g_instances.erase(it);
    }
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

void comp_activate(void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d)
        return;
    std::lock_guard<std::mutex> lk(d->mutex);
    if (d->pending.director_scene_fade > 0.01f) {
        d->scene_fade_duration = d->pending.director_scene_fade;
        d->scene_fade_elapsed = 0.0f;
        d->scene_fade_active = true;
    }
}

void comp_tick(void *data, float seconds)
{
    auto *d = static_cast<CompData *>(data);
    d->last_dt = std::clamp(seconds, 0.0f, 0.1f);
    std::string audio_name, audio_uuid;
    bool beat_burst = false;
    bool should_burst = false;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        audio_name = d->pending.audio_source_name;
        audio_uuid = d->pending.audio_source_uuid;
        beat_burst = d->pending.director_beat_burst;
        if (d->morph_active) {
            d->morph_elapsed += d->last_dt;
            if (d->morph_elapsed >= d->morph_duration) {
                d->pending.look = d->morph_to;
                d->morph_active = false;
            }
        }
        if (d->scene_fade_active) {
            d->scene_fade_elapsed += d->last_dt;
            if (d->scene_fade_elapsed >= d->scene_fade_duration)
                d->scene_fade_active = false;
        }
        if (d->director_burst_cooldown > 0.0f)
            d->director_burst_cooldown = std::max(0.0f, d->director_burst_cooldown - d->last_dt);
    }

    std::string res_uuid, res_name;
    d->audio.update_attachment(audio_name, audio_uuid, &res_uuid, &res_name);
    sync_resolved_source_ref(d, &CompSnapshot::audio_source_name,
                             &CompSnapshot::audio_source_uuid,
                             audio_name, audio_uuid,
                             kAudioSource, res_name,
                             kAudioSourceUuid, res_uuid);
    d->audio.tick_smooth(d->last_dt);

    // Plexus Director: smooth Voice/Midrange envelope (0.06 s attack, 0.35 s release)
    const float mid = d->audio.smooth_mid.load(std::memory_order_relaxed);
    const float prev_v = d->director_voice_env.load(std::memory_order_relaxed);
    const float tau = (mid > prev_v) ? 0.06f : 0.35f;
    const float a = 1.0f - std::exp(-d->last_dt / tau);
    d->director_voice_env.store(prev_v + (mid - prev_v) * a, std::memory_order_relaxed);

    // Plexus Director: Bass Beat -> Atmosphere Burst trigger (with 1.25 s cooldown)
    if (beat_burst) {
        const float b_blk = d->audio.block_beat.load(std::memory_order_relaxed);
        const float b_sm = d->audio.smooth_beat.load(std::memory_order_relaxed);
        if (b_blk > 0.55f || b_sm > 0.45f) {
            std::lock_guard<std::mutex> lk(d->mutex);
            if (d->director_burst_cooldown <= 0.0f) {
                d->director_burst_cooldown = 1.25f;
                should_burst = true;
            }
        }
    }
    if (should_burst && d->source) {
        obs_source_t *parent = obs_filter_get_parent(d->source);
        obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
        if (scene)
            trigger_scene_atmosphere_burst(scene);
    }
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
    for (const char *k : {kFogAmount, "bolt_amount", "beam_amount", "aurora_amount", "glass_amount",
                          "streak_amount"})
        obs_data_set_double(s, k, 0.0);
    obs_data_set_int(s, kWaveMode, 0);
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
    obs_source_t *light = obs_source_create(kSceneLightSourceId, name.c_str(), nullptr, nullptr);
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
        obs_source_t *l = obs_source_create(kSceneLightSourceId, (base + suffix).c_str(), ld, nullptr);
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
    obs_source_t *atmo = obs_source_create(kAtmosphereSourceId, name.c_str(), nullptr, nullptr);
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
    return recall_snapshot_slot(d, slot);
}

bool apply_env_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const int env_id = static_cast<int>(obs_data_get_int(s, kStudioEnv));
    obs_data_release(s);
    return apply_studio_environment(d, env_id);
}

bool export_pack_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const char *p = obs_data_get_string(s, kStudioPackPath);
    const std::string path = p ? p : "";
    obs_data_release(s);
    if (!path.empty())
        export_studio_pack(d, path.c_str());
    return false;
}

bool import_pack_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<CompData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const char *p = obs_data_get_string(s, kStudioPackPath);
    const std::string path = p ? p : "";
    obs_data_release(s);
    return !path.empty() && import_studio_pack(d, path.c_str());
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
    if (d && d->source)
        refresh_renamed_source_names_in_settings(d->source);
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
    obs_property_t *ev_list = obs_properties_add_list(sc, kStudioEnv, "Studio Environment",
                                                      OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(ev_list, "-- Select Environment --", 0);
    for (int i = 1; i <= kStudioEnvironmentCount; ++i)
        obs_property_list_add_int(ev_list, studio_environment_name(i), i);
    obs_properties_add_button2(sc, "btn_apply_env", "Apply Studio Environment to Scene",
                               apply_env_clicked, data);
    obs_properties_add_group(p, "grp_scene", "Scene Setup & Subject", OBS_GROUP_NORMAL, sc);

    obs_properties_t *dir = obs_properties_create();
    obs_property_t *ml = obs_properties_add_float_slider(dir, kDirectorMicLift,
                                                         "Mic Voice Key Lift", 0.0, 1.5, 0.05);
    obs_property_float_set_suffix(ml, " EV");
    obs_properties_add_bool(dir, kDirectorBeatBurst, "Bass Beat Triggers Atmosphere Burst");
    obs_property_t *sf = obs_properties_add_float_slider(dir, kDirectorSceneFade,
                                                         "Scene Activation Fade-In", 0.0, 3.0, 0.05);
    obs_property_float_set_suffix(sf, " s");
    obs_properties_add_group(p, "grp_director", "Plexus Director (Live Automation)", OBS_GROUP_NORMAL, dir);

    obs_properties_t *pk = obs_properties_create();
    obs_properties_add_path(pk, kStudioPackPath, "Pack File", OBS_PATH_FILE_SAVE,
                            "Plexus Glow Studio Pack (*.plexusglow.json *.json)", nullptr);
    obs_properties_add_button2(pk, "btn_pack_export", "Export Studio Pack", export_pack_clicked, data);
    obs_properties_add_button2(pk, "btn_pack_import", "Import Studio Pack", import_pack_clicked, data);
    obs_properties_add_group(p, "grp_pack", "Studio Pack (.plexusglow.json)", OBS_GROUP_NORMAL, pk);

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

    obs_properties_t *fg = obs_properties_create();
    obs_properties_add_float_slider(fg, kFogAmount, "Amount", 0.0, 1.0, 0.01);
    obs_properties_add_color(fg, kFogColor, "Color");
    obs_properties_add_float_slider(fg, kFogHeight, "Height", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(fg, kFogSpeed, "Drift Speed", 0.0, 4.0, 0.05);
    obs_properties_add_float_slider(fg, kFogLight, "Light Shining Through", 0.0, 2.0, 0.02);
    obs_properties_add_group(p, "grp_fog", "Drifting Fog", OBS_GROUP_NORMAL, fg);

    obs_properties_t *sy = obs_properties_create();
    obs_property_t *bolt = obs_properties_add_float_slider(sy, "bolt_amount", "Lightning Bolts", 0.0, 1.0, 0.01);
    obs_property_set_long_description(
        bolt, "Bolts strike in time with your Scene Light when it uses the Lightning behavior. "
              "Never more than 3 flashes per second.");
    obs_properties_add_float_slider(sy, "bolt_frequency", "Bolt Frequency", 0.05, 1.0, 0.01);
    obs_properties_add_color(sy, "bolt_color", "Bolt Color");
    obs_properties_add_float_slider(sy, "beam_amount", "Stage Beams", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sy, "beam_count", "Beam Count", 1.0, 8.0, 1.0);
    obs_properties_add_float_slider(sy, "beam_width", "Beam Width", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sy, "beam_speed", "Beam Movement Speed", 0.0, 3.0, 0.05);
    obs_properties_add_color(sy, "beam_color_a", "Beam Color 1");
    obs_properties_add_color(sy, "beam_color_b", "Beam Color 2");
    obs_properties_add_float_slider(sy, "aurora_amount", "Northern Lights", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sy, "aurora_height", "Northern Lights Reach", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(sy, "aurora_speed", "Northern Lights Speed", 0.0, 4.0, 0.05);
    obs_properties_add_color(sy, "aurora_color_low", "Northern Lights Lower Color");
    obs_properties_add_color(sy, "aurora_color_high", "Northern Lights Upper Color");
    obs_properties_add_group(p, "grp_scenery", "Scenery Behind You", OBS_GROUP_NORMAL, sy);

    obs_properties_t *gl = obs_properties_create();
    obs_properties_add_float_slider(gl, "glass_amount", "Rain on Glass", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(gl, "glass_front", "Rain on Glass in Front of You", 0.0, 1.0, 0.01);
    obs_property_t *wm = obs_properties_add_list(gl, kWaveMode, "Moving Air / Water",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(wm, "Off", 0);
    obs_property_list_add_int(wm, "Heat Shimmer", 1);
    obs_property_list_add_int(wm, "Underwater Ripple", 2);
    obs_properties_add_float_slider(gl, "wave_amount", "Shimmer / Ripple Strength", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(gl, "streak_amount", "Lens Streaks", 0.0, 1.0, 0.01);
    obs_properties_add_color(gl, "streak_color", "Streak Color");
    obs_properties_add_group(p, "grp_lens", "Glass & Lens", OBS_GROUP_NORMAL, gl);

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
    info.activate = comp_activate;
    info.video_tick = comp_tick;
    info.video_render = comp_render;
    info.video_get_color_space = comp_get_color_space;
    info.get_defaults = comp_defaults;
    info.get_properties = comp_properties;
    obs_register_source(&info);

    if (!g_proc_registered) {
        if (proc_handler_t *ph = obs_get_proc_handler()) {
            proc_handler_add(ph,
                             "void plexus_glow_trigger(string target, string action, out bool success)",
                             plexus_glow_trigger_proc, nullptr);
            g_proc_registered = true;
        }
    }
}
