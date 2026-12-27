#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/matrix4.h>

#include "SourceControlsFilter.hpp"
#include "SceneLightSource.hpp"

#include <string>
#include <unordered_set>
#include <vector>

namespace plexus::glow {

struct PlannedItem {
    obs_sceneitem_t *item = nullptr; // retained ref until plan.release()
    obs_source_t *source = nullptr;  // borrowed from item
    matrix4 world_draw{};
    obs_sceneitem_crop crop{};
    SourcePolicy policy{};
    bool is_subject = false;
};

struct ScenePlan {
    std::vector<PlannedItem> normal_items;    // background + subjects in back-to-front draw order
    std::vector<PlannedItem> protected_items; // excluded HUD / chat / alerts
    bool has_subjects = false;
    bool has_protected = false;
    bool has_aux_policy = false;

    void release();
};

// Builds a flattened back-to-front plan across `scene` (recursing into OBS Groups
// with accumulated world transforms and composed Plexus Glow Controls policies).
void build_scene_plan(obs_scene_t *scene,
                      const std::unordered_set<std::string> &subject_keys,
                      ScenePlan &out);

// Captures base scene, packed 4-channel coverage_rt (subj, rim, recv_light, reactive),
// optional aux_policy_rt (send_screen, recv_rays, recv_screen, protected_spill),
// optional protected_rt, and optional 112x64 background color-reference rt.
bool capture_scene_layers(const ScenePlan &plan,
                          gs_effect_t *comp_fx,
                          uint32_t canvas_w,
                          uint32_t canvas_h,
                          enum gs_color_format fmt,
                          enum gs_color_space space,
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
                          std::vector<gs_texrender_t *> &item_scratch_pool);

} // namespace plexus::glow
