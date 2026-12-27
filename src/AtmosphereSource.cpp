#include "AtmosphereSource.hpp"
#include "GlowCommon.hpp"

#include <graphics/image-file.h>
#include <graphics/matrix4.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace {

using namespace plexus::glow;

constexpr const char *kSourceId = "plexus_glow_atmosphere_source";
constexpr const char *kMode = "atmo_mode";
constexpr const char *kShape = "shape";
constexpr const char *kCount = "density";
constexpr const char *kSize = "size";
constexpr const char *kSizeVar = "size_variation";
constexpr const char *kOpacity = "opacity";
constexpr const char *kBodyOpacity = "body_opacity";
constexpr const char *kEmission = "emission";
constexpr const char *kColor = "color";
constexpr const char *kEndColor = "end_color";
constexpr const char *kCoolToAsh = "cool_to_ash";
constexpr const char *kCoolGlow = "cool_glow";
constexpr const char *kFadeTiming = "fade_timing";
constexpr const char *kBlinkEnabled = "blink_enabled";
constexpr const char *kBlinkRhythm = "blink_rhythm";
constexpr const char *kPulse = "pulse";
constexpr const char *kSymbolStyle = "symbol_style";
constexpr const char *kImageSource = "custom_image_source"; // 0=File, 1=Folder
constexpr const char *kImagePath = "custom_image_path";
constexpr const char *kImageFolder = "custom_image_folder";

constexpr const char *kAreaMode = "area_mode";
constexpr const char *kAreaConc = "area_concentration";
constexpr const char *kAreaFeather = "area_feather";
constexpr const char *kDepthPlace = "depth_placement";
constexpr const char *kNearDepth = "near_depth";
constexpr const char *kFarDepth = "far_depth";
constexpr const char *kDepthScale = "depth_scale";
constexpr const char *kDepthBlur = "depth_blur";
constexpr const char *kShowDepthGuide = "show_depth_guide";

constexpr const char *kMotion = "motion_style";
constexpr const char *kTimeScale = "time_scale";
constexpr const char *kFallSpeed = "fall_speed";
constexpr const char *kRiseSpeed = "rise_speed";
constexpr const char *kLiftStrength = "lift_strength";
constexpr const char *kDrift = "drift_speed";
constexpr const char *kDirection = "direction_deg";
constexpr const char *kTurbulence = "turbulence";
constexpr const char *kSwirlSize = "swirl_size";
constexpr const char *kWander = "wander";

constexpr const char *kAvoidSubject = "avoid_subject";
constexpr const char *kBounce = "subject_bounce";
constexpr const char *kBounceEnd = "bounce_end";
constexpr const char *kKnock = "subject_knock";
constexpr const char *kRainSplashes = "rain_splashes";
constexpr const char *kSplashSize = "splash_size";
constexpr const char *kImpactWidth = "impact_width";
constexpr const char *kSplashVar = "splash_variation";

constexpr const char *kLightResponse = "light_response";
constexpr const char *kCastLight = "cast_light";
constexpr const char *kLightRange = "light_range";
constexpr const char *kCastLight2D = "cast_light_2d";
constexpr const char *kAudioPulse = "audio_pulse";
constexpr const char *kShowAdvanced = "show_advanced";

constexpr const char *kRainLength = "rain_length";
constexpr const char *kRainSheen = "rain_sheen";
constexpr const char *kRainShimmer = "rain_shimmer";

constexpr const char *kPlayback = "playback_mode";
constexpr const char *kBurstDur = "burst_duration";
constexpr const char *kSeed = "seed";
constexpr const char *kLinkName = "link_name";

struct AtmoSnapshot {
    GlowParticleSettings ps{};
    float depth_scale = 1.0f;
    float depth_blur = 1.2f;
    bool show_depth_guide = false;
    int symbol_style = 0;
    int image_source = 0;
    std::string image_path;
    std::string image_folder;
    float light_response = 1.0f;
    float cast_light = 0.0f;
    float light_range = 140.0f;
    bool cast_light_2d = false;
    float audio_pulse = 0.0f;
    float rain_length = 36.0f;
    float rain_sheen = 0.5f;
    float rain_shimmer = 1.0f;
    std::string link_name;
};

struct AtmoData {
    obs_source_t *source = nullptr;
    obs_hotkey_id burst_hotkey = OBS_INVALID_HOTKEY_ID;

    std::mutex mutex;
    AtmoSnapshot snap{};
    bool needs_reset = true;
    std::string last_link_loaded;

    // Simulation state (owned by video_tick / compositor render)
    GlowParticleSystem *sys = nullptr;
    float last_dt = 1.0f / 60.0f;
    double elapsed = 0.0;

    // Graphics-thread-only state
    gs_effect_t *standalone_fx = nullptr;
    gs_vertbuffer_t *part_vb = nullptr;
    gs_indexbuffer_t *part_ib = nullptr;
    size_t part_cap_quads = 0;
    gs_vertbuffer_t *splash_vb = nullptr;
    gs_indexbuffer_t *splash_ib = nullptr;
    size_t splash_cap_quads = 0;
    gs_texrender_t *atlas_rt = nullptr;
    int loaded_sprite_count = 0;
    std::string loaded_atlas_key;

    std::vector<GlowParticleVertex> cpu_verts;
    std::vector<GlowSplashVertex> cpu_splashes;

    void release_gpu()
    {
        if (part_vb) {
            gs_vertexbuffer_destroy(part_vb);
            part_vb = nullptr;
        }
        if (part_ib) {
            gs_indexbuffer_destroy(part_ib);
            part_ib = nullptr;
        }
        if (splash_vb) {
            gs_vertexbuffer_destroy(splash_vb);
            splash_vb = nullptr;
        }
        if (splash_ib) {
            gs_indexbuffer_destroy(splash_ib);
            splash_ib = nullptr;
        }
        destroy_target(atlas_rt);
        if (standalone_fx) {
            gs_effect_destroy(standalone_fx);
            standalone_fx = nullptr;
        }
        part_cap_quads = 0;
        splash_cap_quads = 0;
        loaded_sprite_count = 0;
        loaded_atlas_key.clear();
    }
};

void ensure_particle_buffers(AtmoData *d, size_t max_quads)
{
    if (d->part_vb && d->part_cap_quads >= max_quads)
        return;
    const size_t cap = std::max<size_t>(max_quads, 128);
    if (d->part_vb) {
        gs_vertexbuffer_destroy(d->part_vb);
        d->part_vb = nullptr;
    }
    if (d->part_ib) {
        gs_indexbuffer_destroy(d->part_ib);
        d->part_ib = nullptr;
    }
    const size_t nv = cap * 4;
    const size_t ni = cap * 6;

    struct gs_vb_data *vd = gs_vbdata_create();
    vd->num = nv;
    vd->points = static_cast<vec3 *>(bzalloc(sizeof(vec3) * nv));
    vd->num_tex = 4;
    vd->tvarray = static_cast<gs_tvertarray *>(bzalloc(sizeof(gs_tvertarray) * 4));
    for (int k = 0; k < 4; ++k) {
        vd->tvarray[k].width = 4;
        vd->tvarray[k].array = bzalloc(sizeof(vec4) * nv);
    }
    d->part_vb = gs_vertexbuffer_create(vd, GS_DYNAMIC);

    uint32_t *idx = static_cast<uint32_t *>(bmalloc(sizeof(uint32_t) * ni));
    for (size_t q = 0; q < cap; ++q) {
        const uint32_t b = static_cast<uint32_t>(q * 4);
        idx[q * 6 + 0] = b + 0;
        idx[q * 6 + 1] = b + 1;
        idx[q * 6 + 2] = b + 2;
        idx[q * 6 + 3] = b + 0;
        idx[q * 6 + 4] = b + 2;
        idx[q * 6 + 5] = b + 3;
    }
    d->part_ib = gs_indexbuffer_create(GS_UNSIGNED_LONG, idx, ni, 0);
    d->part_cap_quads = cap;
}

void ensure_splash_buffers(AtmoData *d, size_t max_quads)
{
    if (d->splash_vb && d->splash_cap_quads >= max_quads)
        return;
    const size_t cap = std::max<size_t>(max_quads, 64);
    if (d->splash_vb) {
        gs_vertexbuffer_destroy(d->splash_vb);
        d->splash_vb = nullptr;
    }
    if (d->splash_ib) {
        gs_indexbuffer_destroy(d->splash_ib);
        d->splash_ib = nullptr;
    }
    const size_t nv = cap * 4;
    const size_t ni = cap * 6;

    struct gs_vb_data *vd = gs_vbdata_create();
    vd->num = nv;
    vd->points = static_cast<vec3 *>(bzalloc(sizeof(vec3) * nv));
    vd->num_tex = 3;
    vd->tvarray = static_cast<gs_tvertarray *>(bzalloc(sizeof(gs_tvertarray) * 3));
    for (int k = 0; k < 3; ++k) {
        vd->tvarray[k].width = 4;
        vd->tvarray[k].array = bzalloc(sizeof(vec4) * nv);
    }
    d->splash_vb = gs_vertexbuffer_create(vd, GS_DYNAMIC);

    uint32_t *idx = static_cast<uint32_t *>(bmalloc(sizeof(uint32_t) * ni));
    for (size_t q = 0; q < cap; ++q) {
        const uint32_t b = static_cast<uint32_t>(q * 4);
        idx[q * 6 + 0] = b + 0;
        idx[q * 6 + 1] = b + 1;
        idx[q * 6 + 2] = b + 2;
        idx[q * 6 + 3] = b + 0;
        idx[q * 6 + 4] = b + 2;
        idx[q * 6 + 5] = b + 3;
    }
    d->splash_ib = gs_indexbuffer_create(GS_UNSIGNED_LONG, idx, ni, 0);
    d->splash_cap_quads = cap;
}

bool is_image_ext(const std::filesystem::path &p)
{
    std::string ext = p.extension().string();
    for (char &c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" ||
           ext == ".tga" || ext == ".webp" || ext == ".gif";
}

void sync_sprite_atlas(AtmoData *d, const AtmoSnapshot &s)
{
    if (s.ps.shape != GLOW_SHAPE_CUSTOM) {
        return;
    }
    const std::string key = (s.image_source == 0 ? "F:" : "D:") +
                            (s.image_source == 0 ? s.image_path : s.image_folder);
    if (key == d->loaded_atlas_key && d->atlas_rt)
        return;
    d->loaded_atlas_key = key;
    d->loaded_sprite_count = 0;

    std::vector<std::string> files;
    if (s.image_source == 0) {
        if (!s.image_path.empty())
            files.push_back(s.image_path);
    } else if (!s.image_folder.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(s.image_folder, ec)) {
            for (const auto &entry : std::filesystem::directory_iterator(s.image_folder, ec)) {
                if (entry.is_regular_file(ec) && is_image_ext(entry.path())) {
                    files.push_back(entry.path().string());
                    if (files.size() >= 16)
                        break;
                }
            }
            std::sort(files.begin(), files.end());
        }
    }

    constexpr uint32_t kAtlasSize = 1024;
    constexpr uint32_t kCell = 256;
    gs_texrender_t *rt = ensure_target(d->atlas_rt, GS_RGBA);
    if (!rt)
        return;

    gs_texrender_reset(rt);
    if (!gs_texrender_begin(rt, kAtlasSize, kAtlasSize))
        return;
    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, static_cast<float>(kAtlasSize), 0.0f, static_cast<float>(kAtlasSize), -10.0f, 10.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);

    gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
    gs_eparam_t *pImg = gs_effect_get_param_by_name(def, "image");

    int loaded = 0;
    for (size_t i = 0; i < files.size() && i < 16; ++i) {
        gs_image_file_ex_t img{};
        gs_image_file_ex_init(&img, files[i].c_str(), GS_IMAGE_ALPHA_STRAIGHT);
        gs_image_file_ex_init_texture(&img);
        if (img.loaded && img.texture && img.cx > 0 && img.cy > 0) {
            const float cx = static_cast<float>((loaded % 4) * kCell);
            const float cy = static_cast<float>((loaded / 4) * kCell);
            const float sc = std::min(static_cast<float>(kCell) / static_cast<float>(img.cx),
                                      static_cast<float>(kCell) / static_cast<float>(img.cy));
            const float dw = static_cast<float>(img.cx) * sc;
            const float dh = static_cast<float>(img.cy) * sc;
            const float ox = cx + (static_cast<float>(kCell) - dw) * 0.5f;
            const float oy = cy + (static_cast<float>(kCell) - dh) * 0.5f;
            gs_matrix_push();
            gs_matrix_translate3f(ox, oy, 0.0f);
            gs_effect_set_texture(pImg, img.texture);
            while (gs_effect_loop(def, "Draw"))
                gs_draw_sprite(img.texture, 0, static_cast<uint32_t>(dw), static_cast<uint32_t>(dh));
            gs_matrix_pop();
            ++loaded;
        }
        gs_image_file_ex_free(&img);
    }

    gs_blend_state_pop();
    gs_texrender_end(rt);
    d->loaded_sprite_count = loaded;
}

void bind_atmo_common(gs_effect_t *fx,
                      const AtmoSnapshot &s,
                      const AtmosphereRenderCtx &ctx,
                      gs_texture_t *atlas_tex,
                      float time_sec)
{
    auto set_i = [&](const char *n, int v) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
            gs_effect_set_int(p, v);
    };
    auto set_f = [&](const char *n, float v) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
            gs_effect_set_float(p, v);
    };
    auto set_v2 = [&](const char *n, float x, float y) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
            vec2 v = {x, y};
            gs_effect_set_vec2(p, &v);
        }
    };
    auto set_v3 = [&](const char *n, const float rgb[3]) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
            vec3 v;
            vec3_set(&v, rgb[0], rgb[1], rgb[2]);
            gs_effect_set_vec3(p, &v);
        }
    };
    auto set_v4 = [&](const char *n, float x, float y, float z, float w) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n)) {
            vec4 v = {x, y, z, w};
            gs_effect_set_vec4(p, &v);
        }
    };
    auto set_tx = [&](const char *n, gs_texture_t *t) {
        if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, n))
            gs_effect_set_texture(p, t ? t : atlas_tex);
    };

    matrix4 xf{};
    matrix4_identity(&xf);
    xf.x.x = static_cast<float>(ctx.canvas_w) / 1920.0f;
    xf.y.y = static_cast<float>(ctx.canvas_h) / 1080.0f;
    if (gs_eparam_t *p = gs_effect_get_param_by_name(fx, "particle_transform"))
        gs_effect_set_matrix4(p, &xf);

    set_v2("canvas_size", static_cast<float>(ctx.canvas_w), static_cast<float>(ctx.canvas_h));
    set_v4("particle_crop", s.ps.area_x0, s.ps.area_y0, s.ps.area_x1, s.ps.area_y1);
    set_i("particle_shape", s.ps.shape);
    set_f("particle_size", s.ps.size);
    set_f("particle_size_variation", s.ps.size_variation);
    set_f("particle_opacity", s.ps.opacity);
    set_f("particle_body", s.ps.body_opacity);
    set_f("particle_emission", s.ps.emission);
    set_v3("particle_color", s.ps.color_rgb);
    set_v3("particle_end_color", s.ps.end_color_rgb);
    set_i("particle_cool_to_ash", s.ps.cool_to_ash ? 1 : 0);
    set_i("particle_cool_glow", s.ps.cool_glow ? 1 : 0);
    set_f("particle_depth_scale", s.depth_scale);
    set_f("particle_softness", s.depth_blur);
    set_f("particle_seed", static_cast<float>(s.ps.seed));
    set_f("particle_time", time_sec);
    set_f("subject_plane_scale", ctx.subject_plane_scale);
    set_i("has_subject", ctx.has_subject ? 1 : 0);
    set_i("symbol_style", s.symbol_style);
    set_f("rain_length", s.rain_length);
    set_f("rain_sheen", s.rain_sheen);
    set_f("rain_shimmer", s.rain_shimmer);
    set_f("audio_boost", ctx.audio_boost + ctx.audio_flash * 0.6f);
    set_f("audio_pulse", s.audio_pulse);
    set_i("render_depth_guide", s.show_depth_guide ? 1 : 0);

    if (ctx.light && ctx.light->present) {
        GlowSpotlightUniforms su{};
        glow_build_spotlight_uniforms(&ctx.light->input, &su);
        set_i("light_active", 1);
        set_v3("light_color", su.light_color_lin);
        set_f("light_energy", su.light_energy);
        set_v2("light_pos", su.position_uv[0], su.position_uv[1]);
        set_f("light_size", su.size);
        set_f("light_response", s.light_response);
    } else {
        set_i("light_active", 0);
        set_f("light_response", 0.0f);
    }

    set_f("cast_light_strength", s.cast_light);
    set_f("cast_light_range", s.light_range);
    set_i("cast_light_2d", s.cast_light_2d ? 1 : 0);

    gs_texture_t *fb = ctx.scene_tex ? ctx.scene_tex : (ctx.coverage_tex ? ctx.coverage_tex : atlas_tex);
    set_tx("coverage_tex", ctx.coverage_tex ? ctx.coverage_tex : fb);
    set_tx("scene_tex", ctx.scene_tex ? ctx.scene_tex : fb);
    set_tx("sprite_atlas_tex", atlas_tex ? atlas_tex : fb);
}

void draw_atmo_instance(AtmoData *d,
                        const AtmosphereRenderCtx &ctx,
                        const float *box_ref_rect)
{
    if (!d || !d->sys || !ctx.atmo_fx)
        return;

    AtmoSnapshot s;
    bool do_reset = false;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        s = d->snap;
        do_reset = d->needs_reset;
        d->needs_reset = false;
    }

    if (box_ref_rect && (s.ps.area_mode == 1 || s.ps.area_mode == 2)) {
        s.ps.area_x0 = box_ref_rect[0];
        s.ps.area_y0 = box_ref_rect[1];
        s.ps.area_x1 = box_ref_rect[2];
        s.ps.area_y1 = box_ref_rect[3];
    }

    sync_sprite_atlas(d, s);
    s.ps.custom_image_count = std::max(1, d->loaded_sprite_count);
    s.ps.subject_plane_scale = ctx.subject_plane_scale;

    if (do_reset) {
        if (!s.link_name.empty() && d->last_link_loaded != s.link_name) {
            if (!glow_particles_load_link(d->sys, s.link_name.c_str()))
                glow_particles_reset(d->sys, &s.ps);
            d->last_link_loaded = s.link_name;
        } else {
            glow_particles_reset(d->sys, &s.ps);
        }
    }

    glow_particles_step(d->sys, &s.ps, d->last_dt, ctx.subject_grid_80x45, ctx.has_subject_grid);
    if (!s.link_name.empty())
        glow_particles_save_link(d->sys, s.link_name.c_str());

    const size_t n_active = glow_particles_active_count(d->sys);
    if (n_active == 0)
        return;

    ensure_particle_buffers(d, n_active);
    d->cpu_verts.resize(n_active * 4);
    const size_t quads = glow_particles_export_quads(d->sys, &s.ps, d->cpu_verts.data(), d->cpu_verts.size());
    if (quads == 0)
        return;

    struct gs_vb_data *vd = gs_vertexbuffer_get_data(d->part_vb);
    if (vd && vd->points && vd->tvarray) {
        const size_t nv = quads * 4;
        auto *pts = vd->points;
        auto *t0 = static_cast<vec4 *>(vd->tvarray[0].array);
        auto *t1 = static_cast<vec4 *>(vd->tvarray[1].array);
        auto *t2 = static_cast<vec4 *>(vd->tvarray[2].array);
        auto *t3 = static_cast<vec4 *>(vd->tvarray[3].array);
        for (size_t i = 0; i < nv; ++i) {
            const auto &v = d->cpu_verts[i];
            vec3_set(&pts[i], v.pos[0], v.pos[1], v.pos[2]);
            std::memcpy(&t0[i], v.motion, sizeof(vec4));
            std::memcpy(&t1[i], v.identity, sizeof(vec4));
            std::memcpy(&t2[i], v.state, sizeof(vec4));
            std::memcpy(&t3[i], v.extra, sizeof(vec4));
        }
        gs_vertexbuffer_flush(d->part_vb);
    }

    gs_texture_t *atlas_tex = d->atlas_rt ? gs_texrender_get_texture(d->atlas_rt) : nullptr;
    const gs_cull_mode prev_cull = gs_get_cull_mode();
    gs_set_cull_mode(GS_NEITHER);

    // Draw particles into currently bound target
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
    bind_atmo_common(ctx.atmo_fx, s, ctx, atlas_tex, static_cast<float>(d->elapsed));
    gs_load_vertexbuffer(d->part_vb);
    gs_load_indexbuffer(d->part_ib);
    while (gs_effect_loop(ctx.atmo_fx, "Particles"))
        gs_draw(GS_TRIS, 0, static_cast<uint32_t>(quads * 6));
    gs_load_indexbuffer(nullptr);
    gs_load_vertexbuffer(nullptr);
    gs_blend_state_pop();

    // Draw Rain Splashes if active
    const size_t n_splashes = glow_particles_splash_count(d->sys);
    if (n_splashes > 0 && s.ps.rain_splashes > 0.01f) {
        ensure_splash_buffers(d, n_splashes);
        d->cpu_splashes.resize(n_splashes * 4);
        const size_t sq = glow_particles_export_splashes(d->sys, d->cpu_splashes.data(), d->cpu_splashes.size());
        if (sq > 0) {
            struct gs_vb_data *svd = gs_vertexbuffer_get_data(d->splash_vb);
            if (svd && svd->points && svd->tvarray) {
                const size_t nv = sq * 4;
                auto *pts = svd->points;
                auto *t0 = static_cast<vec4 *>(svd->tvarray[0].array);
                auto *t1 = static_cast<vec4 *>(svd->tvarray[1].array);
                auto *t2 = static_cast<vec4 *>(svd->tvarray[2].array);
                for (size_t i = 0; i < nv; ++i) {
                    const auto &v = d->cpu_splashes[i];
                    vec3_set(&pts[i], v.pos[0], v.pos[1], v.pos[2]);
                    std::memcpy(&t0[i], v.origin_age, sizeof(vec4));
                    std::memcpy(&t1[i], v.normal_vel, sizeof(vec4));
                    std::memcpy(&t2[i], v.meta, sizeof(vec4));
                }
                gs_vertexbuffer_flush(d->splash_vb);
            }
            gs_blend_state_push();
            gs_enable_blending(true);
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
            bind_atmo_common(ctx.atmo_fx, s, ctx, atlas_tex, static_cast<float>(d->elapsed));
            gs_load_vertexbuffer(d->splash_vb);
            gs_load_indexbuffer(d->splash_ib);
            while (gs_effect_loop(ctx.atmo_fx, "RainSplashes"))
                gs_draw(GS_TRIS, 0, static_cast<uint32_t>(sq * 6));
            gs_load_indexbuffer(nullptr);
            gs_load_vertexbuffer(nullptr);
            gs_blend_state_pop();
        }
    }

    gs_set_cull_mode(prev_cull);
}

void atmo_defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, kMode, GLOW_ATMO_DUST);
    obs_data_set_default_int(s, kShape, GLOW_SHAPE_SOFT_DOT);
    obs_data_set_default_int(s, kCount, 110);
    obs_data_set_default_double(s, kSize, 3.2);
    obs_data_set_default_double(s, kSizeVar, 0.72);
    obs_data_set_default_double(s, kOpacity, 0.78);
    obs_data_set_default_double(s, kBodyOpacity, 0.35);
    obs_data_set_default_double(s, kEmission, 0.45);
    obs_data_set_default_int(s, kColor, argb_to_obs_abgr(0xFFFFF4DC));
    obs_data_set_default_int(s, kEndColor, argb_to_obs_abgr(0xFF3A3530));
    obs_data_set_default_bool(s, kCoolToAsh, false);
    obs_data_set_default_bool(s, kCoolGlow, false);
    obs_data_set_default_double(s, kFadeTiming, 72.0);
    obs_data_set_default_bool(s, kBlinkEnabled, false);
    obs_data_set_default_double(s, kBlinkRhythm, 1.0);
    obs_data_set_default_double(s, kPulse, 0.22);
    obs_data_set_default_int(s, kSymbolStyle, 0);
    obs_data_set_default_int(s, kImageSource, 0);
    obs_data_set_default_string(s, kImagePath, "");
    obs_data_set_default_string(s, kImageFolder, "");

    obs_data_set_default_int(s, kAreaMode, 0);
    obs_data_set_default_double(s, kAreaConc, 0.0);
    obs_data_set_default_double(s, kAreaFeather, 0.35);
    obs_data_set_default_int(s, kDepthPlace, 0);
    obs_data_set_default_double(s, kNearDepth, 0.0);
    obs_data_set_default_double(s, kFarDepth, 1.0);
    obs_data_set_default_double(s, kDepthScale, 1.0);
    obs_data_set_default_double(s, kDepthBlur, 1.2);
    obs_data_set_default_bool(s, kShowDepthGuide, false);

    obs_data_set_default_int(s, kMotion, GLOW_MOTION_PRESET);
    obs_data_set_default_double(s, kTimeScale, 1.0);
    obs_data_set_default_double(s, kFallSpeed, 140.0);
    obs_data_set_default_double(s, kRiseSpeed, 90.0);
    obs_data_set_default_double(s, kLiftStrength, 0.45);
    obs_data_set_default_double(s, kDrift, 22.0);
    obs_data_set_default_double(s, kDirection, 20.0);
    obs_data_set_default_double(s, kTurbulence, 0.60);
    obs_data_set_default_double(s, kSwirlSize, 1.25);
    obs_data_set_default_double(s, kWander, 0.70);

    obs_data_set_default_double(s, kAvoidSubject, 0.0);
    obs_data_set_default_double(s, kBounce, 0.0);
    obs_data_set_default_int(s, kBounceEnd, 0);
    obs_data_set_default_double(s, kKnock, 0.50);
    obs_data_set_default_double(s, kRainSplashes, 0.0);
    obs_data_set_default_double(s, kSplashSize, 3.5);
    obs_data_set_default_double(s, kImpactWidth, 4.0);
    obs_data_set_default_double(s, kSplashVar, 0.35);

    obs_data_set_default_double(s, kLightResponse, 1.0);
    obs_data_set_default_double(s, kCastLight, 0.0);
    obs_data_set_default_double(s, kLightRange, 140.0);
    obs_data_set_default_bool(s, kCastLight2D, false);
    obs_data_set_default_double(s, kAudioPulse, 0.0);
    obs_data_set_default_bool(s, kShowAdvanced, false);

    obs_data_set_default_double(s, kRainLength, 36.0);
    obs_data_set_default_double(s, kRainSheen, 0.50);
    obs_data_set_default_double(s, kRainShimmer, 1.0);

    obs_data_set_default_int(s, kPlayback, 0);
    obs_data_set_default_double(s, kBurstDur, 2.5);
    obs_data_set_default_int(s, kSeed, 42);
    obs_data_set_default_string(s, kLinkName, "");
}

void atmo_update(void *data, obs_data_t *s)
{
    auto *d = static_cast<AtmoData *>(data);
    std::lock_guard<std::mutex> lk(d->mutex);
    const uint32_t old_seed = d->snap.ps.seed;
    const int32_t old_mode = d->snap.ps.mode;
    const int32_t old_area = d->snap.ps.area_mode;

    AtmoSnapshot &n = d->snap;
    n.ps.mode = static_cast<int32_t>(obs_data_get_int(s, kMode));
    n.ps.shape = static_cast<int32_t>(obs_data_get_int(s, kShape));
    n.ps.count = static_cast<int32_t>(std::clamp<long long>(obs_data_get_int(s, kCount), 0, GLOW_MAX_PARTICLES));
    n.ps.size = static_cast<float>(obs_data_get_double(s, kSize));
    n.ps.size_variation = static_cast<float>(obs_data_get_double(s, kSizeVar));
    n.ps.opacity = static_cast<float>(obs_data_get_double(s, kOpacity));
    n.ps.body_opacity = static_cast<float>(obs_data_get_double(s, kBodyOpacity));
    n.ps.emission = static_cast<float>(obs_data_get_double(s, kEmission));
    obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kColor)), n.ps.color_rgb);
    obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kEndColor)), n.ps.end_color_rgb);
    n.ps.cool_to_ash = obs_data_get_bool(s, kCoolToAsh);
    n.ps.cool_glow = obs_data_get_bool(s, kCoolGlow);
    n.ps.fade_timing = static_cast<float>(obs_data_get_double(s, kFadeTiming));
    n.ps.blink_enabled = obs_data_get_bool(s, kBlinkEnabled);
    n.ps.blink_rhythm = static_cast<float>(obs_data_get_double(s, kBlinkRhythm));
    n.ps.pulse = static_cast<float>(obs_data_get_double(s, kPulse));

    n.ps.area_mode = static_cast<int32_t>(obs_data_get_int(s, kAreaMode));
    n.ps.area_x0 = 0.0f;
    n.ps.area_y0 = 0.0f;
    n.ps.area_x1 = 1920.0f;
    n.ps.area_y1 = 1080.0f;
    n.ps.area_concentration = static_cast<float>(obs_data_get_double(s, kAreaConc));
    n.ps.area_feather = static_cast<float>(obs_data_get_double(s, kAreaFeather));
    n.ps.depth_placement = static_cast<int32_t>(obs_data_get_int(s, kDepthPlace));
    n.ps.near_depth = static_cast<float>(obs_data_get_double(s, kNearDepth));
    n.ps.far_depth = static_cast<float>(obs_data_get_double(s, kFarDepth));
    n.depth_scale = static_cast<float>(obs_data_get_double(s, kDepthScale));
    n.depth_blur = static_cast<float>(obs_data_get_double(s, kDepthBlur));
    n.show_depth_guide = obs_data_get_bool(s, kShowDepthGuide);

    n.ps.motion_style = static_cast<int32_t>(obs_data_get_int(s, kMotion));
    n.ps.time_scale = static_cast<float>(obs_data_get_double(s, kTimeScale));
    n.ps.fall_speed = static_cast<float>(obs_data_get_double(s, kFallSpeed));
    n.ps.rise_speed = static_cast<float>(obs_data_get_double(s, kRiseSpeed));
    n.ps.lift_strength = static_cast<float>(obs_data_get_double(s, kLiftStrength));
    n.ps.drift_speed = static_cast<float>(obs_data_get_double(s, kDrift));
    n.ps.direction_deg = static_cast<float>(obs_data_get_double(s, kDirection));
    n.ps.turbulence = static_cast<float>(obs_data_get_double(s, kTurbulence));
    n.ps.swirl_size = static_cast<float>(obs_data_get_double(s, kSwirlSize));
    n.ps.wander = static_cast<float>(obs_data_get_double(s, kWander));

    n.ps.avoid_subject = static_cast<float>(obs_data_get_double(s, kAvoidSubject));
    n.ps.subject_bounce = static_cast<float>(obs_data_get_double(s, kBounce));
    n.ps.bounce_end = static_cast<int32_t>(obs_data_get_int(s, kBounceEnd));
    n.ps.subject_knock = static_cast<float>(obs_data_get_double(s, kKnock));
    n.ps.rain_splashes = static_cast<float>(obs_data_get_double(s, kRainSplashes));
    n.ps.splash_size = static_cast<float>(obs_data_get_double(s, kSplashSize));
    n.ps.impact_width = static_cast<float>(obs_data_get_double(s, kImpactWidth));
    n.ps.splash_variation = static_cast<float>(obs_data_get_double(s, kSplashVar));

    n.ps.playback_mode = static_cast<int32_t>(obs_data_get_int(s, kPlayback));
    n.ps.burst_duration = static_cast<float>(obs_data_get_double(s, kBurstDur));
    n.ps.seed = static_cast<uint32_t>(obs_data_get_int(s, kSeed));

    n.symbol_style = static_cast<int>(obs_data_get_int(s, kSymbolStyle));
    n.image_source = static_cast<int>(obs_data_get_int(s, kImageSource));
    n.image_path = obs_data_get_string(s, kImagePath) ? obs_data_get_string(s, kImagePath) : "";
    n.image_folder = obs_data_get_string(s, kImageFolder) ? obs_data_get_string(s, kImageFolder) : "";

    n.light_response = static_cast<float>(obs_data_get_double(s, kLightResponse));
    n.cast_light = static_cast<float>(obs_data_get_double(s, kCastLight));
    n.light_range = static_cast<float>(obs_data_get_double(s, kLightRange));
    n.cast_light_2d = obs_data_get_bool(s, kCastLight2D);
    n.audio_pulse = static_cast<float>(obs_data_get_double(s, kAudioPulse));

    n.rain_length = static_cast<float>(obs_data_get_double(s, kRainLength));
    n.rain_sheen = static_cast<float>(obs_data_get_double(s, kRainSheen));
    n.rain_shimmer = static_cast<float>(obs_data_get_double(s, kRainShimmer));
    n.link_name = obs_data_get_string(s, kLinkName) ? obs_data_get_string(s, kLinkName) : "";

    if (old_seed != n.ps.seed || old_mode != n.ps.mode || old_area != n.ps.area_mode)
        d->needs_reset = true;
}

void trigger_burst_hotkey(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
    if (!pressed)
        return;
    auto *d = static_cast<AtmoData *>(data);
    if (d && d->sys)
        glow_particles_trigger_burst(d->sys);
}

void *atmo_create(obs_data_t *s, obs_source_t *source)
{
    auto *d = new AtmoData();
    d->source = source;
    const uint32_t seed = static_cast<uint32_t>(obs_data_get_int(s, kSeed));
    d->sys = glow_particles_create(seed);
    atmo_update(d, s);
    d->burst_hotkey = obs_hotkey_register_source(source, "plexus_glow.trigger_burst",
                                                 "Plexus Glow: Trigger Atmosphere Burst",
                                                 trigger_burst_hotkey, d);
    return d;
}

void atmo_destroy(void *data)
{
    auto *d = static_cast<AtmoData *>(data);
    if (d->burst_hotkey != OBS_INVALID_HOTKEY_ID)
        obs_hotkey_unregister(d->burst_hotkey);
    obs_enter_graphics();
    d->release_gpu();
    obs_leave_graphics();
    if (d->sys) {
        glow_particles_destroy(d->sys);
        d->sys = nullptr;
    }
    delete d;
}

void atmo_tick(void *data, float seconds)
{
    auto *d = static_cast<AtmoData *>(data);
    d->last_dt = std::clamp(seconds, 0.0f, 0.05f);
    d->elapsed += static_cast<double>(d->last_dt);
}

void atmo_render_standalone(void *data, gs_effect_t *)
{
    // Defer to Plexus Glow Compositor when inside its 3D scene capture!
    if (is_compositor_capturing_base())
        return;
    auto *d = static_cast<AtmoData *>(data);
    if (!d->standalone_fx) {
        d->standalone_fx = load_effect_checked("shaders/atmosphere.effect");
        if (!d->standalone_fx)
            return;
    }
    AtmosphereRenderCtx ctx;
    ctx.atmo_fx = d->standalone_fx;
    ctx.canvas_w = 1920;
    ctx.canvas_h = 1080;
    ctx.has_subject = false;
    draw_atmo_instance(d, ctx, nullptr);
}

bool atmo_adv_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const bool adv = obs_data_get_bool(s, kShowAdvanced);
    for (const char *k : {kBlinkEnabled, kBlinkRhythm, kPulse, kCoolToAsh, kEndColor,
                          kCoolGlow, kFadeTiming, kAreaConc, kAreaFeather,
                          kLiftStrength, kImpactWidth, kSplashVar}) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, adv);
    }
    return true;
}

bool atmo_mode_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const int mode = static_cast<int>(obs_data_get_int(s, kMode));
    GlowAtmosphereModeOut m{};
    if (glow_apply_atmosphere_mode(mode, &m)) {
        obs_data_set_int(s, kShape, m.shape);
        obs_data_set_int(s, kCount, m.count);
        obs_data_set_double(s, kSize, m.size);
        obs_data_set_double(s, kSizeVar, m.size_variation);
        obs_data_set_double(s, kOpacity, m.opacity);
        obs_data_set_double(s, kBodyOpacity, m.body_opacity);
        obs_data_set_double(s, kEmission, m.emission);
        obs_data_set_int(s, kColor, argb_to_obs_abgr(m.color_argb));
        obs_data_set_int(s, kEndColor, argb_to_obs_abgr(m.end_color_argb));
        obs_data_set_bool(s, kCoolToAsh, m.cool_to_ash);
        obs_data_set_bool(s, kCoolGlow, m.cool_glow);
        obs_data_set_bool(s, kBlinkEnabled, m.blink_enabled);
        obs_data_set_double(s, kBlinkRhythm, m.blink_rhythm);
        obs_data_set_double(s, kPulse, m.pulse);
        obs_data_set_int(s, kMotion, m.motion_style);
        obs_data_set_double(s, kFallSpeed, m.fall_speed);
        obs_data_set_double(s, kRiseSpeed, m.rise_speed);
        obs_data_set_double(s, kLiftStrength, m.lift_strength);
        obs_data_set_double(s, kDrift, m.drift_speed);
        obs_data_set_double(s, kDirection, m.direction_deg);
        obs_data_set_double(s, kTurbulence, m.turbulence);
        obs_data_set_double(s, kSwirlSize, m.swirl_size);
        obs_data_set_double(s, kWander, m.wander);
        obs_data_set_double(s, kDepthScale, m.depth_scale);
        obs_data_set_double(s, kDepthBlur, m.depth_blur);
        obs_data_set_double(s, kLightResponse, m.light_response);
        obs_data_set_double(s, kCastLight, m.cast_light);
        obs_data_set_double(s, kRainLength, m.rain_length);
        obs_data_set_double(s, kRainSplashes, m.rain_splashes);
        obs_data_set_double(s, kRainSheen, m.rain_sheen);
    }

    const bool is_custom = (mode == GLOW_ATMO_CUSTOM);
    const bool is_rain = (mode == GLOW_ATMO_RAIN);
    auto show = [&](const char *k, bool v) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, v);
    };
    show(kSymbolStyle, is_custom);
    show(kImageSource, is_custom);
    show(kImagePath, is_custom && obs_data_get_int(s, kImageSource) == 0);
    show(kImageFolder, is_custom && obs_data_get_int(s, kImageSource) == 1);
    show("grp_rain", is_rain);
    return true;
}

bool atmo_burst_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<AtmoData *>(data);
    if (d && d->sys)
        glow_particles_trigger_burst(d->sys);
    return false;
}

obs_properties_t *atmo_properties(void *data)
{
    obs_properties_t *p = obs_properties_create();

    obs_properties_t *ap = obs_properties_create();
    obs_property_t *mode = obs_properties_add_list(ap, kMode, "Atmosphere Preset",
                                                   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    for (int i = 0; i < 10; ++i) {
        GlowAtmosphereModeOut m{};
        if (glow_apply_atmosphere_mode(i, &m))
            obs_property_list_add_int(mode, m.name, i);
    }
    obs_property_set_modified_callback(mode, atmo_mode_changed);

    obs_property_t *sh = obs_properties_add_list(ap, kShape, "Shape",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    const char *snames[] = {"Soft Dot", "Dust Grain", "Sakura Petal", "Glow Orb", "Rain Streak",
                            "Snow Clump", "Heart (SDF)", "Star (SDF)", "Custom Sprite",
                            "Ember Cinder", "Bokeh Disc"};
    for (int i = 0; i < 11; ++i)
        obs_property_list_add_int(sh, snames[i], i);

    obs_property_t *isrc = obs_properties_add_list(ap, kImageSource, "Image Source",
                                                   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(isrc, "Single Image File", 0);
    obs_property_list_add_int(isrc, "Emote / Image Folder (up to 16)", 1);
    obs_property_set_modified_callback(isrc, atmo_mode_changed);
    obs_properties_add_path(ap, kImagePath, "Image File", OBS_PATH_FILE,
                            "Images (*.png *.jpg *.jpeg *.bmp *.tga *.webp *.gif)", nullptr);
    obs_properties_add_path(ap, kImageFolder, "Image Folder", OBS_PATH_DIRECTORY, nullptr, nullptr);
    obs_property_t *sym = obs_properties_add_list(ap, kSymbolStyle, "Sprite Finish",
                                                  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(sym, "Original Colors", 0);
    obs_property_list_add_int(sym, "Tinted Glow Silhouette", 1);

    obs_properties_add_int_slider(ap, kCount, "Particle Count", 0, GLOW_MAX_PARTICLES, 1);
    obs_properties_add_float_slider(ap, kSize, "Particle Size", 0.5, 48.0, 0.25);
    obs_properties_add_float_slider(ap, kSizeVar, "Size Variation", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ap, kOpacity, "Overall Opacity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ap, kBodyOpacity, "Fill Opacity", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ap, kEmission, "Glow Strength", 0.0, 4.0, 0.05);
    obs_properties_add_color(ap, kColor, "Tint Color");
    obs_properties_add_bool(ap, kBlinkEnabled, "Blink / Twinkle");
    obs_properties_add_float_slider(ap, kBlinkRhythm, "Blink Speed", 0.1, 4.0, 0.05);
    obs_properties_add_float_slider(ap, kPulse, "Soft Glow Pulse", 0.0, 1.0, 0.02);
    obs_properties_add_bool(ap, kCoolToAsh, "Cool to End Color");
    obs_properties_add_color(ap, kEndColor, "End / Ash Color");
    obs_properties_add_bool(ap, kCoolGlow, "Fade Glow as Particle Cools");
    obs_properties_add_float_slider(ap, kFadeTiming, "Fade-Out Timing (%)", 35.0, 92.0, 1.0);
    obs_properties_add_group(p, "grp_appearance", "Appearance", OBS_GROUP_NORMAL, ap);

    obs_properties_t *pl = obs_properties_create();
    obs_property_t *am = obs_properties_add_list(pl, kAreaMode, "Spawn / Clip Region",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(am, "Full Scene Canvas", 0);
    obs_property_list_add_int(am, "Inside Source Box (Soft Spawn)", 1);
    obs_property_list_add_int(am, "Clipped to Source Box", 2);
    obs_properties_add_float_slider(pl, kAreaConc, "Box Concentration", 0.0, 1.0, 0.02);
    obs_properties_add_float_slider(pl, kAreaFeather, "Clip Edge Feather", 0.0, 1.0, 0.02);
    obs_property_t *dp = obs_properties_add_list(pl, kDepthPlace, "Depth Placement",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(dp, "Full Scene", GLOW_DEPTH_FULL);
    obs_property_list_add_int(dp, "Behind Subject", GLOW_DEPTH_BEHIND);
    obs_property_list_add_int(dp, "Around Subject", GLOW_DEPTH_AROUND);
    obs_property_list_add_int(dp, "At Subject Plane", GLOW_DEPTH_AT_PLANE);
    obs_property_list_add_int(dp, "In Front of Subject", GLOW_DEPTH_IN_FRONT);
    obs_property_list_add_int(dp, "Custom Range", GLOW_DEPTH_CUSTOM);
    obs_properties_add_float_slider(pl, kNearDepth, "Near Depth", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(pl, kFarDepth, "Far Depth", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(pl, kDepthScale, "Perspective Scale", 0.0, 2.0, 0.05);
    obs_properties_add_float_slider(pl, kDepthBlur, "Bokeh Depth Blur", 0.0, 4.0, 0.05);
    obs_properties_add_bool(pl, kShowDepthGuide, "Show Depth Guide");
    obs_properties_add_group(p, "grp_depth", "3D Depth & Placement", OBS_GROUP_NORMAL, pl);

    obs_properties_t *mv = obs_properties_create();
    obs_property_t *mt = obs_properties_add_list(mv, kMotion, "Motion Style",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(mt, "Preset Default", GLOW_MOTION_PRESET);
    obs_property_list_add_int(mt, "Float", GLOW_MOTION_FLOAT);
    obs_property_list_add_int(mt, "Fall", GLOW_MOTION_FALL);
    obs_property_list_add_int(mt, "Flutter Down", GLOW_MOTION_FLUTTER);
    obs_property_list_add_int(mt, "Rise", GLOW_MOTION_RISE);
    obs_property_list_add_int(mt, "Wander", GLOW_MOTION_WANDER);
    obs_property_list_add_int(mt, "Rise & Tumble", GLOW_MOTION_TUMBLE);
    obs_properties_add_float_slider(mv, kTimeScale, "Time Scale", 0.0, 2.5, 0.02);
    obs_properties_add_float_slider(mv, kFallSpeed, "Fall Speed", 10.0, 1400.0, 10.0);
    obs_properties_add_float_slider(mv, kRiseSpeed, "Rise Speed", 10.0, 500.0, 5.0);
    obs_properties_add_float_slider(mv, kLiftStrength, "Thermal Buoyancy", 0.0, 2.0, 0.05);
    obs_properties_add_float_slider(mv, kDrift, "Wind / Drift", 0.0, 250.0, 2.0);
    obs_properties_add_float_slider(mv, kDirection, "Direction Angle", -180.0, 180.0, 1.0);
    obs_properties_add_float_slider(mv, kTurbulence, "Turbulence", 0.0, 3.0, 0.05);
    obs_properties_add_float_slider(mv, kSwirlSize, "Swirl Scale", 0.25, 4.0, 0.05);
    obs_properties_add_float_slider(mv, kWander, "Wander Amount", 0.0, 2.0, 0.05);
    obs_properties_add_group(p, "grp_motion", "Movement", OBS_GROUP_NORMAL, mv);

    obs_properties_t *si = obs_properties_create();
    obs_properties_add_float_slider(si, kAvoidSubject, "Spawn Away from Subject", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(si, kBounce, "Subject Bounce", 0.0, 1.0, 0.01);
    obs_property_t *be = obs_properties_add_list(si, kBounceEnd, "After Bounce",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(be, "Fade Out", 0);
    obs_property_list_add_int(be, "Fall Off Screen", 1);
    obs_properties_add_float_slider(si, kKnock, "Push with Subject Movement", 0.0, 2.0, 0.05);
    obs_properties_add_float_slider(si, kRainSplashes, "Subject Splashes", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(si, kSplashSize, "Splash Size", 1.0, 12.0, 0.2);
    obs_properties_add_float_slider(si, kImpactWidth, "Splash Impact Offset", 0.0, 16.0, 0.5);
    obs_properties_add_float_slider(si, kSplashVar, "Splash Size Variation", 0.0, 1.0, 0.02);
    obs_properties_add_group(p, "grp_subject", "Subject Interaction", OBS_GROUP_NORMAL, si);

    obs_properties_t *lt = obs_properties_create();
    obs_properties_add_float_slider(lt, kLightResponse, "Receive Scene Light", 0.0, 2.0, 0.02);
    obs_properties_add_float_slider(lt, kCastLight, "Cast Light on Scene", 0.0, 4.0, 0.05);
    obs_properties_add_float_slider(lt, kLightRange, "Cast Light Range (px)", 30.0, 400.0, 5.0);
    obs_properties_add_bool(lt, kCastLight2D, "2D / All Planes Cast Light");
    obs_properties_add_float_slider(lt, kAudioPulse, "Audio Beat Flare", 0.0, 2.0, 0.05);
    obs_properties_add_group(p, "grp_lighting", "Scene Lighting", OBS_GROUP_NORMAL, lt);

    obs_properties_t *rn = obs_properties_create();
    obs_properties_add_float_slider(rn, kRainLength, "Streak Length", 4.0, 120.0, 1.0);
    obs_properties_add_float_slider(rn, kRainSheen, "Scene Water Sheen", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(rn, kRainShimmer, "Light Shimmer", 0.0, 2.0, 0.02);
    obs_properties_add_group(p, "grp_rain", "Rain Finish", OBS_GROUP_NORMAL, rn);

    obs_properties_t *pb = obs_properties_create();
    obs_property_t *pm = obs_properties_add_list(pb, kPlayback, "Playback Mode",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pm, "Continuous", 0);
    obs_property_list_add_int(pm, "One-Shot Burst", 1);
    obs_properties_add_float_slider(pb, kBurstDur, "Burst Duration (s)", 0.2, 10.0, 0.1);
    obs_properties_add_button2(pb, "btn_burst", "Play Burst Now", atmo_burst_clicked, data);
    obs_properties_add_int(pb, kSeed, "Random Seed", 0, 1000000, 1);
    obs_properties_add_text(pb, kLinkName, "Cross-Scene Link Name", OBS_TEXT_DEFAULT);
    obs_properties_add_group(p, "grp_playback", "Playback & Continuity", OBS_GROUP_NORMAL, pb);

    obs_property_t *adv = obs_properties_add_bool(p, kShowAdvanced, "Show Advanced Settings");
    obs_property_set_modified_callback(adv, atmo_adv_changed);

    obs_data_t *s = data ? obs_source_get_settings(static_cast<AtmoData *>(data)->source)
                         : obs_data_create();
    if (!data)
        atmo_defaults(s);
    const int mode_val = static_cast<int>(obs_data_get_int(s, kMode));
    auto show = [&](const char *k, bool v) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, v);
    };
    const bool is_custom = (mode_val == GLOW_ATMO_CUSTOM);
    show(kSymbolStyle, is_custom);
    show(kImageSource, is_custom);
    show(kImagePath, is_custom && obs_data_get_int(s, kImageSource) == 0);
    show(kImageFolder, is_custom && obs_data_get_int(s, kImageSource) == 1);
    show("grp_rain", mode_val == GLOW_ATMO_RAIN);
    atmo_adv_changed(p, nullptr, s);
    obs_data_release(s);
    return p;
}

struct AtmoEntry {
    obs_source_t *src = nullptr;
    matrix4 world_box{};
};

void collect_atmo_recursive(obs_scene_t *scene, const matrix4 &parent,
                            std::vector<AtmoEntry> &out, unsigned depth = 0)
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
        if (is_glow_atmosphere_source(src)) {
            matrix4 box{}, world_box{};
            obs_sceneitem_force_update_transform(item);
            obs_sceneitem_get_box_transform(item, &box);
            matrix4_mul(&world_box, &box, &parent);
            out.push_back({obs_source_get_ref(src), world_box});
        } else if (obs_sceneitem_is_group(item)) {
            matrix4 draw{}, nested{};
            obs_sceneitem_get_draw_transform(item, &draw);
            matrix4_mul(&nested, &draw, &parent);
            collect_atmo_recursive(obs_sceneitem_group_get_scene(item), nested, out, depth + 1);
        }
        obs_sceneitem_release(item);
    }
}

} // namespace

namespace plexus::glow {

bool scene_has_atmosphere(obs_scene_t *scene)
{
    if (!scene)
        return false;
    std::vector<AtmoEntry> list;
    matrix4 ident{};
    matrix4_identity(&ident);
    collect_atmo_recursive(scene, ident, list);
    const bool any = !list.empty();
    for (auto &e : list)
        obs_source_release(e.src);
    return any;
}

bool scene_atmosphere_needs_subject_grid(obs_scene_t *scene)
{
    if (!scene)
        return false;
    std::vector<AtmoEntry> list;
    matrix4 ident{};
    matrix4_identity(&ident);
    collect_atmo_recursive(scene, ident, list);
    bool needs = false;
    for (auto &e : list) {
        auto *d = static_cast<AtmoData *>(obs_obj_get_data(e.src));
        if (d && !needs) {
            std::lock_guard<std::mutex> lk(d->mutex);
            const auto &ps = d->snap.ps;
            if (ps.avoid_subject > 0.01f || ps.subject_bounce > 0.01f ||
                ps.subject_knock > 0.01f ||
                (ps.mode == GLOW_ATMO_RAIN && ps.rain_splashes > 0.01f)) {
                needs = true;
            }
        }
        obs_source_release(e.src);
    }
    return needs;
}

bool render_scene_atmosphere(obs_scene_t *scene,
                             const AtmosphereRenderCtx &ctx,
                             gs_texrender_t *&out_atmo_rt,
                             gs_texrender_t *&out_light_rt,
                             bool *out_has_cast_light,
                             enum gs_color_format fmt)
{
    if (out_has_cast_light)
        *out_has_cast_light = false;
    if (!scene || !ctx.atmo_fx || ctx.canvas_w == 0 || ctx.canvas_h == 0)
        return false;

    std::vector<AtmoEntry> emitters;
    matrix4 ident{};
    matrix4_identity(&ident);
    collect_atmo_recursive(scene, ident, emitters);
    if (emitters.empty())
        return false;

    gs_texrender_t *rt = ensure_target(out_atmo_rt, fmt);
    if (!rt) {
        for (auto &e : emitters)
            obs_source_release(e.src);
        return false;
    }

    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_texrender_reset(rt);
    if (!gs_texrender_begin(rt, ctx.canvas_w, ctx.canvas_h)) {
        for (auto &e : emitters)
            obs_source_release(e.src);
        return false;
    }
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, static_cast<float>(ctx.canvas_w), 0.0f, static_cast<float>(ctx.canvas_h), -10.0f, 10.0f);
    for (auto &e : emitters) {
        auto *d = static_cast<AtmoData *>(obs_obj_get_data(e.src));
        if (!d)
            continue;
        vec3 c0, c1, c2, c3;
        vec3_set(&c0, 0.0f, 0.0f, 0.0f);
        vec3_set(&c1, 1.0f, 0.0f, 0.0f);
        vec3_set(&c2, 0.0f, 1.0f, 0.0f);
        vec3_set(&c3, 1.0f, 1.0f, 0.0f);
        vec3_transform(&c0, &c0, &e.world_box);
        vec3_transform(&c1, &c1, &e.world_box);
        vec3_transform(&c2, &c2, &e.world_box);
        vec3_transform(&c3, &c3, &e.world_box);
        const float sx = 1920.0f / static_cast<float>(ctx.canvas_w);
        const float sy = 1080.0f / static_cast<float>(ctx.canvas_h);
        const float box_rect[4] = {
            std::min({c0.x, c1.x, c2.x, c3.x}) * sx,
            std::min({c0.y, c1.y, c2.y, c3.y}) * sy,
            std::max({c0.x, c1.x, c2.x, c3.x}) * sx,
            std::max({c0.y, c1.y, c2.y, c3.y}) * sy,
        };
        draw_atmo_instance(d, ctx, box_rect);
    }
    gs_texrender_end(rt);

    // Separate single-pass cast-light field (top half = Subject plane, bottom half = Background plane).
    bool any_light = false;
    gs_texrender_t *lrt = ensure_target(out_light_rt, GS_RGBA16F);
    if (lrt) {
        const uint32_t lw = std::max(1u, ctx.canvas_w / 4);
        const uint32_t lh = std::max(1u, ctx.canvas_h / 4);
        gs_texrender_reset(lrt);
        if (gs_texrender_begin(lrt, lw, lh * 2)) {
            gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
            gs_blend_state_push();
            gs_enable_blending(true);
            gs_blend_op(GS_BLEND_OP_ADD);
            gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
            const gs_cull_mode prev_c = gs_get_cull_mode();
            gs_set_cull_mode(GS_NEITHER);

            for (auto &e : emitters) {
                auto *d = static_cast<AtmoData *>(obs_obj_get_data(e.src));
                if (!d || !d->sys)
                    continue;
                AtmoSnapshot s;
                {
                    std::lock_guard<std::mutex> lk(d->mutex);
                    s = d->snap;
                }
                if (s.cast_light <= 0.01f || s.ps.emission <= 0.01f || d->cpu_verts.empty())
                    continue;
                const size_t quads = d->cpu_verts.size() / 4;
                if (quads == 0 || !d->part_vb || !d->part_ib)
                    continue;

                any_light = true;
                gs_texture_t *atlas_tex = d->atlas_rt ? gs_texrender_get_texture(d->atlas_rt) : nullptr;
                for (int half = 0; half < 2; ++half) {
                    gs_viewport_push();
                    gs_set_viewport(0, half * static_cast<int>(lh), static_cast<int>(lw), static_cast<int>(lh));
                    gs_projection_push();
                    gs_ortho(0.0f, static_cast<float>(ctx.canvas_w), 0.0f, static_cast<float>(ctx.canvas_h), -10.0f, 10.0f);

                    bind_atmo_common(ctx.atmo_fx, s, ctx, atlas_tex, static_cast<float>(d->elapsed));
                    if (gs_eparam_t *p = gs_effect_get_param_by_name(ctx.atmo_fx, "receiver_plane"))
                        gs_effect_set_float(p, half == 0 ? ctx.subject_plane_scale : 1.0f);

                    gs_load_vertexbuffer(d->part_vb);
                    gs_load_indexbuffer(d->part_ib);
                    while (gs_effect_loop(ctx.atmo_fx, "ParticleLight"))
                        gs_draw(GS_TRIS, 0, static_cast<uint32_t>(quads * 6));
                    gs_load_indexbuffer(nullptr);
                    gs_load_vertexbuffer(nullptr);

                    gs_projection_pop();
                    gs_viewport_pop();
                }
            }

            gs_set_cull_mode(prev_c);
            gs_blend_state_pop();
            gs_texrender_end(lrt);
        }
    }

    if (out_has_cast_light)
        *out_has_cast_light = any_light;

    for (auto &e : emitters)
        obs_source_release(e.src);
    return true;
}

} // namespace plexus::glow

void register_plexus_glow_atmosphere_source()
{
    static obs_source_info info{};
    info.id = kSourceId;
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = [](void *) { return obs_module_text("Atmosphere.Name"); };
    info.create = atmo_create;
    info.destroy = atmo_destroy;
    info.update = atmo_update;
    info.video_tick = atmo_tick;
    info.video_render = atmo_render_standalone;
    info.get_defaults = atmo_defaults;
    info.get_properties = atmo_properties;
    info.get_width = [](void *) { return 1920u; };
    info.get_height = [](void *) { return 1080u; };
    obs_register_source(&info);
}
