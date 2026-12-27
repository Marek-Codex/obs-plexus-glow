#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/vec2.h>
#include "glow_ffi.h"

namespace plexus::glow {

constexpr size_t kMaxSceneLights = 3;

struct ResolvedSceneLight {
    bool present = false;
    obs_source_t *source = nullptr; // borrowed during render frame only
    float center_x_uv = 0.5f;
    float center_y_uv = 0.35f;
    float radius_norm = 0.5f;
    float direction_deg = 0.0f;
    GlowSpotlightInput input{};
    // Canopy params
    GlowCanopyParams canopy_params{};
    float leaf_softness = 0.42f;
    float leaf_depth = 0.60f;
    float leaf_speed = 0.2f;
    float leaf_sway = 0.3f;
    float leaf_shimmer = 0.3f;
    float leaf_variation = 0.25f;
    float leaf_shadow_level = 0.48f;
    float leaf_edge_amount = 0.3f;
    float canopy_scale = 0.9f;
    float canopy_rotation_deg = 119.0f;
    // Custom image gobo (graphics-thread owned by the light source)
    int custom_gobo_style = 0; // 0=CookieMask, 1=ShadowSilhouette, 2=StainedGlass
    gs_texture_t *custom_gobo_tex = nullptr;
};

// Recursively scans scene (and nested OBS Groups) for up to kMaxSceneLights visible Plexus Scene Lights
// (topmost in OBS Sources list is out_lights[0] = Primary Key Light).
size_t resolve_scene_lights(obs_scene_t *scene, uint32_t canvas_w, uint32_t canvas_h,
                            float subject_depth, float shadow_amount, bool shadow_follow,
                            float shadow_scale, float shadow_distance, float shadow_angle_deg,
                            float shadow_softness, ResolvedSceneLight out_lights[kMaxSceneLights]);

// Renders the procedural foliage canopy into a 512x512 RGB texture (R=sharp, G=med, B=broad).
// Called from GlowCompositorFilter inside graphics context when light_mode == GLOW_LIGHT_CANOPY.
gs_texture_t *ensure_canopy_texture(gs_effect_t *canopy_fx,
                                    const ResolvedSceneLight &light,
                                    double time_sec);

void shutdown_canopy_gpu();

} // namespace plexus::glow

void register_plexus_glow_light_source();
