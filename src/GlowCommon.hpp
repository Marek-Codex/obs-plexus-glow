#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/vec2.h>
#include <graphics/vec3.h>
#include <graphics/vec4.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace plexus::glow {

enum gs_color_format pick_target_format(enum gs_color_space cs);
bool is_srgb_space(enum gs_color_space cs);

gs_texrender_t *ensure_target(gs_texrender_t *&slot, enum gs_color_format fmt);
void destroy_target(gs_texrender_t *&slot);
gs_effect_t *load_effect_checked(const char *rel_path);

bool capture_filter_input(obs_source_t *filter_src, gs_texrender_t *&input_slot,
                          uint32_t w, uint32_t h, enum gs_color_format fmt);

bool render_external_source_safe(obs_source_t *self_source, const std::string &name,
                                 gs_texrender_t *&slot, uint32_t out_w, uint32_t out_h,
                                 enum gs_color_format fmt, gs_texture_t **out_tex,
                                 uint32_t *out_src_w = nullptr, uint32_t *out_src_h = nullptr);

bool source_tree_contains(obs_source_t *root, obs_source_t *needle);

void add_video_source_entries(obs_property_t *list, bool include_blank = true,
                              const char *blank_label = "Off");
void add_audio_source_entries(obs_property_t *list, bool include_blank = true,
                              const char *blank_label = "Off");

// OBS color properties store ABGR (0xAABBGGRR).
uint32_t argb_to_obs_abgr(uint32_t argb);
void obs_abgr_to_rgb_floats(uint32_t abgr, float out_rgb[3]);
void obs_abgr_to_vec3(uint32_t abgr, vec3 &out);
vec4 obs_abgr_to_vec4_with_alpha(uint32_t abgr, float alpha_01);

// Thread-local recursion guards and compositor capture flags.
bool active_render_contains(obs_source_t *src);
void active_render_insert(obs_source_t *src);
void active_render_erase(obs_source_t *src);

struct ActiveRenderGuard {
    obs_source_t *src = nullptr;
    explicit ActiveRenderGuard(obs_source_t *s) : src(s)
    {
        if (src)
            active_render_insert(src);
    }
    ~ActiveRenderGuard()
    {
        if (src)
            active_render_erase(src);
    }
    ActiveRenderGuard(const ActiveRenderGuard &) = delete;
    ActiveRenderGuard &operator=(const ActiveRenderGuard &) = delete;
};

// True while a Plexus Glow Compositor is capturing the base scene layers
// (causes Plexus Atmosphere sources to defer rendering into the 3D depth pipeline).
void set_compositor_capturing_base(bool active);
bool is_compositor_capturing_base();

// Lock-free audio metering helper (attachment managed strictly on video_tick / destroy).
struct AudioMeterState {
    obs_weak_source_t *weak = nullptr;
    std::string attached_name;
    bool attached = false;
    std::atomic<float> block_rms{0.0f};
    std::atomic<float> block_peak{0.0f};
    std::atomic<float> smooth_rms{0.0f};
    std::atomic<float> smooth_peak{0.0f};

    void update_attachment(const std::string &desired_name);
    void tick_smooth(float dt_sec);
    void detach();
};

// Utility to check whether a scene item is visible or currently running a hide transition.
bool sceneitem_visible_or_hiding(obs_sceneitem_t *item);

// Returns a stable unique key for a sceneitem (e.g. "subject_<id>").
std::string subject_setting_key(obs_sceneitem_t *item);

// Checks if `src` is a Plexus Glow scene metadata source (Light or Atmosphere).
bool is_glow_light_source(obs_source_t *src);
bool is_glow_atmosphere_source(obs_source_t *src);

// Monotonic animation clock in seconds.
double glow_animation_seconds();

// IEEE-754 binary16 (half float) to single-precision float conversion (for GS_RGBA16F readbacks).
float half_to_float(uint16_t h);

} // namespace plexus::glow
