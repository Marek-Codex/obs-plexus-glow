#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include "glow_ffi.h"
#include "SceneLightSource.hpp"

#include <vector>

namespace plexus::glow {

struct AtmosphereRenderCtx {
    gs_effect_t *atmo_fx = nullptr;
    gs_texture_t *coverage_tex = nullptr;
    gs_texture_t *scene_tex = nullptr;
    uint32_t canvas_w = 1280;
    uint32_t canvas_h = 720;
    float subject_plane_scale = 0.82f;
    bool has_subject = false;
    bool scene_is_srgb = true;
    bool encode_output = false; // true when drawing directly onto an sRGB canvas
    const ResolvedSceneLight *light = nullptr;
    const float *subject_grid_80x45 = nullptr;
    bool has_subject_grid = false;
    float audio_boost = 1.0f;
    float audio_flash = 0.0f;
};

// Writes a particle type's full recipe (shape, motion, colour, ...) into source settings.
// Setting "atmo_mode" alone is not enough: the other settings keep their previous values.
void apply_atmosphere_mode_settings(int mode, obs_data_t *settings);

// Called by GlowCompositorFilter to render all active Plexus Atmosphere sources in the scene.
bool render_scene_atmosphere(obs_scene_t *scene,
                             const AtmosphereRenderCtx &ctx,
                             gs_texrender_t *&out_atmo_rt,
                             gs_texrender_t *&out_light_rt,
                             bool *out_has_cast_light,
                             enum gs_color_format fmt);

bool scene_has_atmosphere(obs_scene_t *scene);
bool scene_atmosphere_needs_subject_grid(obs_scene_t *scene);
bool trigger_scene_atmosphere_burst(obs_scene_t *scene);

} // namespace plexus::glow

void register_plexus_glow_atmosphere_source();
