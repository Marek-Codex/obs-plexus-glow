#include "StudioEnvironment.hpp"

#include "AtmosphereSource.hpp"

#include <graphics/matrix4.h>
#include <util/base.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace plexus::glow::comp {
namespace {

constexpr const char *kPackSchema = "plexus_glow_pack_v1";
constexpr const char *kPluginVersion = "1.2.0";

obs_sceneitem_t *find_scene_item_by_name(obs_scene_t *scene, const std::string &name,
                                         const char *expected_id)
{
    if (!scene)
        return nullptr;
    struct Ctx {
        const std::string *target_name;
        const char *expected_id;
        obs_sceneitem_t *found = nullptr;
    } ctx{&name, expected_id, nullptr};

    obs_scene_enum_items(
        scene,
        [](obs_scene_t *, obs_sceneitem_t *it, void *param) {
            auto *c = static_cast<Ctx *>(param);
            obs_source_t *src = obs_sceneitem_get_source(it);
            if (!src)
                return true;
            const char *id = obs_source_get_unversioned_id(src);
            const char *nm = obs_source_get_name(src);
            if (id && nm && std::strcmp(id, c->expected_id) == 0 && *c->target_name == nm) {
                obs_sceneitem_addref(it);
                c->found = it;
                return false;
            }
            return true;
        },
        &ctx);
    return ctx.found;
}

obs_sceneitem_t *upsert_scene_source(obs_scene_t *scene, const std::string &name,
                                     const char *source_id, obs_data_t *settings,
                                     float norm_x, float norm_y, float scale_x, float scale_y,
                                     float rot_deg, uint32_t alignment, bool visible,
                                     bool replace_settings = false)
{
    if (!scene)
        return nullptr;
    obs_source_t *parent = obs_scene_get_source(scene);
    const float cw = static_cast<float>(std::max(1u, parent ? obs_source_get_width(parent) : 1920u));
    const float ch = static_cast<float>(std::max(1u, parent ? obs_source_get_height(parent) : 1080u));

    obs_sceneitem_t *it = find_scene_item_by_name(scene, name, source_id);
    if (it) {
        obs_source_t *src = obs_sceneitem_get_source(it);
        // Environments start clean, or leftovers of the previous one would bleed into the next
        if (src && settings && replace_settings)
            obs_source_reset_settings(src, settings);
        else if (src && settings)
            obs_source_update(src, settings);
    } else {
        obs_source_t *src = obs_source_create(source_id, name.c_str(), settings, nullptr);
        if (!src)
            return nullptr;
        it = obs_scene_add(scene, src);
        obs_source_release(src);
        if (!it)
            return nullptr;
        obs_sceneitem_addref(it);
    }

    obs_transform_info ti{};
    ti.alignment = alignment;
    ti.pos.x = cw * norm_x;
    ti.pos.y = ch * norm_y;
    ti.scale.x = scale_x;
    ti.scale.y = scale_y;
    ti.rot = rot_deg;
    obs_sceneitem_set_info2(it, &ti);
    obs_sceneitem_set_visible(it, visible);
    return it;
}

void apply_comp_look(CompData *d, const CompLookState &look)
{
    if (!d)
        return;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        d->pending.look = look;
        d->morph_active = false;
    }
    if (d->source) {
        obs_data_t *s = obs_source_get_settings(d->source);
        write_look_to_data(s, look);
        obs_data_release(s);
    }
}

void collect_pack_items(obs_scene_t *scene, const char *expected_id,
                        float cw, float ch, obs_data_array_t *out_arr)
{
    struct Ctx {
        const char *expected_id;
        float cw, ch;
        obs_data_array_t *arr;
    } ctx{expected_id, cw, ch, out_arr};

    obs_scene_enum_items(
        scene,
        [](obs_scene_t *, obs_sceneitem_t *it, void *param) {
            auto *c = static_cast<Ctx *>(param);
            obs_source_t *src = obs_sceneitem_get_source(it);
            if (!src)
                return true;
            const char *id = obs_source_get_unversioned_id(src);
            if (!id || std::strcmp(id, c->expected_id) != 0)
                return true;

            obs_transform_info ti{};
            obs_sceneitem_get_info2(it, &ti);

            obs_data_t *entry = obs_data_create();
            const char *nm = obs_source_get_name(src);
            obs_data_set_string(entry, "name", nm ? nm : "");
            obs_data_set_bool(entry, "visible", obs_sceneitem_visible(it));
            obs_data_set_double(entry, "norm_x", ti.pos.x / std::max(1.0f, c->cw));
            obs_data_set_double(entry, "norm_y", ti.pos.y / std::max(1.0f, c->ch));
            obs_data_set_double(entry, "norm_scale_x", ti.scale.x / std::max(1.0f, c->ch / 512.0f));
            obs_data_set_double(entry, "norm_scale_y", ti.scale.y / std::max(1.0f, c->ch / 512.0f));
            obs_data_set_double(entry, "rot", ti.rot);
            obs_data_set_int(entry, "alignment", ti.alignment);

            obs_data_t *src_s = obs_source_get_settings(src);
            obs_data_t *cloned = obs_data_create();
            obs_data_apply(cloned, src_s);
            obs_data_release(src_s);
            obs_data_set_obj(entry, "settings", cloned);
            obs_data_release(cloned);

            obs_data_array_push_back(c->arr, entry);
            obs_data_release(entry);
            return true;
        },
        &ctx);
}

void import_pack_items(obs_scene_t *scene, const char *expected_id,
                       float cw, float ch, obs_data_array_t *arr)
{
    if (!scene || !arr)
        return;
    const size_t n = obs_data_array_count(arr);
    const float ref_scale = std::max(0.25f, ch / 512.0f);
    for (size_t i = 0; i < n; ++i) {
        obs_data_t *entry = obs_data_array_item(arr, i);
        if (!entry)
            continue;
        const char *nm = obs_data_get_string(entry, "name");
        const std::string name = (nm && *nm) ? nm : "Plexus Item";
        const bool vis = obs_data_has_user_value(entry, "visible")
                             ? obs_data_get_bool(entry, "visible")
                             : true;
        const float nx = static_cast<float>(obs_data_get_double(entry, "norm_x"));
        const float ny = static_cast<float>(obs_data_get_double(entry, "norm_y"));
        const float nsx = static_cast<float>(obs_data_has_user_value(entry, "norm_scale_x")
                                                 ? obs_data_get_double(entry, "norm_scale_x")
                                                 : 1.0);
        const float nsy = static_cast<float>(obs_data_has_user_value(entry, "norm_scale_y")
                                                 ? obs_data_get_double(entry, "norm_scale_y")
                                                 : 1.0);
        const float rot = static_cast<float>(obs_data_get_double(entry, "rot"));
        const uint32_t align = obs_data_has_user_value(entry, "alignment")
                                   ? static_cast<uint32_t>(obs_data_get_int(entry, "alignment"))
                                   : OBS_ALIGN_CENTER;

        obs_data_t *settings = obs_data_get_obj(entry, "settings");
        obs_sceneitem_t *it = upsert_scene_source(
            scene, name, expected_id, settings,
            nx, ny, nsx * ref_scale, nsy * ref_scale, rot, align, vis);
        if (it)
            obs_sceneitem_release(it);
        if (settings)
            obs_data_release(settings);
        obs_data_release(entry);
    }
    (void)cw;
}

} // namespace

const char *studio_environment_name(int env_id)
{
    static constexpr const char *kNames[kStudioEnvironmentCount] = {
        "Thunderstorm",
        "Campfire",
        "Underwater",
        "Haunted",
        "Outer Space",
        "Cyberpunk Alley",
        "Winter Cabin",
        "Concert Stage",
    };
    if (env_id < 1 || env_id > kStudioEnvironmentCount)
        return "";
    return kNames[env_id - 1];
}

bool apply_studio_environment(CompData *d, int env_id)
{
    if (!d || env_id < 1 || env_id > kStudioEnvironmentCount)
        return false;

    CompLookState look;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        look = current_effective_look_locked(d);
    }

    // Reset environment-driven look channels cleanly while keeping user's master_intensity
    const float keep_master = look.master_intensity;
    look = CompLookState{};
    look.master_intensity = keep_master;

    obs_data_t *lt = obs_data_create();
    obs_data_t *at = obs_data_create();
    float l_nx = 0.50f, l_ny = 0.30f, l_sc = 0.85f, l_rot = 0.0f;

    switch (env_id) {
    case 1: // Thunderstorm
        look.exposure_ev = -0.35f;
        look.background_exposure_ev = -0.45f;
        look.saturation = -0.18f;
        look.tint_abgr = argb_to_obs_abgr(0xFFB8D4FF);
        look.screen_mode = GLOW_SCREEN_DIFFUSION;
        look.screen_opacity = 0.45f;
        look.screen_intensity = 0.42f;
        look.light_wrap = 0.30f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_TWO_SOFT;
        look.rim_color_abgr = argb_to_obs_abgr(0xFF9AC8FF);
        look.rim_opacity = 0.85f;
        look.rim_brightness = 2.0f;
        look.shadow_enabled = true;
        look.shadow_opacity = 0.55f;

        look.fog_amount = 0.45f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFF9DB4D0);
        look.fog_height = 0.75f;
        look.fog_speed = 1.60f;
        look.fog_light = 0.80f;
        look.bolt_amount = 0.80f;
        look.bolt_frequency = 0.45f;

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_DIRECTIONAL);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 8500.0);
        obs_data_set_double(lt, "brightness_ev", 1.10);
        obs_data_set_double(lt, "darkness", 1.8);
        obs_data_set_double(lt, "rays_amount", 0.45);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_LIGHTNING);
        obs_data_set_double(lt, "behavior_speed", 1.15);
        obs_data_set_double(lt, "behavior_amount", 0.90);
        l_nx = 0.55f; l_ny = 0.16f; l_sc = 1.0f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_RAIN);
        obs_data_set_int(at, "density", 220);
        obs_data_set_double(at, "opacity", 0.82);
        obs_data_set_double(at, "rain_length", 44.0);
        obs_data_set_double(at, "rain_sheen", 0.72);
        obs_data_set_double(at, "rain_splashes", 0.85);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFD6E9FF));
        break;

    case 2: // Campfire
        look.exposure_ev = -0.20f;
        look.background_exposure_ev = -0.65f;
        look.contrast = 0.18f;
        look.vibrance = 0.25f;
        look.tint_abgr = argb_to_obs_abgr(0xFFFFD8B0);
        look.screen_mode = GLOW_SCREEN_GLOW;
        look.screen_opacity = 0.42f;
        look.screen_intensity = 0.29f;
        look.light_wrap = 0.38f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_ONE_SOFT;
        look.rim_angle_deg = 165.0f;
        look.rim_color_abgr = argb_to_obs_abgr(0xFFFF8830);
        look.rim_opacity = 0.92f;
        look.rim_brightness = 2.4f;
        look.shadow_enabled = true;
        look.shadow_opacity = 0.65f;

        look.fog_amount = 0.38f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFFC8A080);
        look.fog_height = 0.45f;
        look.fog_speed = 0.70f;
        look.fog_light = 0.90f;
        look.wave_mode = 1; // hot air
        look.wave_amount = 0.45f;

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_SPOTLIGHT);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 2400.0);
        obs_data_set_double(lt, "brightness_ev", 1.30);
        obs_data_set_double(lt, "darkness", 2.2);
        obs_data_set_double(lt, "softness", 0.65);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_CANDLE);
        obs_data_set_double(lt, "behavior_speed", 1.25);
        obs_data_set_double(lt, "behavior_amount", 0.72);
        l_nx = 0.50f; l_ny = 0.82f; l_sc = 0.80f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_EMBERS);
        obs_data_set_int(at, "density", 140);
        obs_data_set_double(at, "emission", 0.95);
        obs_data_set_bool(at, "cool_to_ash", true);
        obs_data_set_double(at, "cast_light", 1.10);
        obs_data_set_double(at, "light_range", 180.0);
        obs_data_set_double(at, "rise_speed", 110.0);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFFF9028));
        break;

    case 3: // Underwater
        look.exposure_ev = -0.10f;
        look.background_exposure_ev = -0.25f;
        look.tint_abgr = argb_to_obs_abgr(0xFF9EE8FF);
        look.screen_mode = GLOW_SCREEN_DIFFUSION;
        look.screen_opacity = 0.55f;
        look.screen_intensity = 0.50f;
        look.screen_spread = 3.2f;
        look.light_wrap = 0.45f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_HALO_360;
        look.rim_color_abgr = argb_to_obs_abgr(0xFF4ED6FF);
        look.rim_opacity = 0.55f;
        look.rim_size = 0.40f;
        look.rim_brightness = 1.4f;

        look.fog_amount = 0.55f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFF3C9EB8);
        look.fog_height = 1.00f;
        look.fog_speed = 0.50f;
        look.fog_light = 1.00f;
        look.wave_mode = 2;
        look.wave_amount = 0.60f;

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_CAUSTICS);
        obs_data_set_int(lt, "color_mode", 0);
        obs_data_set_int(lt, "color", argb_to_obs_abgr(0xFF66E2FF));
        obs_data_set_double(lt, "brightness_ev", 0.95);
        obs_data_set_double(lt, "gobo_amount", 0.82);
        obs_data_set_double(lt, "caustic_speed", 0.75);
        obs_data_set_double(lt, "rays_amount", 0.50);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_AQUARIUM);
        obs_data_set_double(lt, "behavior_speed", 0.85);
        obs_data_set_double(lt, "behavior_amount", 0.55);
        l_nx = 0.50f; l_ny = 0.12f; l_sc = 1.15f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_BOKEH);
        obs_data_set_int(at, "shape", GLOW_SHAPE_AIR_BUBBLE);
        obs_data_set_int(at, "density", 70);
        obs_data_set_double(at, "size", 10.5);
        obs_data_set_double(at, "opacity", 0.80);
        obs_data_set_int(at, "motion_style", GLOW_MOTION_RISE);
        obs_data_set_double(at, "rise_speed", 55.0);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFB5F4FF));
        break;

    case 4: // Haunted
        look.exposure_ev = -0.45f;
        look.background_exposure_ev = -0.55f;
        look.saturation = -0.55f;
        look.contrast = 0.30f;
        look.tint_abgr = argb_to_obs_abgr(0xFFC2D4C8);
        look.screen_mode = GLOW_SCREEN_SOFT_LIGHT;
        look.screen_opacity = 0.50f;
        look.screen_intensity = 0.55f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_ONE_SHARP;
        look.rim_angle_deg = -65.0f;
        look.rim_color_abgr = argb_to_obs_abgr(0xFF9ACFA8);
        look.rim_opacity = 0.72f;
        look.rim_brightness = 1.7f;
        look.shadow_enabled = true;
        look.shadow_opacity = 0.80f;
        look.shadow_softness = 0.55f;

        look.fog_amount = 0.80f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFF9DB5A4);
        look.fog_height = 0.55f;
        look.fog_speed = 0.60f;
        look.fog_light = 1.00f;
        look.glass_amount = 0.45f; // wet window behind you

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_BLINDS);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 4300.0);
        obs_data_set_double(lt, "kelvin_tint", -0.55);
        obs_data_set_double(lt, "brightness_ev", 0.90);
        obs_data_set_double(lt, "darkness", 2.6);
        obs_data_set_double(lt, "slat_count", 7.0);
        obs_data_set_double(lt, "slat_open", 0.38);
        obs_data_set_double(lt, "rays_amount", 0.48);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_FAULTY_NEON);
        obs_data_set_double(lt, "behavior_speed", 1.10);
        obs_data_set_double(lt, "behavior_amount", 0.75);
        l_nx = 0.25f; l_ny = 0.22f; l_sc = 0.95f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_DUST);
        obs_data_set_int(at, "density", 160);
        obs_data_set_double(at, "size", 4.5);
        obs_data_set_double(at, "opacity", 0.65);
        obs_data_set_double(at, "turbulence", 1.4);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFB8C4BC));
        break;

    case 5: // Outer Space
        look.exposure_ev = -0.25f;
        look.background_exposure_ev = -0.70f;
        look.contrast = 0.22f;
        look.tint_abgr = argb_to_obs_abgr(0xFFBFC8FF);
        look.screen_mode = GLOW_SCREEN_GLOW;
        look.screen_opacity = 0.50f;
        look.screen_intensity = 0.34f;
        look.light_wrap = 0.35f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_HALO_360;
        look.rim_color_abgr = argb_to_obs_abgr(0xFF7B6CFF);
        look.rim_opacity = 0.88f;
        look.rim_brightness = 2.2f;

        look.fog_amount = 0.50f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFF8A6CE0);
        look.fog_height = 0.90f;
        look.fog_speed = 0.40f;
        look.fog_light = 0.80f;
        look.aurora_amount = 0.80f;
        look.aurora_height = 0.25f;
        look.aurora_color_low = argb_to_obs_abgr(0xFF30C8E8);
        look.aurora_color_high = argb_to_obs_abgr(0xFFB040FF);
        look.streak_amount = 0.25f;

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_SPOTLIGHT);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 7800.0);
        obs_data_set_double(lt, "brightness_ev", 0.95);
        obs_data_set_double(lt, "darkness", 2.4);
        obs_data_set_double(lt, "softness", 0.72);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_BREATHING);
        obs_data_set_double(lt, "behavior_speed", 0.45);
        obs_data_set_double(lt, "behavior_amount", 0.55);
        l_nx = 0.68f; l_ny = 0.25f; l_sc = 0.95f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_STARS);
        obs_data_set_int(at, "shape", GLOW_SHAPE_GLOW_ORB); // points of light, not cartoon stars
        obs_data_set_int(at, "density", 130);
        obs_data_set_double(at, "size", 3.2);
        obs_data_set_int(at, "depth_placement", GLOW_DEPTH_BEHIND); // Behind Subject
        obs_data_set_bool(at, "blink_enabled", true);
        obs_data_set_double(at, "blink_rhythm", 1.35);
        obs_data_set_double(at, "emission", 1.0);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFE0E8FF));
        break;

    case 6: // Cyberpunk Alley
        look.exposure_ev = -0.15f;
        look.background_exposure_ev = -0.35f;
        look.contrast = 0.25f;
        look.vibrance = 0.42f;
        look.screen_mode = GLOW_SCREEN_GLOW;
        look.screen_opacity = 0.62f;
        look.screen_intensity = 0.36f;
        look.screen_threshold = 0.58f;
        look.light_wrap = 0.42f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_TWO_SHARP;
        look.rim_color_abgr = argb_to_obs_abgr(0xFFFF2EA8);
        look.rim_opacity = 0.80f;
        look.rim_size = 0.38f;
        look.rim_brightness = 1.9f;
        look.rim_source_color = 0.25f;
        look.shadow_enabled = true;
        look.shadow_opacity = 0.55f;

        look.fog_amount = 0.60f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFFC060D8);
        look.fog_height = 0.60f;
        look.fog_speed = 1.00f;
        look.fog_light = 1.00f;
        look.streak_amount = 0.40f;
        look.streak_color = argb_to_obs_abgr(0xFF60B0FF);

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_CYBER_GRID);
        obs_data_set_int(lt, "color_mode", 0);
        obs_data_set_int(lt, "color", argb_to_obs_abgr(0xFF3CA0FF));
        obs_data_set_int(lt, "edge_color", argb_to_obs_abgr(0xFFFF2EA8));
        obs_data_set_double(lt, "brightness_ev", 1.25);
        obs_data_set_double(lt, "gobo_amount", 0.85);
        obs_data_set_double(lt, "rays_amount", 0.40);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_FAULTY_NEON);
        obs_data_set_double(lt, "behavior_speed", 0.95);
        obs_data_set_double(lt, "behavior_amount", 0.50);
        l_nx = 0.50f; l_ny = 0.30f; l_sc = 1.05f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_RAIN);
        obs_data_set_int(at, "density", 180);
        obs_data_set_double(at, "emission", 0.85);
        obs_data_set_double(at, "rain_sheen", 0.80);
        obs_data_set_double(at, "rain_splashes", 0.90);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFF7CE8FF));
        break;

    case 7: // Winter Cabin
        look.exposure_ev = 0.05f;
        look.background_exposure_ev = -0.30f;
        look.vibrance = 0.15f;
        look.tint_abgr = argb_to_obs_abgr(0xFFFFE6C8);
        look.screen_mode = GLOW_SCREEN_DIFFUSION;
        look.screen_opacity = 0.38f;
        look.screen_intensity = 0.40f;
        look.light_wrap = 0.35f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_ONE_SOFT;
        look.rim_angle_deg = -40.0f;
        look.rim_color_abgr = argb_to_obs_abgr(0xFFFFC178);
        look.rim_opacity = 0.80f;
        look.rim_brightness = 1.8f;

        look.fog_amount = 0.22f;
        look.fog_color_abgr = argb_to_obs_abgr(0xFFE0D0C0);
        look.fog_height = 0.70f;
        look.fog_speed = 0.40f;
        look.fog_light = 0.80f;

        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_BLINDS);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 3200.0);
        obs_data_set_double(lt, "brightness_ev", 0.90);
        obs_data_set_double(lt, "slat_count", 4.0);
        obs_data_set_double(lt, "slat_open", 0.65);
        obs_data_set_double(lt, "rays_amount", 0.32);
        obs_data_set_int(lt, "behavior_mode", GLOW_BEHAVIOR_CANDLE);
        obs_data_set_double(lt, "behavior_speed", 0.65);
        obs_data_set_double(lt, "behavior_amount", 0.35);
        l_nx = 0.30f; l_ny = 0.28f; l_sc = 0.90f;

        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_SNOW);
        obs_data_set_double(at, "size", 6.0);
        obs_data_set_int(at, "density", 150);
        obs_data_set_int(at, "depth_placement", GLOW_DEPTH_BEHIND); // Behind Subject (outside window)
        obs_data_set_double(at, "opacity", 0.85);
        obs_data_set_double(at, "fall_speed", 65.0);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFEEF6FF));
        break;

    case 8: // Concert Stage
        look.exposure_ev = -0.15f;
        look.background_exposure_ev = -1.00f; // dark house, so the beams carry the picture
        look.contrast = 0.18f;
        look.vibrance = 0.25f;
        look.screen_mode = GLOW_SCREEN_GLOW;
        look.screen_opacity = 0.50f;
        look.screen_intensity = 0.30f;
        look.light_wrap = 0.40f;
        look.rim_enabled = true;
        look.rim_style = GLOW_RIM_TWO_SOFT;
        look.rim_color_abgr = argb_to_obs_abgr(0xFFFF6AC8);
        look.rim_opacity = 0.35f; // the beams do most of the edge light
        look.rim_size = 0.35f;
        look.rim_brightness = 1.2f;

        look.fog_amount = 0.42f; // stage haze
        look.fog_color_abgr = argb_to_obs_abgr(0xFF9A8CC8);
        look.fog_height = 0.55f;
        look.fog_speed = 0.80f;
        look.fog_light = 0.50f;

        look.beam_amount = 0.90f;
        look.beam_count = 6.0f;
        look.beam_width = 0.30f;
        look.beam_speed = 0.80f;
        look.beam_color_a = argb_to_obs_abgr(0xFFFF3C9A);
        look.beam_color_b = argb_to_obs_abgr(0xFF2E9AFF);
        look.streak_amount = 0.25f;
        look.streak_color = argb_to_obs_abgr(0xFF8CC0FF);

        // Follow spot on you: steady, slightly warm, so faces stay natural between the colored beams
        obs_data_set_int(lt, "light_mode", GLOW_LIGHT_SPOTLIGHT);
        obs_data_set_int(lt, "color_mode", 1);
        obs_data_set_double(lt, "kelvin_temp", 5200.0);
        obs_data_set_double(lt, "brightness_ev", 0.50);
        obs_data_set_double(lt, "darkness", 1.0);
        obs_data_set_double(lt, "softness", 0.75);
        l_nx = 0.50f; l_ny = 0.45f; l_sc = 0.95f;

        // Dust drifting through the beams
        obs_data_set_int(at, "atmo_mode", GLOW_ATMO_DUST);
        obs_data_set_int(at, "density", 110);
        obs_data_set_double(at, "size", 2.2);
        obs_data_set_double(at, "opacity", 0.38);
        obs_data_set_int(at, "color", argb_to_obs_abgr(0xFFE6DCFF));
        break;

    default:
        obs_data_release(lt);
        obs_data_release(at);
        return false;
    }

    // Particle type first (shape, motion, colour, ...), then this environment's own choices on top
    {
        obs_data_t *full = obs_data_create();
        apply_atmosphere_mode_settings(static_cast<int>(obs_data_get_int(at, "atmo_mode")), full);
        obs_data_apply(full, at);
        obs_data_release(at);
        at = full;
    }

    apply_comp_look(d, look);

    obs_source_t *parent = d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (scene) {
        const char *pnm = obs_source_get_name(parent);
        const std::string base = (pnm && *pnm) ? pnm : "Scene";
        const float ch = static_cast<float>(std::max(1u, obs_source_get_height(parent)));
        const float base_scale = std::max(0.45f, ch * 0.85f / 512.0f) * l_sc;

        obs_sceneitem_t *lt_it = upsert_scene_source(
            scene, base + " [Env Light]", kSceneLightSourceId, lt,
            l_nx, l_ny, base_scale, base_scale, l_rot, OBS_ALIGN_CENTER, true, true);
        if (lt_it)
            obs_sceneitem_release(lt_it);

        obs_sceneitem_t *at_it = upsert_scene_source(
            scene, base + " [Env Atmosphere]", kAtmosphereSourceId, at,
            0.0f, 0.0f, 1.0f, 1.0f, 0.0f, OBS_ALIGN_TOP | OBS_ALIGN_LEFT, true, true);
        if (at_it)
            obs_sceneitem_release(at_it);
    }

    obs_data_release(lt);
    obs_data_release(at);
    return true;
}

bool export_studio_pack(CompData *d, const char *path)
{
    if (!d || !path || !*path)
        return false;

    obs_data_t *root = obs_data_create();
    obs_data_set_string(root, "schema", kPackSchema);
    obs_data_set_string(root, "plugin_version", kPluginVersion);

    obs_data_t *comp = obs_data_create();
    obs_data_array_t *snaps = obs_data_array_create();
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        write_look_to_data(comp, current_effective_look_locked(d));
        obs_data_set_int(comp, kPerfProfile, d->pending.perf_profile);
        obs_data_set_double(comp, kSnapshotDuration, d->pending.snapshot_duration);
        obs_data_set_double(comp, kDirectorMicLift, d->pending.director_mic_lift);
        obs_data_set_bool(comp, kDirectorBeatBurst, d->pending.director_beat_burst);
        obs_data_set_double(comp, kDirectorSceneFade, d->pending.director_scene_fade);

        for (int i = 0; i < 4; ++i) {
            obs_data_t *slot = obs_data_create();
            obs_data_set_bool(slot, "populated", d->has_snapshot[i]);
            if (d->has_snapshot[i]) {
                obs_data_t *sl = obs_data_create();
                write_look_to_data(sl, d->saved_snapshots[i]);
                obs_data_set_obj(slot, "look", sl);
                obs_data_release(sl);
            }
            obs_data_array_push_back(snaps, slot);
            obs_data_release(slot);
        }
    }
    obs_data_set_obj(root, "compositor", comp);
    obs_data_release(comp);
    obs_data_set_array(root, "snapshots", snaps);
    obs_data_array_release(snaps);

    obs_source_t *parent = d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (scene) {
        const float cw = static_cast<float>(std::max(1u, obs_source_get_width(parent)));
        const float ch = static_cast<float>(std::max(1u, obs_source_get_height(parent)));
        obs_data_array_t *lights = obs_data_array_create();
        obs_data_array_t *atmos = obs_data_array_create();
        collect_pack_items(scene, kSceneLightSourceId, cw, ch, lights);
        collect_pack_items(scene, kAtmosphereSourceId, cw, ch, atmos);
        obs_data_set_array(root, "lights", lights);
        obs_data_set_array(root, "atmospheres", atmos);
        obs_data_array_release(lights);
        obs_data_array_release(atmos);
    }

    const bool ok = obs_data_save_json_pretty_safe(root, path, "tmp", "bak");
    obs_data_release(root);
    return ok;
}

bool import_studio_pack(CompData *d, const char *path)
{
    if (!d || !path || !*path)
        return false;

    obs_data_t *root = obs_data_create_from_json_file_safe(path, "bak");
    if (!root)
        return false;
    const char *schema = obs_data_get_string(root, "schema");
    if (!schema || std::strncmp(schema, kPackSchema, std::strlen(kPackSchema)) != 0) {
        blog(LOG_WARNING, "[obs-plexus-glow] Invalid studio pack schema: %s",
             schema ? schema : "(none)");
        obs_data_release(root);
        return false;
    }

    obs_data_t *comp = obs_data_get_obj(root, "compositor");
    if (comp) {
        CompLookState look = read_look_from_data(comp);
        const int perf = static_cast<int>(obs_data_has_user_value(comp, kPerfProfile)
                                              ? obs_data_get_int(comp, kPerfProfile)
                                              : 1);
        const float sdur = static_cast<float>(std::clamp(
            obs_data_has_user_value(comp, kSnapshotDuration)
                ? obs_data_get_double(comp, kSnapshotDuration)
                : 1.0,
            0.0, 5.0));
        const float mic_lift = static_cast<float>(std::clamp(
            obs_data_get_double(comp, kDirectorMicLift), 0.0, 1.5));
        const bool beat_burst = obs_data_get_bool(comp, kDirectorBeatBurst);
        const float scene_fade = static_cast<float>(std::clamp(
            obs_data_get_double(comp, kDirectorSceneFade), 0.0, 3.0));

        {
            std::lock_guard<std::mutex> lk(d->mutex);
            d->pending.look = look;
            d->pending.perf_profile = perf;
            d->pending.snapshot_duration = sdur;
            d->pending.director_mic_lift = mic_lift;
            d->pending.director_beat_burst = beat_burst;
            d->pending.director_scene_fade = scene_fade;
            d->morph_active = false;
        }
        if (d->source) {
            obs_data_t *s = obs_source_get_settings(d->source);
            write_look_to_data(s, look);
            obs_data_set_int(s, kPerfProfile, perf);
            obs_data_set_double(s, kSnapshotDuration, sdur);
            obs_data_set_double(s, kDirectorMicLift, mic_lift);
            obs_data_set_bool(s, kDirectorBeatBurst, beat_burst);
            obs_data_set_double(s, kDirectorSceneFade, scene_fade);
            obs_data_release(s);
        }
        obs_data_release(comp);
    }

    obs_data_array_t *snaps = obs_data_get_array(root, "snapshots");
    if (snaps) {
        obs_data_t *s = d->source ? obs_source_get_settings(d->source) : nullptr;
        const size_t n = std::min<size_t>(4, obs_data_array_count(snaps));
        for (size_t i = 0; i < n; ++i) {
            obs_data_t *slot = obs_data_array_item(snaps, i);
            if (!slot)
                continue;
            const bool pop = obs_data_get_bool(slot, "populated");
            obs_data_t *sl = pop ? obs_data_get_obj(slot, "look") : nullptr;
            if (sl) {
                CompLookState look = read_look_from_data(sl);
                {
                    std::lock_guard<std::mutex> lk(d->mutex);
                    d->saved_snapshots[i] = look;
                    d->has_snapshot[i] = true;
                }
                if (s) {
                    const std::string key = "snapshot_" + std::to_string(i);
                    obs_data_set_obj(s, key.c_str(), sl);
                }
                obs_data_release(sl);
            }
            obs_data_release(slot);
        }
        if (s)
            obs_data_release(s);
        obs_data_array_release(snaps);
    }

    obs_source_t *parent = d->source ? obs_filter_get_parent(d->source) : nullptr;
    obs_scene_t *scene = parent ? obs_scene_from_source(parent) : nullptr;
    if (scene) {
        const float cw = static_cast<float>(std::max(1u, obs_source_get_width(parent)));
        const float ch = static_cast<float>(std::max(1u, obs_source_get_height(parent)));
        obs_data_array_t *lights = obs_data_get_array(root, "lights");
        obs_data_array_t *atmos = obs_data_get_array(root, "atmospheres");
        import_pack_items(scene, kSceneLightSourceId, cw, ch, lights);
        import_pack_items(scene, kAtmosphereSourceId, cw, ch, atmos);
        obs_data_array_release(lights);
        obs_data_array_release(atmos);
    }

    obs_data_release(root);
    return true;
}

} // namespace plexus::glow::comp
