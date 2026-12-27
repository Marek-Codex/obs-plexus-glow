#pragma once

#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/vec2.h>
#include <graphics/vec3.h>
#include <graphics/vec4.h>
#include "glow_ffi.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace plexus::glow {

// Canonical OBS source / filter IDs (shared across all translation units).
constexpr const char *kCompositorFilterId = "plexus_glow_compositor_filter";
constexpr const char *kSceneLightSourceId = "plexus_glow_light_source";
constexpr const char *kAtmosphereSourceId = "plexus_glow_atmosphere_source";
constexpr const char *kControlsFilterId   = "plexus_glow_controls_filter";

inline void fx_set_int(gs_effect_t *fx, const char *n, int v)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_int(p, v);
}
inline void fx_set_float(gs_effect_t *fx, const char *n, float v)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_float(p, v);
}
inline void fx_set_vec2(gs_effect_t *fx, const char *n, float x, float y)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec2 v = {x, y};
        gs_effect_set_vec2(p, &v);
    }
}
inline void fx_set_vec3(gs_effect_t *fx, const char *n, const float rgb[3])
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec3 v;
        vec3_set(&v, rgb[0], rgb[1], rgb[2]);
        gs_effect_set_vec3(p, &v);
    }
}
inline void fx_set_vec4(gs_effect_t *fx, const char *n, const float q[4])
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
        vec4 v = {q[0], q[1], q[2], q[3]};
        gs_effect_set_vec4(p, &v);
    }
}
inline void fx_set_tex(gs_effect_t *fx, const char *n, gs_texture_t *t, gs_texture_t *fb)
{
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
        gs_effect_set_texture(p, t ? t : fb);
}

enum gs_color_format pick_target_format(enum gs_color_space cs);
bool is_srgb_space(enum gs_color_space cs);

gs_texrender_t *ensure_target(gs_texrender_t *&slot, enum gs_color_format fmt);
void destroy_target(gs_texrender_t *&slot);
gs_effect_t *load_effect_checked(const char *rel_path);

bool capture_filter_input(obs_source_t *filter_src, gs_texrender_t *&input_slot,
                          uint32_t w, uint32_t h, enum gs_color_format fmt,
                          enum gs_color_space space);

// Resolves a source by UUID first (rename-proof!), falling back to display name.
// Caller owns the returned obs_source_t* reference (release with obs_source_release).
obs_source_t *resolve_source_by_name_or_uuid(const std::string &name,
                                             const std::string &uuid,
                                             std::string *out_uuid = nullptr,
                                             std::string *out_name = nullptr);

bool render_external_source_safe(obs_source_t *self_source, const std::string &name,
                                 const std::string &uuid,
                                 gs_texrender_t *&slot, uint32_t out_w, uint32_t out_h,
                                 enum gs_color_format fmt, enum gs_color_space space, gs_texture_t **out_tex,
                                 std::string *out_resolved_uuid = nullptr,
                                 std::string *out_resolved_name = nullptr);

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

// Lock-free 3-band audio DSP metering helper with auto-recovery & 120ms silence timeout.
// Attachment lifecycle is managed strictly on video_tick / destroy.
struct AudioMeterState {
    obs_weak_source_t *weak = nullptr;
    std::string attached_name;
    std::string attached_uuid;
    bool attached = false;

    std::mutex dsp_mutex;
    GlowAudioAnalyzer *analyzer = nullptr;

    std::atomic<uint64_t> last_callback_ns{0};
    std::atomic<float> block_rms{0.0f};
    std::atomic<float> block_peak{0.0f};
    std::atomic<float> block_bass{0.0f};
    std::atomic<float> block_mid{0.0f};
    std::atomic<float> block_treble{0.0f};
    std::atomic<float> block_beat{0.0f};

    std::atomic<float> smooth_rms{0.0f};
    std::atomic<float> smooth_peak{0.0f};
    std::atomic<float> smooth_bass{0.0f};
    std::atomic<float> smooth_mid{0.0f};
    std::atomic<float> smooth_treble{0.0f};
    std::atomic<float> smooth_beat{0.0f};

    void update_attachment(const std::string &desired_name, const std::string &desired_uuid,
                           std::string *out_resolved_uuid = nullptr,
                           std::string *out_resolved_name = nullptr);
    void tick_smooth(float dt_sec);
    void detach();
};

// Utility to check whether a scene item is visible or currently running a hide transition.
bool sceneitem_visible_or_hiding(obs_sceneitem_t *item);

// Returns a stable unique key for a sceneitem:
// - Root scene: "subject_<id>" (100% backward-compatible with v1.0.0)
// - Nested group: "subject_grp_<uuid_or_name>_<id>" (prevents ID collisions across groups)
std::string subject_setting_key_qualified(obs_scene_t *scene, obs_sceneitem_t *item,
                                          bool is_root_scene);

// Checks if `src` is a Plexus Glow scene metadata source (Light or Atmosphere).
bool is_glow_light_source(obs_source_t *src);
bool is_glow_atmosphere_source(obs_source_t *src);

// Monotonic animation clock in seconds.
double glow_animation_seconds();

// IEEE-754 binary16 (half float) to single-precision float conversion (for GS_RGBA16F readbacks).
float half_to_float(uint16_t h);

} // namespace plexus::glow
