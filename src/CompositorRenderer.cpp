#include "CompositorTypes.hpp"
#include "AtmosphereSource.hpp"
#include "SceneLightSource.hpp"
#include "ScenePlan.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace plexus::glow::comp {
namespace {

inline void set_i(gs_effect_t *fx, const char *n, int v) { fx_set_int(fx, n, v); }
inline void set_f(gs_effect_t *fx, const char *n, float v) { fx_set_float(fx, n, v); }
inline void set_v2(gs_effect_t *fx, const char *n, float x, float y) { fx_set_vec2(fx, n, x, y); }
inline void set_v3(gs_effect_t *fx, const char *n, const float rgb[3]) { fx_set_vec3(fx, n, rgb); }
inline void set_v4(gs_effect_t *fx, const char *n, const float q[4]) { fx_set_vec4(fx, n, q); }
inline void set_tx(gs_effect_t *fx, const char *n, gs_texture_t *t, gs_texture_t *fb)
{
    fx_set_tex(fx, n, t, fb);
}

void abgr_to_gamma22_rgb(uint32_t abgr, float out[3])
{
    obs_abgr_to_rgb_floats(abgr, out);
    for (int c = 0; c < 3; ++c)
        out[c] = std::pow(std::max(out[c], 0.0f), 2.2f);
}

void bind_spotlight_common(gs_effect_t *fx, const GlowSpotlightUniforms &u,
                           bool active, float subject_plane_scale,
                           bool has_canopy, int custom_gobo_style)
{
    set_i(fx, "light_active", active ? 1 : 0);
    set_i(fx, "light_mode", u.light_mode);
    set_i(fx, "gobo_mode", u.gobo_mode);
    set_f(fx, "subject_plane_scale", subject_plane_scale);
    set_v2(fx, "light_pos", u.position_uv[0], u.position_uv[1]);
    set_v2(fx, "light_emitter", u.emitter_uv[0], u.emitter_uv[1]);
    set_v3(fx, "light_axis", u.axis);
    set_f(fx, "light_height", u.height);
    set_v2(fx, "light_travel", u.light_travel[0], u.light_travel[1]);
    set_f(fx, "light_size", u.size);
    set_f(fx, "light_softness", u.softness);
    set_f(fx, "light_falloff", u.falloff);
    set_f(fx, "light_brightness_ev", u.brightness_ev);
    set_f(fx, "light_energy", u.light_energy);
    set_f(fx, "light_surface_opacity", u.surface_opacity);
    set_f(fx, "light_opacity", u.light_opacity);
    set_f(fx, "light_coverage_full", u.coverage_full);
    set_v3(fx, "light_color", u.light_color_lin);
    set_v3(fx, "light_edge_color", u.edge_color_lin);
    set_f(fx, "wash_intensity", u.wash_intensity);
    set_i(fx, "wash_blend_mode", u.wash_blend);
    set_f(fx, "gobo_scale", u.gobo_scale);
    set_f(fx, "gobo_amount", u.gobo_amount);
    set_f(fx, "slat_count", u.slat_count);
    set_f(fx, "slat_open", u.slat_open);
    set_f(fx, "slat_fan", u.slat_fan);
    set_f(fx, "caustic_time", u.caustic_time);
    set_i(fx, "has_canopy", has_canopy ? 1 : 0);
    set_i(fx, "custom_gobo_style", custom_gobo_style);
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
        // `accum` already carries its level weights after the first step; re-weighting it loses light.
        set_f(fx, "mix_curr_weight", i == lv - 2 ? kp.weights[i + 1] : 1.0f);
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

} // namespace

enum gs_color_space comp_get_color_space(void *data, size_t count,
                                         const enum gs_color_space *preferred)
{
    auto *d = static_cast<CompData *>(data);
    obs_source_t *target = obs_filter_get_target(d->source);
    return target ? obs_source_get_color_space(target, count, preferred) : GS_CS_SRGB;
}

void comp_render(void *data, gs_effect_t *)
{
    auto *d = static_cast<CompData *>(data);
    if (d->bypass_active.load(std::memory_order_relaxed)) {
        obs_source_skip_video_filter(d->source);
        return;
    }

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
    CompLookState look;
    float fade_mult = 1.0f;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        snap = d->pending;
        look = current_effective_look_locked(d);
        if (d->scene_fade_active && d->scene_fade_duration > 0.001f) {
            const float u = std::clamp(d->scene_fade_elapsed / d->scene_fade_duration, 0.0f, 1.0f);
            fade_mult = u * u * (3.0f - 2.0f * u);
        }
    }
    look.master_intensity = std::clamp(look.master_intensity * fade_mult, 0.0f, 1.0f);

    // At zero, atmosphere scenes still render: skipping would pop the standalone particles back in.
    obs_scene_t *scene = obs_scene_from_source(parent);
    const bool has_atmo_src = (scene != nullptr && scene_has_atmosphere(scene));
    if (snap.debug_view == 0 && look.master_intensity <= 0.001f && !has_atmo_src) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    const enum gs_color_space cs = comp_get_color_space(d, 0, nullptr);
    const enum gs_color_format fmt = pick_target_format(cs);
    const bool srgb = is_srgb_space(cs);

    // Performance profile budgets (0=Eco, 1=Balanced, 2=Quality/Cinematic)
    const int profile = std::clamp(snap.perf_profile, 0, 2);
    const uint32_t field_max_h = (profile == 0) ? 180u : ((profile == 2) ? 360u : 270u);
    const int rays_steps = (profile == 0) ? 8 : ((profile == 2) ? 24 : 16);
    const uint32_t grid_interval = (profile == 0) ? 4u : ((profile == 2) ? 1u : 2u);

    const bool is_scene_mode = (scene != nullptr && raw_target == parent);

    // Plan-first subject detection (deleting or hiding a Subject immediately updates has_subject!)
    ScenePlan plan;
    if (is_scene_mode)
        build_scene_plan(scene, snap.subject_keys, plan);
    const bool actual_has_subject = is_scene_mode && plan.has_subjects;

    // Resolve up to 3 Scene Lights (honoring Solo/Mute flags)
    ResolvedSceneLight lights[kMaxSceneLights]{};
    size_t light_count = 0;
    if (scene) {
        light_count = resolve_scene_lights(scene, w, h, look.subject_depth,
                                           look.shadow_enabled ? look.shadow_opacity : 0.0f,
                                           look.shadow_follow, look.shadow_scale,
                                           look.shadow_distance, look.shadow_angle_deg,
                                           look.shadow_softness, lights);
    }
    const ResolvedSceneLight &light = lights[0];
    const bool has_lights = (light_count > 0);

    // Build tone uniforms using plan-derived has_subject + Plexus Director mic lift
    const float voice_env = d->director_voice_env.load(std::memory_order_relaxed);
    const float mic_lift_ev = std::clamp(voice_env * 2.2f, 0.0f, 1.0f) * snap.director_mic_lift;
    float tint_rgb[3]{};
    obs_abgr_to_rgb_floats(look.tint_abgr, tint_rgb);
    GlowToneInput ti{};
    ti.global_exposure_ev = look.exposure_ev;
    ti.subject_exposure_ev = look.subject_exposure_ev + mic_lift_ev;
    ti.background_exposure_ev = look.background_exposure_ev;
    ti.brightness = look.brightness;
    ti.contrast = look.contrast;
    ti.saturation = look.saturation;
    ti.vibrance = look.vibrance;
    ti.tint_r = tint_rgb[0];
    ti.tint_g = tint_rgb[1];
    ti.tint_b = tint_rgb[2];
    ti.has_subject = actual_has_subject;
    GlowToneUniforms tu{};
    glow_build_tone_uniforms(&ti, &tu);

    const bool screen_active = (look.screen_mode > 0 && look.screen_opacity > 0.001f);
    // No visible Subject in a scene means no silhouette to light: never rim the whole canvas.
    const bool rim_active = ((actual_has_subject || !is_scene_mode) && look.rim_enabled && look.rim_opacity > 0.001f && look.rim_size > 0.001f);
    const bool fog_active = (look.fog_amount > 0.001f);
    const bool shadow_active = (look.shadow_enabled && look.shadow_opacity > 0.001f && is_scene_mode);
    const bool react_active = ((!snap.reactive_source_name.empty() || !snap.reactive_source_uuid.empty()) &&
                               (look.reactive_strength > 0.001f || look.follow_brightness ||
                                look.rim_source_color > 0.001f || look.shadow_source_color > 0.001f ||
                                look.rim_follow_mode == 1));
    const bool match_active = (look.color_match > 0.001f);

    const bool director_lift_active = (mic_lift_ev > 0.005f);
    if (snap.debug_view == 0 && tu.is_neutral && !screen_active && !rim_active && !shadow_active &&
        !react_active && !match_active && !has_lights && !has_atmo_src && !director_lift_active &&
        look.light_wrap <= 0.001f && !fog_active && !look.scenery_active() && !look.lens_active()) {
        plan.release();
        obs_source_skip_video_filter(d->source);
        return;
    }

    // Build rim uniforms
    GlowRimInput rim_in{};
    rim_in.manual_angle_deg = look.rim_angle_deg;
    rim_in.rim_size = look.rim_size;
    rim_in.canvas_w = static_cast<float>(w);
    rim_in.canvas_h = static_cast<float>(h);
    rim_in.rim_style = look.rim_style;
    if (look.rim_follow_mode == 2 && light.present) {
        rim_in.has_link = true;
        rim_in.linked_angle_deg = light.direction_deg;
        rim_in.link_weight = 1.0f;
    } else if (look.rim_follow_mode == 1 && d->reactive_centroid_valid) {
        rim_in.has_link = true;
        rim_in.linked_angle_deg = d->reactive_centroid_angle_deg;
        rim_in.link_weight = 1.0f;
    }
    GlowRimUniforms ru{};
    glow_build_rim_uniforms(&rim_in, &ru);

    bool captured_scene = false;
    bool has_aux_policy = false;
    bool has_protected = false;
    gs_texture_t *color_ref_prev = d->color_ref_has_history
                                       ? gs_texrender_get_texture(d->color_ref_hist_rt[d->color_ref_idx])
                                       : nullptr;

    if (is_scene_mode) {
        has_aux_policy = plan.has_aux_policy;
        has_protected = plan.has_protected;
        captured_scene = capture_scene_layers(plan, d->comp_fx, w, h, fmt, cs,
                                              look.rim_ignore_borders, ru.reach_x, ru.reach_y,
                                              look.reactive_bg,
                                              color_ref_prev, d->color_ref_has_history,
                                              d->base_rt, d->cov_rt, d->aux_policy_rt,
                                              d->protected_rt, d->bg_ref_rt, d->item_scratch_pool);
        plan.release();
    } else {
        captured_scene = capture_filter_input(d->source, d->base_rt, w, h, fmt, cs);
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

    // 1) Reactive Spatial Ambilight & 3-Band Audio Timing
    GlowReactiveParams rp{
        d->last_dt,
        look.reactive_smoothing,
        d->audio.smooth_rms.load(std::memory_order_relaxed),
        d->audio.smooth_peak.load(std::memory_order_relaxed),
        d->audio.smooth_bass.load(std::memory_order_relaxed),
        d->audio.smooth_mid.load(std::memory_order_relaxed),
        d->audio.smooth_treble.load(std::memory_order_relaxed),
        d->audio.smooth_beat.load(std::memory_order_relaxed),
        look.audio_gain,
        look.audio_band_mode,
    };
    GlowReactiveTiming rt_time{};
    glow_compute_reactive_timing(&rp, &rt_time);

    gs_texture_t *reactive_spatial_tex = nullptr;
    gs_texture_t *reactive_stats_tex = nullptr;
    if (react_active || snap.debug_view == 4) {
        gs_texture_t *r_src = nullptr;
        std::string resolved_r_uuid;
        std::string resolved_r_name;
        if (render_external_source_safe(d->source, snap.reactive_source_name,
                                        snap.reactive_source_uuid,
                                        d->reactive_input_rt, 64, 36, fmt, cs, &r_src,
                                        &resolved_r_uuid, &resolved_r_name)) {
            sync_resolved_source_ref(d, &CompSnapshot::reactive_source_name,
                                     &CompSnapshot::reactive_source_uuid,
                                     snap.reactive_source_name, snap.reactive_source_uuid,
                                     kReactiveSource, resolved_r_name,
                                     kReactiveSourceUuid, resolved_r_uuid);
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
                set_f(d->react_fx, "max_darken", look.follow_darken);
                set_f(d->react_fx, "max_brighten", look.follow_brighten);
                while (gs_effect_loop(d->react_fx, "GlobalStatsAnalyze"))
                    gs_draw_sprite(r_src, 0, 4, 1);
                gs_blend_state_pop();
                gs_texrender_end(d->reactive_stats_rt[next]);
            }

            d->reactive_idx = next;
            d->reactive_has_history = true;
            reactive_spatial_tex = gs_texrender_get_texture(d->reactive_spatial_rt[next]);
            reactive_stats_tex = gs_texrender_get_texture(d->reactive_stats_rt[next]);

            // Double-buffered 4x1 centroid readback: read PREVIOUS frame first, then stage current
            if (look.rim_follow_mode == 1 && reactive_stats_tex) {
                const int cur_s = d->stats_stage_idx;
                const int prev_s = 1 - cur_s;
                if (!d->stats_stage[cur_s])
                    d->stats_stage[cur_s] = gs_stagesurface_create(4, 1, GS_RGBA16F);
                if (d->stats_stage_primed && d->stats_stage[prev_s]) {
                    uint8_t *ptr = nullptr;
                    uint32_t ls = 0;
                    if (gs_stagesurface_map(d->stats_stage[prev_s], &ptr, &ls)) {
                        uint16_t raw[4]{};
                        std::memcpy(raw, ptr + 24, sizeof(raw));
                        gs_stagesurface_unmap(d->stats_stage[prev_s]);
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
                                d->reactive_centroid_angle_deg +=
                                    delta * std::clamp(rt_time.attack_alpha, 0.05f, 1.0f);
                            }
                        }
                    }
                }
                if (d->stats_stage[cur_s]) {
                    gs_stage_texture(d->stats_stage[cur_s], reactive_stats_tex);
                    d->stats_stage_primed = true;
                    d->stats_stage_idx = prev_s;
                }
            }
        }
    }

    // 2) Color Match 1x1 Reference Analysis (rename-proof UUID support)
    gs_texture_t *color_ref_tex = nullptr;
    if (match_active) {
        gs_texture_t *ref_src = nullptr;
        if (!snap.ref_source_name.empty() || !snap.ref_source_uuid.empty()) {
            std::string resolved_ref_uuid;
            std::string resolved_ref_name;
            if (render_external_source_safe(d->source, snap.ref_source_name,
                                            snap.ref_source_uuid,
                                            d->color_ref_input_rt, 64, 36, GS_RGBA, GS_CS_SRGB, &ref_src,
                                            &resolved_ref_uuid, &resolved_ref_name)) {
                sync_resolved_source_ref(d, &CompSnapshot::ref_source_name,
                                         &CompSnapshot::ref_source_uuid,
                                         snap.ref_source_name, snap.ref_source_uuid,
                                         kRefSource, resolved_ref_name,
                                         kRefSourceUuid, resolved_ref_uuid);
            }
        } else if (actual_has_subject && d->bg_ref_rt) {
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
            gobo_tex = ensure_canopy_texture(d->canopy_fx, light, glow_animation_seconds());
        } else if (su.gobo_mode == 5) {
            gobo_tex = light.custom_gobo_tex;
        }
    }

    // 4) Double-buffered, smart-skipped & rate-throttled 80x45 Subject Collision Grid
    const bool need_grid = has_atmo_src && d->atmo_fx && actual_has_subject &&
                           scene_atmosphere_needs_subject_grid(scene);
    if (need_grid) {
        const uint32_t frame = d->subject_grid_frame++;
        if ((frame % grid_interval) == 0) {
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
                    const int cur_g = d->subject_grid_idx;
                    const int prev_g = 1 - cur_g;
                    if (!d->subject_grid_stage[cur_g])
                        d->subject_grid_stage[cur_g] = gs_stagesurface_create(
                            GLOW_SUBJECT_GRID_W, GLOW_SUBJECT_GRID_H, GS_RGBA);

                    // Read previous frame's staged surface first to avoid immediate GPU wait
                    if (d->subject_grid_primed && d->subject_grid_stage[prev_g]) {
                        uint8_t *mapped = nullptr;
                        uint32_t ls = 0;
                        if (gs_stagesurface_map(d->subject_grid_stage[prev_g], &mapped, &ls)) {
                            d->subject_grid_cpu.resize(GLOW_SUBJECT_GRID_W * GLOW_SUBJECT_GRID_H);
                            for (uint32_t gy = 0; gy < GLOW_SUBJECT_GRID_H; ++gy) {
                                const uint8_t *row = mapped + gy * ls;
                                for (uint32_t gx = 0; gx < GLOW_SUBJECT_GRID_W; ++gx) {
                                    d->subject_grid_cpu[gy * GLOW_SUBJECT_GRID_W + gx] =
                                        static_cast<float>(row[gx * 4]) / 255.0f;
                                }
                            }
                            d->has_subject_grid = true;
                            gs_stagesurface_unmap(d->subject_grid_stage[prev_g]);
                        }
                    }

                    if (d->subject_grid_stage[cur_g]) {
                        gs_stage_texture(d->subject_grid_stage[cur_g], gt);
                        d->subject_grid_primed = true;
                        d->subject_grid_idx = prev_g;
                    }
                }
            }
        }
    } else {
        d->has_subject_grid = false;
        d->subject_grid_primed = false;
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
        actx.subject_plane_scale = su.subject_plane_scale > 0.1f
                                       ? su.subject_plane_scale
                                       : (1.0f - 0.45f * look.subject_depth);
        actx.has_subject = actual_has_subject;
        actx.scene_is_srgb = srgb;
        actx.light = light.present ? &light : nullptr;
        actx.subject_grid_80x45 = d->has_subject_grid ? d->subject_grid_cpu.data() : nullptr;
        actx.has_subject_grid = d->has_subject_grid;
        actx.audio_boost = rt_time.atmo_audio_boost;
        actx.audio_flash = rt_time.audio_flash;
        atmo_rendered = render_scene_atmosphere(scene, actx, d->atmo_rt, d->atmo_light_rt,
                                                &has_particle_light, fmt);
    }

    // 6) Linked 3D Drop Shadow Field + rounded Subject form for the Rim Light
    gs_texture_t *shadow_field_tex = nullptr;
    const bool field_shadow = shadow_active && light.present && look.shadow_follow;
    float form_step[2] = {0.004f, 0.007f};
    if (field_shadow || rim_active) {
        const uint32_t sh = std::min(h, field_max_h);
        const uint32_t sw = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * sh / h));
        // Blur radii are in pixels of a 270p field; scale them so every profile looks the same.
        const float blur_scale = static_cast<float>(sh) / 270.0f;
        form_step[0] = 2.0f * blur_scale / static_cast<float>(sw);
        form_step[1] = 2.0f * blur_scale / static_cast<float>(sh);
        ensure_target(d->shadow_rt[0], GS_RGBA16F);
        ensure_target(d->shadow_rt[1], GS_RGBA16F);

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
            set_i(d->field_fx, "light_mode", su.light_mode);
            set_v2(d->field_fx, "light_travel", su.light_travel[0], su.light_travel[1]);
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
                    set_f(d->field_fx, "shadow_blur_sigma",
                          field_shadow ? su.shadow_blur_sigma * blur_scale : 1.0f);
                    set_v2(d->field_fx, "form_blur_sigma", 2.2f * blur_scale,
                           rim_active ? 7.0f * blur_scale : 1.0f);
                    while (gs_effect_loop(d->field_fx, "ShadowBlur"))
                        gs_draw_sprite(in_s, 0, sw, sh);
                    gs_blend_state_pop();
                    gs_texrender_end(d->shadow_rt[1 - axis]);
                }
            }
            shadow_field_tex = gs_texrender_get_texture(d->shadow_rt[0]);
        }
    }

    // 7) Volumetric God Rays (scaled by Performance Profile)
    auto bind_light_volume = [&]() {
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
        set_i(d->field_fx, "rays_steps", rays_steps);
    };
    gs_texture_t *rays_tex = nullptr;
    if (light.present && su.rays_amount > 0.001f) {
        const uint32_t rh = std::min(h, field_max_h);
        const uint32_t rw = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * rh / h));
        ensure_target(d->rays_rt, GS_RGBA);
        gs_texrender_reset(d->rays_rt);
        if (gs_texrender_begin(d->rays_rt, rw, rh)) {
            gs_ortho(0.0f, static_cast<float>(rw), 0.0f, static_cast<float>(rh), -10.0f, 10.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            bind_light_volume();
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
    obs_abgr_to_rgb_floats(look.rim_color_abgr, rim_rgb);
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
    set_i(d->comp_fx, "has_subject", actual_has_subject ? 1 : 0);
    set_f(d->comp_fx, "global_gain", tu.global_gain);
    set_f(d->comp_fx, "subject_gain", tu.subject_gain);
    set_f(d->comp_fx, "background_gain", tu.background_gain);
    set_f(d->comp_fx, "color_match", look.color_match);
    set_i(d->comp_fx, "use_color_ref", color_ref_tex ? 1 : 0);

    set_f(d->comp_fx, "reactive_strength", look.reactive_strength);
    set_i(d->comp_fx, "reactive_background", look.reactive_bg ? 1 : 0);
    set_i(d->comp_fx, "has_reactive", reactive_spatial_tex ? 1 : 0);
    set_f(d->comp_fx, "follow_amount", look.follow_brightness ? 1.0f : 0.0f);
    set_i(d->comp_fx, "follow_background", look.follow_bg ? 1 : 0);
    set_f(d->comp_fx, "audio_boost", rt_time.audio_boost);
    set_f(d->comp_fx, "rim_audio_boost", rt_time.rim_audio_boost);
    set_f(d->comp_fx, "ambilight_audio_boost", rt_time.ambilight_audio_boost);
    set_f(d->comp_fx, "audio_flash", rt_time.audio_flash);

    set_i(d->comp_fx, "rim_enabled", rim_active ? 1 : 0);
    set_i(d->comp_fx, "rim_style", look.rim_style);
    set_f(d->comp_fx, "rim_size", look.rim_size);
    set_f(d->comp_fx, "rim_opacity", look.rim_opacity);
    set_f(d->comp_fx, "rim_brightness", look.rim_brightness);
    set_f(d->comp_fx, "rim_contrast", look.rim_contrast);
    set_v3(d->comp_fx, "rim_color", rim_rgb);
    set_f(d->comp_fx, "rim_source_color", look.rim_source_color);
    set_f(d->comp_fx, "rim_source_sat", look.rim_source_sat);
    set_i(d->comp_fx, "rim_blend_mode", look.rim_blend);
    set_v2(d->comp_fx, "rim_axis_single", ru.axis_single[0], ru.axis_single[1]);
    set_v2(d->comp_fx, "rim_axis_left", ru.axis_left[0], ru.axis_left[1]);
    set_v2(d->comp_fx, "rim_axis_right", ru.axis_right[0], ru.axis_right[1]);

    bind_spotlight_common(d->comp_fx, su, light.present,
                          light.present ? su.subject_plane_scale : (1.0f - 0.45f * look.subject_depth),
                          gobo_tex != nullptr, light.custom_gobo_style);
    set_f(d->comp_fx, "light_darkness", su.darkness);
    set_v3(d->comp_fx, "leaf_shadow_color", su.leaf_shadow_color_lin);
    set_v3(d->comp_fx, "leaf_tint", su.leaf_tint_lin);
    set_f(d->comp_fx, "leaf_shadow_level", light.leaf_shadow_level);
    set_f(d->comp_fx, "leaf_edge_amount", light.leaf_edge_amount);
    set_f(d->comp_fx, "leaf_variation", light.leaf_variation);

    set_f(d->comp_fx, "shadow_amount", shadow_active ? look.shadow_opacity : 0.0f);
    set_f(d->comp_fx, "shadow_follow", light.present ? su.shadow_follow : 0.0f);
    set_f(d->comp_fx, "shadow_scale", light.present ? su.shadow_scale : look.shadow_scale);
    const float sh_ang = look.shadow_angle_deg * 0.0174532925f;
    set_v2(d->comp_fx, "shadow_offset",
           light.present ? su.shadow_offset[0] : (std::sin(sh_ang) * look.shadow_distance),
           light.present ? su.shadow_offset[1] : (-std::cos(sh_ang) * look.shadow_distance));
    set_f(d->comp_fx, "shadow_softness", look.shadow_softness);
    set_i(d->comp_fx, "has_shadow_field", (shadow_field_tex && field_shadow) ? 1 : 0);
    set_i(d->comp_fx, "has_rim_form", (shadow_field_tex && rim_active) ? 1 : 0);
    set_v2(d->comp_fx, "rim_form_step", form_step[0], form_step[1]);
    set_f(d->comp_fx, "shadow_source_color", look.shadow_source_color);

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

            // OBS clears every effect parameter after each technique: bind all that this one reads.
            set_v2(d->comp_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
            set_i(d->comp_fx, "input_is_srgb", srgb ? 1 : 0);
            set_i(d->comp_fx, "has_subject", actual_has_subject ? 1 : 0);
            set_f(d->comp_fx, "color_match", look.color_match);
            set_i(d->comp_fx, "use_color_ref", color_ref_tex ? 1 : 0);
            bind_spotlight_common(d->comp_fx, xu, true, xu.subject_plane_scale,
                                  xg_tex != nullptr, xl.custom_gobo_style);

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

    gs_texture_t *aux_policy_tex = (has_aux_policy && d->aux_policy_rt)
                                       ? gs_texrender_get_texture(d->aux_policy_rt)
                                       : nullptr;

    // Scenery clocks are integrated, so changing a speed never makes the motion jump
    const double fx_sec = glow_animation_seconds();
    const double fx_dt = std::clamp(fx_sec - d->scenery_last_sec, 0.0, 0.1);
    d->scenery_last_sec = fx_sec;
    d->beam_phase += fx_dt * look.beam_speed;
    d->aurora_phase += fx_dt * look.aurora_speed;
    auto set_color = [&](const char *name, uint32_t abgr) {
        float rgb[3]{};
        abgr_to_gamma22_rgb(abgr, rgb);
        set_v3(d->scenery_fx, name, rgb);
    };
    auto draw_scenery = [&](gs_texrender_t *&rt, uint32_t rw, uint32_t rh, const char *technique,
                            auto &&bind) -> gs_texture_t * {
        ensure_target(rt, GS_RGBA16F);
        gs_texrender_reset(rt);
        if (!gs_texrender_begin(rt, rw, rh))
            return nullptr;
        gs_ortho(0.0f, static_cast<float>(rw), 0.0f, static_cast<float>(rh), -100.0f, 100.0f);
        gs_blend_state_push();
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        set_tx(d->scenery_fx, "lit_tex", lit_tex, lit_tex);
        set_tx(d->scenery_fx, "coverage_tex", cov_tex, lit_tex);
        set_tx(d->scenery_fx, "aux_policy_tex", aux_policy_tex, lit_tex);
        set_i(d->scenery_fx, "has_aux_policy", aux_policy_tex ? 1 : 0);
        set_i(d->scenery_fx, "has_subject", actual_has_subject ? 1 : 0);
        set_v2(d->scenery_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
        bind();
        while (gs_effect_loop(d->scenery_fx, technique))
            gs_draw_sprite(lit_tex, 0, rw, rh);
        gs_blend_state_pop();
        gs_texrender_end(rt);
        return gs_texrender_get_texture(rt);
    };
    auto apply_scenery_pass = [&](const char *technique, auto &&bind) {
        gs_texrender_t *&dst = (cur_lit_rt == d->lit_rt) ? d->lit_extra_rt : d->lit_rt;
        if (gs_texture_t *out = draw_scenery(dst, w, h, technique, bind)) {
            lit_tex = out;
            cur_lit_rt = dst;
        }
    };
    const uint32_t scenery_h = std::min(h, field_max_h);
    const uint32_t scenery_w = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * scenery_h / h));

    // 8c) Scenery behind the Subject. Drawn before the fog, so the fog glows with it.
    if (look.scenery_active() && d->scenery_fx) {
        GlowLightningStrike strike{};
        float bolt = 0.0f, flash = 0.0f;
        if (look.bolt_amount > 0.001f) {
            // Photosensitivity: strike in step with a Lightning light wherever it sits in the rig, and
            // never add a room flash on top of another flashing light.
            const GlowSpotlightInput *storm = nullptr;
            bool other_flasher = false;
            for (size_t li = 0; li < light_count; ++li) {
                const int bm = lights[li].input.behavior_mode;
                if (bm == GLOW_BEHAVIOR_LIGHTNING && !storm)
                    storm = &lights[li].input;
                other_flasher |= bm == GLOW_BEHAVIOR_POLICE || bm == GLOW_BEHAVIOR_FAULTY_NEON;
            }
            glow_lightning_strike(storm ? storm->time_sec : fx_sec, storm ? storm->behavior_speed : 1.0f,
                                  storm ? storm->behavior_phase : 0.0f, &strike);
            if (strike.roll < look.bolt_frequency) {
                bolt = strike.channel * look.bolt_amount;
                flash = strike.pulse * look.bolt_amount * (other_flasher ? 0.0f : (storm ? 0.4f : 1.1f));
            }
        }
        const bool has_field = look.beam_amount > 0.001f || look.aurora_amount > 0.001f;
        if (has_field || bolt > 0.002f) {
            auto bind_field = [&] {
                set_f(d->scenery_fx, "bolt_glow", bolt);
                set_f(d->scenery_fx, "bolt_seed", strike.seed);
                set_color("bolt_color", look.bolt_color);
                set_f(d->scenery_fx, "beam_amount", look.beam_amount);
                set_f(d->scenery_fx, "beam_count", look.beam_count);
                set_f(d->scenery_fx, "beam_width", look.beam_width);
                set_f(d->scenery_fx, "beam_time", static_cast<float>(d->beam_phase));
                set_color("beam_color_a", look.beam_color_a);
                set_color("beam_color_b", look.beam_color_b);
                set_f(d->scenery_fx, "aurora_amount", look.aurora_amount);
                set_f(d->scenery_fx, "aurora_height", look.aurora_height);
                set_f(d->scenery_fx, "aurora_time", static_cast<float>(d->aurora_phase));
                set_color("aurora_color_low", look.aurora_color_low);
                set_color("aurora_color_high", look.aurora_color_high);
            };
            gs_texture_t *field =
                draw_scenery(d->scenery_rt, scenery_w, scenery_h, "SceneryField", bind_field);
            // Smooth light, so half the field's size is plenty
            gs_texture_t *landing = draw_scenery(d->scenery_light_rt, std::max(1u, scenery_w / 2),
                                                 std::max(1u, scenery_h / 2), "SceneryLight", bind_field);
            // A little coloured bounce reaches the Subject from the front too
            float ambient[3]{};
            auto bounce = [&](uint32_t abgr, float amount) {
                float rgb[3]{};
                abgr_to_gamma22_rgb(abgr, rgb);
                for (int c = 0; c < 3; ++c)
                    ambient[c] += rgb[c] * amount;
            };
            bounce(look.beam_color_a, 0.07f * look.beam_amount);
            bounce(look.beam_color_b, 0.07f * look.beam_amount);
            bounce(look.aurora_color_low, 0.10f * look.aurora_amount);
            gs_texture_t *spill = nullptr;
            if (field && landing && actual_has_subject)
                spill = draw_scenery(d->scenery_spill_rt, scenery_w, scenery_h, "ScenerySpill", [&] {
                    set_tx(d->scenery_fx, "scenery_tex", field, field);
                    set_tx(d->scenery_fx, "scenery_light_tex", landing, field);
                });
            if (field && landing && (spill || !actual_has_subject))
                apply_scenery_pass("ApplyScenery", [&] {
                    set_tx(d->scenery_fx, "scenery_tex", field, field);
                    set_tx(d->scenery_fx, "scenery_light_tex", landing, field);
                    set_tx(d->scenery_fx, "scenery_spill_tex", spill, field);
                    set_v3(d->scenery_fx, "scenery_ambient", ambient);
                    set_f(d->scenery_fx, "bolt_glow", bolt);
                    set_f(d->scenery_fx, "bolt_flash", flash);
                    set_f(d->scenery_fx, "bolt_seed", strike.seed);
                    set_color("bolt_color", look.bolt_color);
                });
        }
    }

    // 8d) Drifting Fog: low-res density + scattered light, applied in linear HDR before the glow
    if (fog_active) {
        const double now_sec = glow_animation_seconds();
        d->fog_phase += std::clamp(now_sec - d->fog_last_sec, 0.0, 0.1) * look.fog_speed * 0.045;
        d->fog_last_sec = now_sec;

        // Fog scatters a very soft version of the scene. The glow pyramid rebuilds these targets
        // afterwards, so borrowing them costs no extra memory.
        gs_texture_t *soft_scene = nullptr;
        run_kawase_pyramid(d->field_fx, lit_tex, aux_policy_tex, false, 0.0f, w, h, 6.0f,
                           d->bloom_down, d->bloom_up, &soft_scene);

        const uint32_t fh = std::min(h, field_max_h);
        const uint32_t fw = std::max(1u, static_cast<uint32_t>(static_cast<uint64_t>(w) * fh / h));
        auto draw_field = [&](gs_texrender_t *&rt, const char *technique) -> gs_texture_t * {
            ensure_target(rt, GS_RGBA16F);
            gs_texrender_reset(rt);
            if (!gs_texrender_begin(rt, fw, fh))
                return nullptr;
            gs_ortho(0.0f, static_cast<float>(fw), 0.0f, static_cast<float>(fh), -10.0f, 10.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            bind_light_volume();
            set_tx(d->field_fx, "lit_tex", soft_scene, lit_tex);
            set_f(d->field_fx, "fog_time", static_cast<float>(d->fog_phase));
            set_f(d->field_fx, "fog_height", look.fog_height);
            float fog_rgb[3]{};
            obs_abgr_to_rgb_floats(look.fog_color_abgr, fog_rgb);
            set_v3(d->field_fx, "fog_color", fog_rgb);
            const bool beam = light.present && look.fog_light > 0.001f;
            const float gain = beam ? 0.55f * look.fog_light * su.light_opacity *
                                          std::clamp(su.light_energy, 0.2f, 2.0f)
                                    : 0.0f;
            const float beam_rgb[3] = {su.light_color_lin[0] * gain, su.light_color_lin[1] * gain,
                                       su.light_color_lin[2] * gain};
            set_v3(d->field_fx, "fog_beam", beam_rgb);
            set_i(d->field_fx, "fog_has_light", beam ? 1 : 0);
            while (gs_effect_loop(d->field_fx, technique))
                gs_draw_sprite(lit_tex, 0, fw, fh);
            gs_blend_state_pop();
            gs_texrender_end(rt);
            return gs_texrender_get_texture(rt);
        };
        gs_texture_t *fog_density = draw_field(d->fog_density_rt, "FogDensity");
        gs_texture_t *fog_light = draw_field(d->fog_light_rt, "FogLight");

        gs_texrender_t *&dst = (cur_lit_rt == d->lit_rt) ? d->lit_extra_rt : d->lit_rt;
        ensure_target(dst, GS_RGBA16F);
        gs_texrender_reset(dst);
        if (fog_density && fog_light && gs_texrender_begin(dst, w, h)) {
            gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
            gs_blend_state_push();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
            set_tx(d->comp_fx, "lit_tex", lit_tex, lit_tex);
            set_tx(d->comp_fx, "coverage_tex", cov_tex, lit_tex);
            set_tx(d->comp_fx, "aux_policy_tex", aux_policy_tex, lit_tex);
            set_tx(d->comp_fx, "fog_density_tex", fog_density, lit_tex);
            set_tx(d->comp_fx, "fog_light_tex", fog_light, lit_tex);
            set_i(d->comp_fx, "has_aux_policy", aux_policy_tex ? 1 : 0);
            set_i(d->comp_fx, "has_subject", actual_has_subject ? 1 : 0);
            set_f(d->comp_fx, "fog_amount", look.fog_amount);
            while (gs_effect_loop(d->comp_fx, "ApplyFog"))
                gs_draw_sprite(lit_tex, 0, w, h);
            gs_blend_state_pop();
            gs_texrender_end(dst);
            if (gs_texture_t *fogged = gs_texrender_get_texture(dst)) {
                lit_tex = fogged;
                cur_lit_rt = dst;
            }
        }
    }

    // 8e) Glass & lens: wet glass, heat shimmer / underwater ripple, anamorphic streaks
    if (look.lens_active() && d->scenery_fx) {
        gs_texture_t *soft = nullptr;
        if (look.glass_amount > 0.001f)
            run_kawase_pyramid(d->field_fx, lit_tex, nullptr, false, 0.0f, w, h, 3.0f,
                               d->bloom_down, d->bloom_up, &soft);
        gs_texture_t *streak = nullptr;
        if (look.streak_amount > 0.001f) {
            const uint32_t sw = std::max(1u, scenery_w / 2);
            streak = draw_scenery(d->streak_rt[0], sw, scenery_h, "StreakExtract", [&] {
                set_f(d->scenery_fx, "streak_threshold", 0.55f);
                set_v2(d->scenery_fx, "streak_texel", 1.0f / static_cast<float>(sw),
                       1.0f / static_cast<float>(scenery_h));
            });
            // Three widening passes; steps are in canvas widths so every profile looks the same
            float step = 0.0022f;
            for (int i = 0; i < 3 && streak; ++i, step *= 3.6f) {
                gs_texture_t *src = streak;
                streak = draw_scenery(d->streak_rt[(i + 1) & 1], sw, scenery_h, "StreakBlur", [&] {
                    set_tx(d->scenery_fx, "lit_tex", src, src);
                    set_v2(d->scenery_fx, "streak_step", step, 0.0f);
                });
            }
        }
        apply_scenery_pass("ApplyLens", [&] {
            set_tx(d->scenery_fx, "soft_tex", soft, lit_tex);
            set_tx(d->scenery_fx, "streak_tex", streak, lit_tex);
            set_f(d->scenery_fx, "glass_amount", soft ? look.glass_amount : 0.0f);
            set_f(d->scenery_fx, "glass_front", look.glass_front);
            set_f(d->scenery_fx, "glass_time", static_cast<float>(std::fmod(fx_sec, 3600.0)));
            set_i(d->scenery_fx, "wave_mode", look.wave_mode);
            set_f(d->scenery_fx, "wave_amount", look.wave_amount);
            set_f(d->scenery_fx, "wave_time", static_cast<float>(std::fmod(fx_sec, 3600.0)));
            set_f(d->scenery_fx, "streak_amount", streak ? look.streak_amount : 0.0f);
            set_color("streak_color", look.streak_color);
        });
    }

    // 9) Dual-Kawase HDR Light-Field Pyramid
    gs_texture_t *bloom_tex = nullptr;
    gs_texture_t *hi_tex = nullptr;
    if (screen_active || snap.debug_view == 3) {
        run_kawase_pyramid(d->field_fx, lit_tex, aux_policy_tex, false, look.screen_threshold,
                           w, h, look.screen_spread, d->bloom_down, d->bloom_up, &bloom_tex);
        if (look.screen_mode == GLOW_SCREEN_GLOW) {
            run_kawase_pyramid(d->field_fx, lit_tex, aux_policy_tex, true, look.screen_threshold,
                               w, h, look.screen_spread, d->hi_down, d->hi_up, &hi_tex);
        }
    }

    // 10) FinishComposite — direct to OBS output when Final @ 100%, else via mix_rt -> PresentDebugOrMix!
    gs_texture_t *atmo_tex = atmo_rendered && d->atmo_rt ? gs_texrender_get_texture(d->atmo_rt) : nullptr;
    gs_texture_t *prot_tex = has_protected && d->protected_rt ? gs_texrender_get_texture(d->protected_rt) : nullptr;
    const bool need_present_pass = (snap.debug_view != 0 || look.master_intensity < 0.999f);

    auto bind_finish_uniforms = [&]() {
        set_tx(d->comp_fx, "lit_tex", lit_tex, lit_tex);
        set_tx(d->comp_fx, "aux_policy_tex", aux_policy_tex, lit_tex);
        set_tx(d->comp_fx, "coverage_tex", cov_tex, lit_tex);
        set_tx(d->comp_fx, "bloom_tex", bloom_tex, lit_tex);
        set_tx(d->comp_fx, "highlight_tex", hi_tex ? hi_tex : bloom_tex, lit_tex);
        set_tx(d->comp_fx, "rays_tex", rays_tex, lit_tex);
        set_tx(d->comp_fx, "atmo_tex", atmo_tex, lit_tex);
        set_tx(d->comp_fx, "protected_tex", prot_tex, lit_tex);

        set_v2(d->comp_fx, "canvas_size", static_cast<float>(w), static_cast<float>(h));
        set_i(d->comp_fx, "input_is_srgb", srgb ? 1 : 0);
        set_i(d->comp_fx, "output_is_srgb", srgb ? 1 : 0);
        set_i(d->comp_fx, "has_subject", actual_has_subject ? 1 : 0);
        set_i(d->comp_fx, "has_aux_policy", aux_policy_tex ? 1 : 0);
        set_i(d->comp_fx, "screen_mode", screen_active ? look.screen_mode : 0);
        set_f(d->comp_fx, "screen_intensity", look.screen_intensity);
        set_f(d->comp_fx, "screen_opacity", look.screen_opacity);
        set_f(d->comp_fx, "screen_contrast", look.screen_contrast);
        set_f(d->comp_fx, "light_wrap", look.light_wrap);
        set_f(d->comp_fx, "audio_boost", rt_time.audio_boost);
        set_f(d->comp_fx, "audio_flash", rt_time.audio_flash);

        set_i(d->comp_fx, "has_rays", rays_tex ? 1 : 0);
        set_f(d->comp_fx, "rays_amount", light.present ? su.rays_amount : 0.0f);
        set_v3(d->comp_fx, "light_color", su.light_color_lin);
        set_f(d->comp_fx, "light_opacity", light.present ? su.light_opacity : 0.0f);
        set_f(d->comp_fx, "light_energy", light.present ? su.light_energy : 0.0f);

        // Only switches on the anti-banding noise here
        set_f(d->comp_fx, "fog_amount",
              (fog_active || look.scenery_active() || look.lens_active()) ? 1.0f : 0.0f);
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
    };

    if (!need_present_pass) {
        bind_finish_uniforms();
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA,
                                   GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        while (gs_effect_loop(d->comp_fx, "FinishComposite"))
            gs_draw_sprite(lit_tex, 0, w, h);
        gs_blend_state_pop();
        return;
    }

    ensure_target(d->mix_rt, fmt);
    gs_texrender_reset(d->mix_rt);
    if (!gs_texrender_begin(d->mix_rt, w, h)) {
        obs_source_skip_video_filter(d->source);
        return;
    }
    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
    bind_finish_uniforms();
    while (gs_effect_loop(d->comp_fx, "FinishComposite"))
        gs_draw_sprite(lit_tex, 0, w, h);
    gs_blend_state_pop();
    gs_texrender_end(d->mix_rt);

    gs_texture_t *final_tex = gs_texrender_get_texture(d->mix_rt);
    if (!final_tex) {
        obs_source_skip_video_filter(d->source);
        return;
    }

    set_tx(d->comp_fx, "scene_tex", base_tex, final_tex);
    set_tx(d->comp_fx, "lit_tex", final_tex, final_tex);
    set_tx(d->comp_fx, "coverage_tex", cov_tex, final_tex);
    set_tx(d->comp_fx, "bloom_tex", bloom_tex, final_tex);
    set_tx(d->comp_fx, "reactive_spatial_tex", reactive_spatial_tex, final_tex);
    set_tx(d->comp_fx, "shadow_field_tex", shadow_field_tex, final_tex);
    set_tx(d->comp_fx, "rays_tex", rays_tex, final_tex);
    set_tx(d->comp_fx, "protected_tex", prot_tex, final_tex);
    set_i(d->comp_fx, "has_protected", prot_tex ? 1 : 0);
    set_i(d->comp_fx, "output_is_srgb", srgb ? 1 : 0);
    set_f(d->comp_fx, "master_intensity", look.master_intensity);
    set_i(d->comp_fx, "debug_view", snap.debug_view);

    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA,
                               GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    while (gs_effect_loop(d->comp_fx, "PresentDebugOrMix"))
        gs_draw_sprite(final_tex, 0, w, h);
    gs_blend_state_pop();
}

} // namespace plexus::glow::comp
