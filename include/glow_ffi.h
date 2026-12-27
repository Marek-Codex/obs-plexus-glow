#ifndef PLEXUS_GLOW_FFI_H
#define PLEXUS_GLOW_FFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Constants
 * ========================================================================= */

#define GLOW_MAX_PARTICLES       2048
#define GLOW_MAX_SPLASHES        256
#define GLOW_SUBJECT_GRID_W      80
#define GLOW_SUBJECT_GRID_H      45

/* Light / Gobo modes */
enum {
    GLOW_LIGHT_SPOTLIGHT    = 0,
    GLOW_LIGHT_WASH         = 1,
    GLOW_LIGHT_DIRECTIONAL  = 2,
    GLOW_LIGHT_CANOPY       = 3,
    GLOW_LIGHT_BLINDS       = 4,
    GLOW_LIGHT_CYBER_GRID   = 5,
    GLOW_LIGHT_CAUSTICS     = 6,
    GLOW_LIGHT_CUSTOM_GOBO  = 7,
};

/* Animated Light Behaviors (9 dynamic modes + Static) */
enum {
    GLOW_BEHAVIOR_NONE        = 0,
    GLOW_BEHAVIOR_CANDLE      = 1,
    GLOW_BEHAVIOR_FAULTY_NEON = 2,
    GLOW_BEHAVIOR_LIGHTNING   = 3,
    GLOW_BEHAVIOR_POLICE      = 4,
    GLOW_BEHAVIOR_BREATHING   = 5,
    GLOW_BEHAVIOR_TELEVISION  = 6,
    GLOW_BEHAVIOR_LIGHTHOUSE  = 7,
    GLOW_BEHAVIOR_TRAFFIC     = 8,
    GLOW_BEHAVIOR_AQUARIUM    = 9,
};

/* Rim styles */
enum {
    GLOW_RIM_ONE_SOFT   = 0,
    GLOW_RIM_TWO_SOFT   = 1,
    GLOW_RIM_ONE_SHARP  = 2,
    GLOW_RIM_TWO_SHARP  = 3,
    GLOW_RIM_HALO_360   = 4,
};

/* Screen effect modes */
enum {
    GLOW_SCREEN_NONE       = 0,
    GLOW_SCREEN_SOFT_LIGHT = 1,
    GLOW_SCREEN_DIFFUSION  = 2,
    GLOW_SCREEN_GLOW       = 3,
};

/* Atmosphere modes (11 presets) */
enum {
    GLOW_ATMO_DUST       = 0,
    GLOW_ATMO_FIREFLIES  = 1,
    GLOW_ATMO_RAIN       = 2,
    GLOW_ATMO_SNOW       = 3,
    GLOW_ATMO_EMBERS     = 4,
    GLOW_ATMO_SAKURA     = 5,
    GLOW_ATMO_HEARTS     = 6,
    GLOW_ATMO_STARS      = 7,
    GLOW_ATMO_BOKEH      = 8,
    GLOW_ATMO_CUSTOM     = 9,
    GLOW_ATMO_CATS       = 10,
};

/* Particle shapes (13 shapes) */
enum {
    GLOW_SHAPE_SOFT_DOT     = 0,
    GLOW_SHAPE_DUST_GRAIN   = 1,
    GLOW_SHAPE_SAKURA_PETAL = 2,
    GLOW_SHAPE_GLOW_ORB     = 3,
    GLOW_SHAPE_RAIN_STREAK  = 4,
    GLOW_SHAPE_SNOW_CLUMP   = 5,
    GLOW_SHAPE_HEART_SDF    = 6,
    GLOW_SHAPE_STAR_SDF     = 7,
    GLOW_SHAPE_CUSTOM       = 8,
    GLOW_SHAPE_EMBER_CINDER = 9,
    GLOW_SHAPE_BOKEH_DISC   = 10,
    GLOW_SHAPE_AIR_BUBBLE   = 11,
    GLOW_SHAPE_CAT_HEAD     = 12,
};

/* Motion styles */
enum {
    GLOW_MOTION_PRESET = -1,
    GLOW_MOTION_FLOAT  = 0,
    GLOW_MOTION_FALL   = 1,
    GLOW_MOTION_FLUTTER= 2,
    GLOW_MOTION_RISE   = 3,
    GLOW_MOTION_WANDER = 4,
    GLOW_MOTION_TUMBLE = 5,
};

/* Depth placement */
enum {
    GLOW_DEPTH_FULL      = 0,
    GLOW_DEPTH_BEHIND    = 1,
    GLOW_DEPTH_AROUND    = 2,
    GLOW_DEPTH_AT_PLANE  = 3,
    GLOW_DEPTH_IN_FRONT  = 4,
    GLOW_DEPTH_CUSTOM    = 5,
};

/* =========================================================================
 * Color & Tone
 * ========================================================================= */

typedef struct GlowToneInput {
    float global_exposure_ev;
    float subject_exposure_ev;
    float background_exposure_ev;
    float brightness;
    float contrast;
    float saturation;
    float vibrance;
    float tint_r;
    float tint_g;
    float tint_b;
    bool  has_subject;
} GlowToneInput;

typedef struct GlowToneUniforms {
    float brightness_curve[4];
    float contrast_curve[4];
    float darken_response[2];
    float tint_low[3];
    float tint_rise[3];
    float global_gain;
    float subject_gain;
    float background_gain;
    float saturation_gain;
    float vibrance;
    float brightness;
    float contrast;
    bool  is_white_tint;
    bool  is_neutral;
} GlowToneUniforms;

void glow_build_tone_uniforms(const GlowToneInput *input, GlowToneUniforms *out);

/* One moment of the storm clock shared by the Lightning light behavior and drawn bolts. */
typedef struct GlowLightningStrike {
    float pulse;
    float channel;
    float seed;
    float roll;
} GlowLightningStrike;

void glow_lightning_strike(double time_sec, float speed, float phase, GlowLightningStrike *out);
void glow_oklab_lerp_rgba(const float a[4], const float b[4], float t, float out[4]);
void glow_kelvin_to_srgb(float kelvin, float tint_gm, float out_rgb[3]);

/* =========================================================================
 * 3-Band Audio Crossover DSP & Beat Detection
 * ========================================================================= */

typedef struct GlowAudioBands {
    float rms;
    float peak;
    float bass;
    float mid;
    float treble;
    float beat;
} GlowAudioBands;

typedef struct GlowAudioAnalyzer GlowAudioAnalyzer;

GlowAudioAnalyzer *glow_audio_create(float sample_rate);
void               glow_audio_destroy(GlowAudioAnalyzer *a);
void               glow_audio_process_f32(GlowAudioAnalyzer *a, const float *samples, size_t count, float sample_rate);
void               glow_audio_silence(GlowAudioAnalyzer *a);
void               glow_audio_read_bands(const GlowAudioAnalyzer *a, GlowAudioBands *out);

/* =========================================================================
 * Reactive Smoothing
 * ========================================================================= */

typedef struct GlowReactiveParams {
    float   dt_sec;
    float   smoothing_0_100;
    float   audio_rms;
    float   audio_peak;
    float   audio_bass;
    float   audio_mid;
    float   audio_treble;
    float   audio_beat;
    float   audio_gain;
    int32_t band_mode;
} GlowReactiveParams;

typedef struct GlowReactiveTiming {
    float attack_alpha;
    float release_alpha;
    float exposure_up_alpha;
    float exposure_down_alpha;
    float audio_boost;
    float rim_audio_boost;
    float ambilight_audio_boost;
    float atmo_audio_boost;
    float audio_flash;
} GlowReactiveTiming;

void glow_compute_reactive_timing(const GlowReactiveParams *params, GlowReactiveTiming *out);

/* =========================================================================
 * Lighting, Rim & Dual-Kawase
 * ========================================================================= */

typedef struct GlowSpotlightInput {
    int32_t light_mode;
    float   canvas_w;
    float   canvas_h;
    float   center_x_uv;
    float   center_y_uv;
    float   radius_norm;
    float   direction_deg;
    float   tilt_deg;
    float   softness;
    float   falloff;
    float   brightness_ev;
    float   darkness;
    float   opacity;
    bool    surface_lighting;
    float   wash_intensity;
    int32_t wash_blend;
    float   coverage_full;
    float   light_color[3];
    float   edge_color[3];
    float   leaf_shadow_color[3];
    float   leaf_tint[3];
    float   subject_depth;
    float   shadow_amount;
    bool    shadow_follow;
    float   shadow_scale;
    float   shadow_distance;
    float   shadow_angle_deg;
    float   shadow_softness;
    float   gobo_scale;
    float   gobo_amount;
    float   slat_count;
    float   slat_open;
    float   slat_fan;
    float   caustic_speed;
    float   rays_amount;
    float   rays_width;
    float   rays_detail;
    float   rays_speed;
    float   rays_drift;
    float   rays_opposing;
    float   rays_fading;
    int32_t behavior_mode;
    float   behavior_speed;
    float   behavior_amount;
    float   behavior_phase;
    double  time_sec;
} GlowSpotlightInput;

typedef struct GlowSpotlightUniforms {
    int32_t light_mode;
    int32_t gobo_mode;
    float   subject_plane_scale;
    float   emitter_uv[2];
    float   position_uv[2];
    float   axis[3];
    float   height;
    float   light_travel[2];
    float   size;
    float   softness;
    float   falloff;
    float   brightness_ev;
    float   darkness;
    float   light_energy;
    float   surface_opacity;
    float   light_opacity;
    float   wash_intensity;
    int32_t wash_blend;
    float   coverage_full;
    float   light_color_lin[3];
    float   edge_color_lin[3];
    float   leaf_shadow_color_lin[3];
    float   leaf_tint_lin[3];
    float   shadow_amount;
    float   shadow_follow;
    float   shadow_scale;
    float   shadow_offset[2];
    float   shadow_softness;
    float   shadow_blur_sigma;
    float   gobo_scale;
    float   gobo_amount;
    float   slat_count;
    float   slat_open;
    float   slat_fan;
    float   caustic_time;
    float   rays_amount;
    float   rays_width;
    float   rays_detail;
    float   rays_time;
    float   rays_drift;
    float   rays_opposing;
    float   rays_fading;
} GlowSpotlightUniforms;

void glow_build_spotlight_uniforms(const GlowSpotlightInput *input, GlowSpotlightUniforms *out);

typedef struct GlowRimInput {
    float   manual_angle_deg;
    float   linked_angle_deg;
    bool    has_link;
    float   link_weight;
    float   rim_size;
    float   canvas_w;
    float   canvas_h;
    int32_t rim_style;
} GlowRimInput;

typedef struct GlowRimUniforms {
    float effective_angle_deg;
    float axis_single[2];
    float axis_left[2];
    float axis_right[2];
    float reach_x;
    float reach_y;
} GlowRimUniforms;

void glow_build_rim_uniforms(const GlowRimInput *input, GlowRimUniforms *out);

typedef struct GlowKawasePlan {
    int32_t  levels;
    uint32_t widths[4];
    uint32_t heights[4];
    float    weights[4];
    float    spread_offset;
} GlowKawasePlan;

void glow_plan_kawase(uint32_t base_w, uint32_t base_h, float spread_radius, GlowKawasePlan *out);

/* =========================================================================
 * Procedural Foliage Canopy Mesh
 * ========================================================================= */

typedef struct GlowCanopyParams {
    float    coverage;
    float    curve;
    float    forks;
    float    clumping;
    float    leaf_size;
    uint32_t seed;
} GlowCanopyParams;

typedef struct GlowCanopyMesh GlowCanopyMesh;

void glow_canopy_preset(int32_t preset_id, GlowCanopyParams *out,
                        float *softness_out, float *depth_out,
                        float *scale_out, float *rotation_out);
uint32_t glow_canopy_shuffle_seed(uint32_t seed);

GlowCanopyMesh *glow_canopy_generate(const GlowCanopyParams *params);
size_t          glow_canopy_vertex_count(const GlowCanopyMesh *mesh);
size_t          glow_canopy_index_count(const GlowCanopyMesh *mesh);
/* points is 16-byte stride (4 floats per vertex matching libobs struct vec3). */
const float    *glow_canopy_points_ptr(const GlowCanopyMesh *mesh);
const float    *glow_canopy_shape_ptr(const GlowCanopyMesh *mesh);
const float    *glow_canopy_motion_ptr(const GlowCanopyMesh *mesh);
const uint32_t *glow_canopy_indices_ptr(const GlowCanopyMesh *mesh);
void            glow_canopy_free(GlowCanopyMesh *mesh);

/* =========================================================================
 * 3D Depth-Participating Particle Engine
 * ========================================================================= */

typedef struct GlowParticleSettings {
    int32_t  mode;
    int32_t  shape;
    int32_t  count;
    float    size;
    float    size_variation;
    float    opacity;
    float    body_opacity;
    float    emission;
    float    color_rgb[3];
    float    end_color_rgb[3];
    bool     cool_to_ash;
    bool     cool_glow;
    float    fade_timing;
    bool     blink_enabled;
    float    blink_rhythm;
    float    pulse;

    /* Placement & Depth */
    int32_t  area_mode;          /* 0=FullScene, 1=SpawnBox, 2=ClipBox */
    float    area_x0, area_y0, area_x1, area_y1; /* in 1920x1080 ref space */
    float    area_concentration;
    float    area_feather;
    int32_t  depth_placement;
    float    near_depth;
    float    far_depth;
    float    subject_plane_scale;

    /* Movement */
    int32_t  motion_style;       /* GLOW_MOTION_* */
    float    time_scale;
    float    fall_speed;
    float    rise_speed;
    float    lift_strength;
    float    drift_speed;
    float    direction_deg;
    float    turbulence;
    float    swirl_size;
    float    wander;

    /* Subject interaction */
    float    avoid_subject;
    float    subject_bounce;
    int32_t  bounce_end;         /* 0=FadeOut, 1=FallOffScreen */
    float    subject_knock;
    float    rain_splashes;
    float    splash_size;
    float    impact_width;
    float    splash_variation;

    /* Playback & Sprite count */
    int32_t  playback_mode;      /* 0=Continuous, 1=OneShotBurst */
    float    burst_duration;
    uint32_t seed;
    int32_t  custom_image_count;
} GlowParticleSettings;

typedef struct GlowParticleVertex {
    float pos[4];       /* corner.xy, 0, 0 (16-byte stride for libobs vec3) */
    float motion[4];    /* cx, cy, vx, vy */
    float identity[4];  /* sx, sy, grain, plane */
    float state[4];     /* opacity, pulse, tint_or_bank, spin_angle */
    float extra[4];     /* id, heat, sprite_idx, shape_var */
} GlowParticleVertex;

typedef struct GlowSplashVertex {
    float pos[4];        /* corner.xy, 0, 0 (16-byte stride for libobs vec3) */
    float origin_age[4]; /* ox, oy, age, strength */
    float normal_vel[4]; /* nx, ny, ivx, ivy */
    float meta[4];       /* id, plane, size, 0 */
} GlowSplashVertex;

typedef struct GlowParticleSystem GlowParticleSystem;

GlowParticleSystem *glow_particles_create(uint32_t seed);
void                glow_particles_destroy(GlowParticleSystem *sys);
void                glow_particles_trigger_burst(GlowParticleSystem *sys);
void                glow_particles_reset(GlowParticleSystem *sys, const GlowParticleSettings *s);
void                glow_particles_step(GlowParticleSystem *sys,
                                        const GlowParticleSettings *s,
                                        float dt_sec,
                                        const float *subject_grid_80x45,
                                        bool has_subject_grid);
size_t              glow_particles_active_count(const GlowParticleSystem *sys);
size_t              glow_particles_splash_count(const GlowParticleSystem *sys);
size_t              glow_particles_export_quads(const GlowParticleSystem *sys,
                                                const GlowParticleSettings *s,
                                                GlowParticleVertex *out_verts,
                                                size_t max_verts);
size_t              glow_particles_export_splashes(const GlowParticleSystem *sys,
                                                   GlowSplashVertex *out_verts,
                                                   size_t max_verts);
void                glow_particles_save_link(const GlowParticleSystem *sys, const char *link_name);
bool                glow_particles_load_link(GlowParticleSystem *sys, const char *link_name);

/* =========================================================================
 * Presets (10 Compositor, 8 Light, 11 Atmosphere Modes)
 * ========================================================================= */

typedef struct GlowCompositorPresetOut {
    const char *name;
    float       subject_depth;
    int32_t     screen_mode;
    float       screen_intensity;
    float       screen_opacity;
    float       screen_spread;
    float       screen_threshold;
    float       screen_contrast;
    float       light_wrap;
    float       exposure_ev;
    float       subject_exposure_ev;
    float       background_exposure_ev;
    float       brightness;
    float       contrast;
    float       saturation;
    float       vibrance;
    uint32_t    tint_argb;
    float       color_match;
    bool        rim_enabled;
    int32_t     rim_style;
    float       rim_angle_deg;
    float       rim_size;
    float       rim_opacity;
    float       rim_brightness;
    float       rim_source_color;
    uint32_t    rim_color_argb;
    int32_t     rim_blend;
    bool        shadow_enabled;
    float       shadow_opacity;
    float       shadow_softness;
    float       shadow_distance;
    float       shadow_angle_deg;
    float       reactive_strength;
    bool        reactive_background;
    bool        follow_brightness;
    float       audio_boost;
} GlowCompositorPresetOut;

typedef struct GlowLightPresetOut {
    const char *name;
    int32_t     light_mode;
    uint32_t    color_argb;
    uint32_t    edge_color_argb;
    uint32_t    leaf_shadow_color_argb;
    uint32_t    leaf_tint_argb;
    float       brightness_ev;
    float       darkness;
    float       softness;
    float       tilt_deg;
    float       falloff;
    float       wash_intensity;
    int32_t     wash_blend;
    float       coverage_full;
    float       opacity;
    float       gobo_scale;
    float       gobo_amount;
    float       slat_count;
    float       slat_open;
    float       slat_fan;
    float       rays_amount;
    float       rays_width;
    float       rays_detail;
    float       rays_speed;
} GlowLightPresetOut;

typedef struct GlowAtmosphereModeOut {
    const char *name;
    int32_t     shape;
    int32_t     count;
    float       size;
    float       size_variation;
    float       opacity;
    float       body_opacity;
    float       emission;
    uint32_t    color_argb;
    uint32_t    end_color_argb;
    bool        cool_to_ash;
    bool        cool_glow;
    bool        blink_enabled;
    float       blink_rhythm;
    float       pulse;
    int32_t     motion_style;
    float       fall_speed;
    float       rise_speed;
    float       lift_strength;
    float       drift_speed;
    float       direction_deg;
    float       turbulence;
    float       swirl_size;
    float       wander;
    float       depth_scale;
    float       depth_blur;
    float       light_response;
    float       cast_light;
    float       rain_length;
    float       rain_splashes;
    float       rain_sheen;
} GlowAtmosphereModeOut;

bool glow_apply_compositor_preset(int32_t preset_id, GlowCompositorPresetOut *out);
bool glow_apply_light_preset(int32_t preset_id, GlowLightPresetOut *out);
bool glow_apply_atmosphere_mode(int32_t mode_id, GlowAtmosphereModeOut *out);

#ifdef __cplusplus
}
#endif

#endif /* PLEXUS_GLOW_FFI_H */
