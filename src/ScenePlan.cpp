#include "ScenePlan.hpp"
#include "GlowCommon.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace plexus::glow {
namespace {

void collect_items_recursive(obs_scene_t *scene,
                             const matrix4 &parent_world,
                             const SourcePolicy &parent_policy,
                             const std::unordered_set<std::string> &subject_keys,
                             bool parent_is_subject,
                             unsigned depth,
                             ScenePlan &out)
{
    if (!scene || depth > 16)
        return;

    std::vector<obs_sceneitem_t *> items;
    obs_scene_enum_items(
        scene,
        [](obs_scene_t *, obs_sceneitem_t *item, void *param) {
            if (sceneitem_visible_or_hiding(item)) {
                obs_sceneitem_addref(item);
                static_cast<std::vector<obs_sceneitem_t *> *>(param)->push_back(item);
            }
            return true;
        },
        &items);

    for (obs_sceneitem_t *item : items) {
        obs_source_t *src = obs_sceneitem_get_source(item);
        if (!src || is_glow_light_source(src) || is_glow_atmosphere_source(src)) {
            obs_sceneitem_release(item);
            continue;
        }
        if ((obs_source_get_output_flags(src) & OBS_SOURCE_VIDEO) == 0) {
            obs_sceneitem_release(item);
            continue;
        }

        const SourcePolicy own_policy = query_source_policy(src);
        const SourcePolicy effective = compose_policy(parent_policy, own_policy);
        const std::string key = subject_setting_key_qualified(scene, item, depth == 0);
        const bool is_subj = parent_is_subject || (subject_keys.find(key) != subject_keys.end());

        matrix4 local_draw{};
        obs_sceneitem_force_update_transform(item);
        obs_sceneitem_get_draw_transform(item, &local_draw);
        matrix4 world_draw{};
        matrix4_mul(&world_draw, &local_draw, &parent_world);

        if (obs_sceneitem_is_group(item)) {
            // Recurse into OBS Group so Plexus Glow Controls works inside Groups too!
            collect_items_recursive(obs_sceneitem_group_get_scene(item),
                                    world_draw, effective, subject_keys,
                                    is_subj, depth + 1, out);
            obs_sceneitem_release(item);
            continue;
        }

        PlannedItem pi;
        pi.item = item; // ownership transferred to ScenePlan
        pi.source = src;
        pi.world_draw = world_draw;
        obs_sceneitem_get_crop(item, &pi.crop);
        pi.policy = effective;
        pi.is_subject = is_subj;

        if (effective.protection() != SourceProtection::None) {
            out.has_protected = true;
            if (effective.protection() == SourceProtection::Spill)
                out.has_aux_policy = true;
            out.protected_items.push_back(pi);
        } else {
            if (is_subj)
                out.has_subjects = true;
            if (effective.produce_screen < 0.999f || effective.receive_screen < 0.999f ||
                effective.receive_rays < 0.999f || effective.reactive_override >= 0.0f) {
                out.has_aux_policy = true;
            }
            out.normal_items.push_back(pi);
        }
    }
}

bool render_item_to_scratch(const PlannedItem &pi,
                            gs_texrender_t *&scratch_rt,
                            enum gs_color_format fmt,
                            uint32_t &out_w,
                            uint32_t &out_h)
{
    const uint32_t sw = obs_source_get_width(pi.source);
    const uint32_t sh = obs_source_get_height(pi.source);
    if (sw == 0 || sh == 0)
        return false;

    gs_texrender_t *tr = ensure_target(scratch_rt, fmt);
    if (!tr)
        return false;
    gs_texrender_reset(tr);
    if (!gs_texrender_begin(tr, sw, sh))
        return false;

    ActiveRenderGuard guard(pi.source);
    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    gs_ortho(0.0f, static_cast<float>(sw), 0.0f, static_cast<float>(sh), -100.0f, 100.0f);
    obs_source_video_render(pi.source);
    gs_blend_state_pop();
    gs_texrender_end(tr);

    out_w = sw;
    out_h = sh;
    return gs_texrender_get_texture(tr) != nullptr;
}

} // namespace

void ScenePlan::release()
{
    for (auto &pi : normal_items) {
        if (pi.item)
            obs_sceneitem_release(pi.item);
    }
    for (auto &pi : protected_items) {
        if (pi.item)
            obs_sceneitem_release(pi.item);
    }
    normal_items.clear();
    protected_items.clear();
    has_subjects = false;
    has_protected = false;
    has_aux_policy = false;
}

void build_scene_plan(obs_scene_t *scene,
                      const std::unordered_set<std::string> &subject_keys,
                      ScenePlan &out)
{
    out.release();
    if (!scene)
        return;
    matrix4 ident{};
    matrix4_identity(&ident);
    SourcePolicy root_policy{};
    collect_items_recursive(scene, ident, root_policy, subject_keys, false, 0, out);
}

bool capture_scene_layers(const ScenePlan &plan,
                          gs_effect_t *comp_fx,
                          uint32_t canvas_w,
                          uint32_t canvas_h,
                          enum gs_color_format fmt,
                          bool rim_ignore_borders,
                          float rim_reach_x,
                          float rim_reach_y,
                          bool reactive_bg,
                          gs_texture_t *color_ref_tex,
                          bool use_color_ref,
                          gs_texrender_t *&base_rt,
                          gs_texrender_t *&coverage_rt,
                          gs_texrender_t *&aux_policy_rt,
                          gs_texrender_t *&protected_rt,
                          gs_texrender_t *&bg_ref_rt,
                          std::vector<gs_texrender_t *> &item_scratch_pool)
{
    if (!comp_fx || canvas_w == 0 || canvas_h == 0)
        return false;

    gs_texrender_t *base = ensure_target(base_rt, fmt);
    gs_texrender_t *cov = ensure_target(coverage_rt, GS_RGBA);
    if (!base || !cov)
        return false;

    gs_eparam_t *pItemTex = gs_effect_get_param_by_name(comp_fx, "item_tex");
    gs_eparam_t *pCropRect = gs_effect_get_param_by_name(comp_fx, "crop_uv_rect");
    gs_eparam_t *pClampRect = gs_effect_get_param_by_name(comp_fx, "clamp_uv_rect");
    gs_eparam_t *pItemExp = gs_effect_get_param_by_name(comp_fx, "item_exposure");
    gs_eparam_t *pItemSat = gs_effect_get_param_by_name(comp_fx, "item_saturation");
    gs_eparam_t *pItemTint = gs_effect_get_param_by_name(comp_fx, "item_tint");
    gs_eparam_t *pItemMatch = gs_effect_get_param_by_name(comp_fx, "item_color_match");
    gs_eparam_t *pColorRef = gs_effect_get_param_by_name(comp_fx, "color_ref_tex");
    gs_eparam_t *pUseRef = gs_effect_get_param_by_name(comp_fx, "use_color_ref");
    gs_eparam_t *pCovW = gs_effect_get_param_by_name(comp_fx, "cov_weights");
    gs_eparam_t *pBorderClamp = gs_effect_get_param_by_name(comp_fx, "use_border_clamp");

    struct PrepItem {
        const PlannedItem *pi = nullptr;
        gs_texture_t *tex = nullptr;
        uint32_t sw = 0;
        uint32_t sh = 0;
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 1.0f;
        float v1 = 1.0f;
    };

    const size_t total_items = plan.normal_items.size() +
                               (plan.has_protected ? plan.protected_items.size() : 0);
    if (item_scratch_pool.size() < total_items)
        item_scratch_pool.resize(total_items, nullptr);

    std::vector<PrepItem> normal_prep;
    normal_prep.reserve(plan.normal_items.size());
    std::vector<PrepItem> protected_prep;
    if (plan.has_protected)
        protected_prep.reserve(plan.protected_items.size());

    // 1) Pre-render every item into its own pooled scratch texrender with NO outer target bound.
    set_compositor_capturing_base(true);
    size_t pool_idx = 0;

    auto prep_one = [&](const PlannedItem &pi, std::vector<PrepItem> &dst) {
        gs_texrender_t *&slot = item_scratch_pool[pool_idx++];
        uint32_t sw = 0, sh = 0;
        if (!render_item_to_scratch(pi, slot, fmt, sw, sh))
            return;
        gs_texture_t *tex = gs_texrender_get_texture(slot);
        if (!tex)
            return;

        const float x0 = std::clamp(static_cast<float>(pi.crop.left), 0.0f, static_cast<float>(sw));
        const float y0 = std::clamp(static_cast<float>(pi.crop.top), 0.0f, static_cast<float>(sh));
        const float x1 = std::clamp(static_cast<float>(sw) - static_cast<float>(pi.crop.right), 0.0f, static_cast<float>(sw));
        const float y1 = std::clamp(static_cast<float>(sh) - static_cast<float>(pi.crop.bottom), 0.0f, static_cast<float>(sh));
        if (x1 <= x0 || y1 <= y0)
            return;

        PrepItem p;
        p.pi = &pi;
        p.tex = tex;
        p.sw = sw;
        p.sh = sh;
        p.x0 = x0;
        p.y0 = y0;
        p.x1 = x1;
        p.y1 = y1;
        p.u0 = x0 / static_cast<float>(sw);
        p.v0 = y0 / static_cast<float>(sh);
        p.u1 = x1 / static_cast<float>(sw);
        p.v1 = y1 / static_cast<float>(sh);
        dst.push_back(p);
    };

    for (const auto &pi : plan.normal_items)
        prep_one(pi, normal_prep);
    if (plan.has_protected) {
        for (const auto &pi : plan.protected_items)
            prep_one(pi, protected_prep);
    }

    set_compositor_capturing_base(false);

    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    const gs_cull_mode prev_cull = gs_get_cull_mode();
    gs_set_cull_mode(GS_NEITHER);

    // 2) Single-pass base_rt (all normal items back-to-front)
    gs_texrender_reset(base);
    if (!gs_texrender_begin(base, canvas_w, canvas_h)) {
        gs_set_cull_mode(prev_cull);
        return false;
    }
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, static_cast<float>(canvas_w), 0.0f, static_cast<float>(canvas_h), -100.0f, 100.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    for (const auto &prep : normal_prep) {
        const PlannedItem &pi = *prep.pi;
        const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
        gs_matrix_push();
        gs_matrix_mul(&pi.world_draw);
        gs_effect_set_texture(pItemTex, prep.tex);
        gs_effect_set_vec4(pCropRect, &crop_rect);
        gs_effect_set_float(pItemExp, pi.policy.exposure_gain);
        gs_effect_set_float(pItemSat, pi.policy.saturation_gain);
        gs_effect_set_vec3(pItemTint, &pi.policy.tint);
        gs_effect_set_float(pItemMatch, pi.policy.color_match_override > 0.0f ? pi.policy.color_match_override : 0.0f);
        gs_effect_set_int(pUseRef, (use_color_ref && color_ref_tex) ? 1 : 0);
        gs_effect_set_texture(pColorRef, color_ref_tex ? color_ref_tex : prep.tex);
        while (gs_effect_loop(comp_fx, "ItemDraw"))
            gs_draw_quadf(prep.tex, 0, prep.x1 - prep.x0, prep.y1 - prep.y0);
        gs_matrix_pop();
    }
    gs_blend_state_pop();
    gs_texrender_end(base);

    // 3) Single-pass coverage_rt (packed 4-channel: subj, rim, recv_light, reactive)
    gs_texrender_reset(cov);
    if (!gs_texrender_begin(cov, canvas_w, canvas_h)) {
        gs_set_cull_mode(prev_cull);
        return false;
    }
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, static_cast<float>(canvas_w), 0.0f, static_cast<float>(canvas_h), -100.0f, 100.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    for (const auto &prep : normal_prep) {
        const PlannedItem &pi = *prep.pi;
        const float w_item = prep.x1 - prep.x0;
        const float h_item = prep.y1 - prep.y0;
        const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
        const float w_subj = pi.is_subject ? 1.0f : 0.0f;
        const float w_rim = pi.is_subject ? 1.0f : 0.0f;
        const float w_light = pi.policy.receive_light;
        const float w_react = (pi.policy.reactive_override >= 0.0f)
                                  ? pi.policy.reactive_override
                                  : ((pi.is_subject || reactive_bg) ? 1.0f : 0.0f);
        const vec4 cw = {w_subj, w_rim, w_light, w_react};

        gs_matrix_push();
        gs_matrix_mul(&pi.world_draw);

        if (w_react >= 0.999f) {
            gs_blend_function_separate(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
            gs_effect_set_texture(pItemTex, prep.tex);
            gs_effect_set_vec4(pCropRect, &crop_rect);
            gs_effect_set_vec4(pClampRect, &crop_rect);
            gs_effect_set_vec4(pCovW, &cw);
            gs_effect_set_int(pBorderClamp, 0);
            while (gs_effect_loop(comp_fx, "ItemCoverage"))
                gs_draw_quadf(prep.tex, 0, w_item, h_item);
        } else {
            // Cut pass (alpha = 1 on item silhouette, clears underlying weights), then add pass.
            const vec4 cut_w = {0.0f, 0.0f, 0.0f, 1.0f};
            gs_blend_function(GS_BLEND_ZERO, GS_BLEND_INVSRCALPHA);
            gs_effect_set_texture(pItemTex, prep.tex);
            gs_effect_set_vec4(pCropRect, &crop_rect);
            gs_effect_set_vec4(pClampRect, &crop_rect);
            gs_effect_set_vec4(pCovW, &cut_w);
            gs_effect_set_int(pBorderClamp, 0);
            while (gs_effect_loop(comp_fx, "ItemCoverage"))
                gs_draw_quadf(prep.tex, 0, w_item, h_item);

            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
            gs_effect_set_texture(pItemTex, prep.tex);
            gs_effect_set_vec4(pCropRect, &crop_rect);
            gs_effect_set_vec4(pClampRect, &crop_rect);
            gs_effect_set_vec4(pCovW, &cw);
            gs_effect_set_int(pBorderClamp, 0);
            while (gs_effect_loop(comp_fx, "ItemCoverage"))
                gs_draw_quadf(prep.tex, 0, w_item, h_item);
        }

        // Ignore Source Borders: extrude G channel only with MAX blend and UV border clamp.
        const bool pad_rim = rim_ignore_borders && pi.is_subject && (rim_reach_x > 0.0f || rim_reach_y > 0.0f);
        if (pad_rim) {
            const float pad_px_x = rim_reach_x * static_cast<float>(prep.sw) * 1.15f + 2.0f;
            const float pad_px_y = rim_reach_y * static_cast<float>(prep.sh) * 1.15f + 2.0f;
            const float pad_u = pad_px_x / static_cast<float>(prep.sw);
            const float pad_v = pad_px_y / static_cast<float>(prep.sh);
            const vec4 ext_crop = {prep.u0 - pad_u, prep.v0 - pad_v, prep.u1 + pad_u, prep.v1 + pad_v};

            gs_enable_color(false, true, false, false);
            gs_blend_op(GS_BLEND_OP_MAX);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
            gs_matrix_push();
            gs_matrix_translate3f(-pad_px_x, -pad_px_y, 0.0f);
            gs_effect_set_texture(pItemTex, prep.tex);
            gs_effect_set_vec4(pCropRect, &ext_crop);
            gs_effect_set_vec4(pClampRect, &crop_rect);
            gs_effect_set_vec4(pCovW, &cw);
            gs_effect_set_int(pBorderClamp, 1);
            while (gs_effect_loop(comp_fx, "ItemCoverage"))
                gs_draw_quadf(prep.tex, 0, w_item + 2.0f * pad_px_x, h_item + 2.0f * pad_px_y);
            gs_matrix_pop();
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_enable_color(true, true, true, true);
        }

        gs_matrix_pop();
    }
    gs_blend_state_pop();
    gs_texrender_end(cov);

    // 3b) On-demand aux_policy_rt (R=send_screen, G=recv_rays, B=recv_screen, A=protected_spill)
    if (plan.has_aux_policy) {
        gs_texrender_t *aux = ensure_target(aux_policy_rt, GS_RGBA);
        if (aux) {
            gs_texrender_reset(aux);
            if (gs_texrender_begin(aux, canvas_w, canvas_h)) {
                const vec4 aux_clear = {1.0f, 1.0f, 1.0f, 0.0f};
                gs_clear(GS_CLEAR_COLOR, &aux_clear, 0.0f, 0);
                gs_ortho(0.0f, static_cast<float>(canvas_w), 0.0f, static_cast<float>(canvas_h), -100.0f, 100.0f);
                gs_blend_state_push();
                gs_enable_blending(true);
                gs_blend_op(GS_BLEND_OP_ADD);
                for (const auto &prep : normal_prep) {
                    const PlannedItem &pi = *prep.pi;
                    const float w_item = prep.x1 - prep.x0;
                    const float h_item = prep.y1 - prep.y0;
                    const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
                    const vec4 cut_w = {1.0f, 1.0f, 1.0f, 0.0f};
                    const vec4 add_w = {pi.policy.produce_screen, pi.policy.receive_rays,
                                        pi.policy.receive_screen, 0.0f};
                    gs_matrix_push();
                    gs_matrix_mul(&pi.world_draw);
                    gs_enable_color(true, true, true, false);
                    gs_blend_function(GS_BLEND_ZERO, GS_BLEND_INVSRCALPHA);
                    gs_effect_set_texture(pItemTex, prep.tex);
                    gs_effect_set_vec4(pCropRect, &crop_rect);
                    gs_effect_set_vec4(pCovW, &cut_w);
                    while (gs_effect_loop(comp_fx, "ItemAuxPolicy"))
                        gs_draw_quadf(prep.tex, 0, w_item, h_item);

                    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
                    gs_effect_set_texture(pItemTex, prep.tex);
                    gs_effect_set_vec4(pCropRect, &crop_rect);
                    gs_effect_set_vec4(pCovW, &add_w);
                    while (gs_effect_loop(comp_fx, "ItemAuxPolicy"))
                        gs_draw_quadf(prep.tex, 0, w_item, h_item);
                    gs_matrix_pop();
                }
                if (plan.has_protected) {
                    gs_enable_color(false, false, false, true);
                    gs_blend_op(GS_BLEND_OP_MAX);
                    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
                    for (const auto &prep : protected_prep) {
                        const PlannedItem &pi = *prep.pi;
                        if (pi.policy.receive_spill <= 0.0f)
                            continue;
                        const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
                        const vec4 sp_w = {0.0f, 0.0f, 0.0f, pi.policy.receive_spill};
                        gs_matrix_push();
                        gs_matrix_mul(&pi.world_draw);
                        gs_effect_set_texture(pItemTex, prep.tex);
                        gs_effect_set_vec4(pCropRect, &crop_rect);
                        gs_effect_set_vec4(pCovW, &sp_w);
                        while (gs_effect_loop(comp_fx, "ItemAuxPolicy"))
                            gs_draw_quadf(prep.tex, 0, prep.x1 - prep.x0, prep.y1 - prep.y0);
                        gs_matrix_pop();
                    }
                    gs_blend_op(GS_BLEND_OP_ADD);
                }
                gs_enable_color(true, true, true, true);
                gs_blend_state_pop();
                gs_texrender_end(aux);
            }
        }
    }

    // 4) Single-pass bg_ref_rt (112x64 background-only color match reference)
    constexpr uint32_t kBgW = 112;
    constexpr uint32_t kBgH = 64;
    if (plan.has_subjects) {
        gs_texrender_t *bg = ensure_target(bg_ref_rt, GS_RGBA);
        if (bg) {
            gs_texrender_reset(bg);
            if (gs_texrender_begin(bg, kBgW, kBgH)) {
                gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
                gs_ortho(0.0f, static_cast<float>(canvas_w), 0.0f, static_cast<float>(canvas_h), -100.0f, 100.0f);
                gs_blend_state_push();
                gs_enable_blending(true);
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
                const vec3 white = {1.0f, 1.0f, 1.0f};
                for (const auto &prep : normal_prep) {
                    const PlannedItem &pi = *prep.pi;
                    if (pi.is_subject)
                        continue;
                    const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
                    gs_matrix_push();
                    gs_matrix_mul(&pi.world_draw);
                    gs_effect_set_texture(pItemTex, prep.tex);
                    gs_effect_set_vec4(pCropRect, &crop_rect);
                    gs_effect_set_float(pItemExp, 1.0f);
                    gs_effect_set_float(pItemSat, 1.0f);
                    gs_effect_set_vec3(pItemTint, &white);
                    gs_effect_set_float(pItemMatch, 0.0f);
                    gs_effect_set_int(pUseRef, 0);
                    gs_effect_set_texture(pColorRef, prep.tex);
                    while (gs_effect_loop(comp_fx, "ItemDraw"))
                        gs_draw_quadf(prep.tex, 0, prep.x1 - prep.x0, prep.y1 - prep.y0);
                    gs_matrix_pop();
                }
                gs_blend_state_pop();
                gs_texrender_end(bg);
            }
        }
    }

    // 5) Single-pass protected_rt (excluded HUD / chat / alerts untouched by lighting/bloom)
    if (plan.has_protected) {
        gs_texrender_t *pr = ensure_target(protected_rt, fmt);
        if (pr) {
            gs_texrender_reset(pr);
            if (gs_texrender_begin(pr, canvas_w, canvas_h)) {
                gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
                gs_ortho(0.0f, static_cast<float>(canvas_w), 0.0f, static_cast<float>(canvas_h), -100.0f, 100.0f);
                gs_blend_state_push();
                gs_enable_blending(true);
                gs_blend_op(GS_BLEND_OP_ADD);
                gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
                for (const auto &prep : protected_prep) {
                    const PlannedItem &pi = *prep.pi;
                    const vec4 crop_rect = {prep.u0, prep.v0, prep.u1, prep.v1};
                    gs_matrix_push();
                    gs_matrix_mul(&pi.world_draw);
                    gs_effect_set_texture(pItemTex, prep.tex);
                    gs_effect_set_vec4(pCropRect, &crop_rect);
                    gs_effect_set_float(pItemExp, pi.policy.exposure_gain);
                    gs_effect_set_float(pItemSat, pi.policy.saturation_gain);
                    gs_effect_set_vec3(pItemTint, &pi.policy.tint);
                    gs_effect_set_float(pItemMatch, pi.policy.color_match_override > 0.0f ? pi.policy.color_match_override : 0.0f);
                    gs_effect_set_int(pUseRef, (use_color_ref && color_ref_tex) ? 1 : 0);
                    gs_effect_set_texture(pColorRef, color_ref_tex ? color_ref_tex : prep.tex);
                    while (gs_effect_loop(comp_fx, "ItemDraw"))
                        gs_draw_quadf(prep.tex, 0, prep.x1 - prep.x0, prep.y1 - prep.y0);
                    gs_matrix_pop();
                }
                gs_blend_state_pop();
                gs_texrender_end(pr);
            }
        }
    }

    gs_set_cull_mode(prev_cull);
    return true;
}

} // namespace plexus::glow
