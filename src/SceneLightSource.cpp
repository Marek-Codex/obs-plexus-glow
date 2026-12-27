#include "SceneLightSource.hpp"
#include "GlowCommon.hpp"

#include <graphics/image-file.h>
#include <graphics/matrix4.h>
#include <util/bmem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

using namespace plexus::glow;

constexpr const char *kSourceId = "plexus_glow_light_source";
constexpr const char *kPreset = "quick_preset";
constexpr const char *kLightMode = "light_mode";
constexpr const char *kOpacity = "opacity";
constexpr const char *kColor = "color";
constexpr const char *kEdgeColor = "edge_color";
constexpr const char *kSurfaceLighting = "surface_lighting";
constexpr const char *kBrightness = "brightness_ev";
constexpr const char *kWashIntensity = "wash_intensity";
constexpr const char *kWashBlend = "wash_blend";
constexpr const char *kDarkness = "darkness";
constexpr const char *kCoverageFull = "coverage_full";
constexpr const char *kSoftness = "softness";
constexpr const char *kTilt = "tilt_deg";
constexpr const char *kFalloff = "falloff";
constexpr const char *kGoboScale = "gobo_scale";
constexpr const char *kGoboAmount = "gobo_amount";
constexpr const char *kSlatCount = "slat_count";
constexpr const char *kSlatOpen = "slat_open";
constexpr const char *kSlatFan = "slat_fan";
constexpr const char *kCausticSpeed = "caustic_speed";
constexpr const char *kRaysAmount = "rays_amount";
constexpr const char *kRaysWidth = "rays_width";
constexpr const char *kRaysDetail = "rays_detail";
constexpr const char *kRaysSpeed = "rays_speed";
constexpr const char *kRaysDrift = "rays_drift";
constexpr const char *kRaysOpposing = "rays_opposing";
constexpr const char *kRaysFading = "rays_fading";
constexpr const char *kShowGuide = "show_guide";

// Canopy controls
constexpr const char *kCanopyPreset = "canopy_preset";
constexpr const char *kCanopyCoverage = "canopy_coverage";
constexpr const char *kCanopyCurve = "canopy_curve";
constexpr const char *kCanopyForks = "canopy_forks";
constexpr const char *kCanopyClumping = "canopy_clumping";
constexpr const char *kCanopyLeafSize = "canopy_leaf_size";
constexpr const char *kCanopySeed = "canopy_seed";
constexpr const char *kCanopyScale = "canopy_scale";
constexpr const char *kCanopyRotation = "canopy_rotation";
constexpr const char *kLeafSoftness = "leaf_softness";
constexpr const char *kLeafDepth = "leaf_depth";
constexpr const char *kLeafSpeed = "leaf_speed";
constexpr const char *kLeafSway = "leaf_sway";
constexpr const char *kLeafShimmer = "leaf_shimmer";
constexpr const char *kLeafShadowColor = "leaf_shadow_color";
constexpr const char *kLeafShadowLevel = "leaf_shadow_level";
constexpr const char *kLeafTint = "leaf_tint";
constexpr const char *kLeafEdgeAmount = "leaf_edge_amount";
constexpr const char *kLeafVariation = "leaf_variation";

// Custom Image Gobo controls
constexpr const char *kCustomGoboPath = "custom_gobo_path";
constexpr const char *kCustomGoboStyle = "custom_gobo_style";

// Studio Color Temperature, Solo / Mute & Animated Light Behaviors
constexpr const char *kColorMode = "color_mode";         // 0=RGB, 1=Kelvin
constexpr const char *kKelvinTemp = "kelvin_temp";       // 2000..12000 K
constexpr const char *kKelvinTint = "kelvin_tint";       // -1..1 G/M
constexpr const char *kSoloLight = "solo_light";
constexpr const char *kMuteLight = "mute_light";
constexpr const char *kBehaviorMode = "behavior_mode";   // 0..9
constexpr const char *kBehaviorSpeed = "behavior_speed";
constexpr const char *kBehaviorAmount = "behavior_amount";
constexpr const char *kBehaviorPhase = "behavior_phase";

struct LightData {
    obs_source_t *source = nullptr;
    std::mutex mutex;
    bool show_guide = false;
    uint32_t guide_color = 0xFFFFA03C; // ABGR for #3CA0FF
    std::string custom_gobo_path;
    int custom_gobo_style = 0;

    // Graphics-thread-only custom gobo image cache
    gs_image_file_ex_t gobo_img{};
    bool gobo_img_loaded = false;
    std::string loaded_gobo_path;

    gs_texture_t *ensure_gobo_texture()
    {
        std::string want_path;
        {
            std::lock_guard<std::mutex> lk(mutex);
            want_path = custom_gobo_path;
        }
        if (want_path == loaded_gobo_path)
            return gobo_img_loaded ? gobo_img.texture : nullptr;
        if (gobo_img_loaded) {
            gs_image_file_ex_free(&gobo_img);
            gobo_img = {};
            gobo_img_loaded = false;
        }
        loaded_gobo_path = want_path;
        if (want_path.empty())
            return nullptr;
        gs_image_file_ex_init(&gobo_img, want_path.c_str(), GS_IMAGE_ALPHA_STRAIGHT);
        gs_image_file_ex_init_texture(&gobo_img);
        if (gobo_img.loaded && gobo_img.texture) {
            gobo_img_loaded = true;
            return gobo_img.texture;
        }
        gs_image_file_ex_free(&gobo_img);
        gobo_img = {};
        return nullptr;
    }

    void release_gobo_gpu()
    {
        if (gobo_img_loaded) {
            gs_image_file_ex_free(&gobo_img);
            gobo_img = {};
            gobo_img_loaded = false;
        }
        loaded_gobo_path.clear();
    }
};

struct CanopyGpuCache {
    std::array<uint32_t, 6> key{};
    bool has_key = false;
    gs_vertbuffer_t *vb = nullptr;
    gs_indexbuffer_t *ib = nullptr;
    uint32_t num_indices = 0;

    gs_texrender_t *raw_rt = nullptr;
    gs_texrender_t *mip_mid_rt = nullptr;
    gs_texrender_t *mip_soft_rt = nullptr;
    gs_texrender_t *resolved_rt = nullptr;

    gs_eparam_t *pClock = nullptr;
    gs_eparam_t *pScale = nullptr;
    gs_eparam_t *pAngle = nullptr;
    gs_eparam_t *pSway = nullptr;
    gs_eparam_t *pFlutter = nullptr;
    gs_eparam_t *pDepth = nullptr;
    gs_eparam_t *pSoftness = nullptr;
    gs_eparam_t *pWindow = nullptr;
    gs_eparam_t *pRawTex = nullptr;
    gs_eparam_t *pMipIn = nullptr;
    gs_eparam_t *pMipMid = nullptr;
    gs_eparam_t *pMipSoft = nullptr;
    gs_eparam_t *pMipTexel = nullptr;
    gs_effect_t *cached_fx = nullptr;

    void release_gpu()
    {
        if (vb) {
            gs_vertexbuffer_destroy(vb);
            vb = nullptr;
        }
        if (ib) {
            gs_indexbuffer_destroy(ib);
            ib = nullptr;
        }
        destroy_target(raw_rt);
        destroy_target(mip_mid_rt);
        destroy_target(mip_soft_rt);
        destroy_target(resolved_rt);
        has_key = false;
        num_indices = 0;
        cached_fx = nullptr;
    }
};

// Graphics-thread-only shared canopy cache.
CanopyGpuCache g_canopy_gpu;

void cache_canopy_params(gs_effect_t *fx)
{
    if (g_canopy_gpu.cached_fx == fx)
        return;
    g_canopy_gpu.cached_fx = fx;
    g_canopy_gpu.pClock = gs_effect_get_param_by_name(fx, "canopy_clock");
    g_canopy_gpu.pScale = gs_effect_get_param_by_name(fx, "canopy_scale");
    g_canopy_gpu.pAngle = gs_effect_get_param_by_name(fx, "canopy_angle");
    g_canopy_gpu.pSway = gs_effect_get_param_by_name(fx, "canopy_sway");
    g_canopy_gpu.pFlutter = gs_effect_get_param_by_name(fx, "canopy_flutter");
    g_canopy_gpu.pDepth = gs_effect_get_param_by_name(fx, "canopy_depth");
    g_canopy_gpu.pSoftness = gs_effect_get_param_by_name(fx, "canopy_softness");
    g_canopy_gpu.pWindow = gs_effect_get_param_by_name(fx, "canopy_window");
    g_canopy_gpu.pRawTex = gs_effect_get_param_by_name(fx, "canopy_raw_tex");
    g_canopy_gpu.pMipIn = gs_effect_get_param_by_name(fx, "canopy_mip_in");
    g_canopy_gpu.pMipMid = gs_effect_get_param_by_name(fx, "canopy_mip_mid");
    g_canopy_gpu.pMipSoft = gs_effect_get_param_by_name(fx, "canopy_mip_soft");
    g_canopy_gpu.pMipTexel = gs_effect_get_param_by_name(fx, "mip_texel");
}

void rebuild_canopy_vb(const GlowCanopyParams &params)
{
    if (g_canopy_gpu.vb) {
        gs_vertexbuffer_destroy(g_canopy_gpu.vb);
        g_canopy_gpu.vb = nullptr;
    }
    if (g_canopy_gpu.ib) {
        gs_indexbuffer_destroy(g_canopy_gpu.ib);
        g_canopy_gpu.ib = nullptr;
    }
    g_canopy_gpu.num_indices = 0;

    GlowCanopyMesh *mesh = glow_canopy_generate(&params);
    if (!mesh)
        return;
    const size_t nv = glow_canopy_vertex_count(mesh);
    const size_t ni = glow_canopy_index_count(mesh);
    if (nv == 0 || ni == 0) {
        glow_canopy_free(mesh);
        return;
    }

    struct gs_vb_data *vb_data = gs_vbdata_create();
    vb_data->num = nv;
    // libobs vec3 is 16 bytes (x,y,z,w); Rust emits 4 floats per vertex.
    vb_data->points = static_cast<vec3 *>(bmalloc(sizeof(vec3) * nv));
    std::memcpy(vb_data->points, glow_canopy_points_ptr(mesh), sizeof(vec3) * nv);

    vb_data->num_tex = 2;
    vb_data->tvarray = static_cast<gs_tvertarray *>(bzalloc(sizeof(gs_tvertarray) * 2));
    vb_data->tvarray[0].width = 4;
    vb_data->tvarray[0].array = bmalloc(sizeof(vec4) * nv);
    std::memcpy(vb_data->tvarray[0].array, glow_canopy_shape_ptr(mesh), sizeof(vec4) * nv);
    vb_data->tvarray[1].width = 4;
    vb_data->tvarray[1].array = bmalloc(sizeof(vec4) * nv);
    std::memcpy(vb_data->tvarray[1].array, glow_canopy_motion_ptr(mesh), sizeof(vec4) * nv);

    g_canopy_gpu.vb = gs_vertexbuffer_create(vb_data, 0);

    uint32_t *indices = static_cast<uint32_t *>(bmalloc(sizeof(uint32_t) * ni));
    std::memcpy(indices, glow_canopy_indices_ptr(mesh), sizeof(uint32_t) * ni);
    g_canopy_gpu.ib = gs_indexbuffer_create(GS_UNSIGNED_LONG, indices, ni, 0);
    g_canopy_gpu.num_indices = static_cast<uint32_t>(ni);

    glow_canopy_free(mesh);
}

void light_defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, kPreset, 0);
    obs_data_set_default_int(s, kLightMode, GLOW_LIGHT_SPOTLIGHT);
    obs_data_set_default_double(s, kOpacity, 1.0);
    obs_data_set_default_int(s, kColor, argb_to_obs_abgr(0xFFFFF2DC));
    obs_data_set_default_int(s, kEdgeColor, argb_to_obs_abgr(0xFFFF9048));
    obs_data_set_default_bool(s, kSurfaceLighting, true);
    obs_data_set_default_double(s, kBrightness, 0.55);
    obs_data_set_default_double(s, kWashIntensity, 0.45);
    obs_data_set_default_int(s, kWashBlend, 1);
    obs_data_set_default_double(s, kDarkness, 1.25);
    obs_data_set_default_double(s, kCoverageFull, 0.0);
    obs_data_set_default_double(s, kSoftness, 0.35);
    obs_data_set_default_double(s, kTilt, 32.0);
    obs_data_set_default_double(s, kFalloff, 0.25);
    obs_data_set_default_double(s, kGoboScale, 1.0);
    obs_data_set_default_double(s, kGoboAmount, 0.85);
    obs_data_set_default_double(s, kSlatCount, 10.0);
    obs_data_set_default_double(s, kSlatOpen, 0.45);
    obs_data_set_default_double(s, kSlatFan, 0.15);
    obs_data_set_default_double(s, kCausticSpeed, 0.85);
    obs_data_set_default_double(s, kRaysAmount, 0.0);
    obs_data_set_default_double(s, kRaysWidth, 0.35);
    obs_data_set_default_double(s, kRaysDetail, 0.80);
    obs_data_set_default_double(s, kRaysSpeed, 0.18);
    obs_data_set_default_double(s, kRaysDrift, 0.30);
    obs_data_set_default_double(s, kRaysOpposing, 0.50);
    obs_data_set_default_double(s, kRaysFading, 0.30);
    obs_data_set_default_bool(s, kShowGuide, false);

    obs_data_set_default_int(s, kCanopyPreset, 0);
    obs_data_set_default_double(s, kCanopyCoverage, 0.49);
    obs_data_set_default_double(s, kCanopyCurve, 0.72);
    obs_data_set_default_double(s, kCanopyForks, 0.70);
    obs_data_set_default_double(s, kCanopyClumping, 0.77);
    obs_data_set_default_double(s, kCanopyLeafSize, 1.49);
    obs_data_set_default_int(s, kCanopySeed, 1114847375);
    obs_data_set_default_double(s, kCanopyScale, 0.90);
    obs_data_set_default_double(s, kCanopyRotation, 119.0);
    obs_data_set_default_double(s, kLeafSoftness, 0.42);
    obs_data_set_default_double(s, kLeafDepth, 0.60);
    obs_data_set_default_double(s, kLeafSpeed, 0.20);
    obs_data_set_default_double(s, kLeafSway, 0.30);
    obs_data_set_default_double(s, kLeafShimmer, 0.30);
    obs_data_set_default_int(s, kLeafShadowColor, argb_to_obs_abgr(0xFF8FB2D2));
    obs_data_set_default_double(s, kLeafShadowLevel, 0.48);
    obs_data_set_default_int(s, kLeafTint, argb_to_obs_abgr(0xFF80BF8F));
    obs_data_set_default_double(s, kLeafEdgeAmount, 0.30);
    obs_data_set_default_double(s, kLeafVariation, 0.25);

    obs_data_set_default_string(s, kCustomGoboPath, "");
    obs_data_set_default_int(s, kCustomGoboStyle, 0);

    obs_data_set_default_int(s, kColorMode, 0);
    obs_data_set_default_double(s, kKelvinTemp, 5600.0);
    obs_data_set_default_double(s, kKelvinTint, 0.0);
    obs_data_set_default_bool(s, kSoloLight, false);
    obs_data_set_default_bool(s, kMuteLight, false);
    obs_data_set_default_int(s, kBehaviorMode, GLOW_BEHAVIOR_NONE);
    obs_data_set_default_double(s, kBehaviorSpeed, 1.0);
    obs_data_set_default_double(s, kBehaviorAmount, 0.85);
    obs_data_set_default_double(s, kBehaviorPhase, 0.0);
}

void light_update(void *data, obs_data_t *s)
{
    auto *d = static_cast<LightData *>(data);
    std::lock_guard<std::mutex> lk(d->mutex);
    d->show_guide = obs_data_get_bool(s, kShowGuide);
    if (obs_data_get_int(s, kColorMode) == 1) {
        float rgb[3]{};
        glow_kelvin_to_srgb(static_cast<float>(obs_data_get_double(s, kKelvinTemp)),
                            static_cast<float>(obs_data_get_double(s, kKelvinTint)), rgb);
        const uint32_t r = static_cast<uint32_t>(std::clamp(rgb[0], 0.0f, 1.0f) * 255.0f);
        const uint32_t g = static_cast<uint32_t>(std::clamp(rgb[1], 0.0f, 1.0f) * 255.0f);
        const uint32_t b = static_cast<uint32_t>(std::clamp(rgb[2], 0.0f, 1.0f) * 255.0f);
        d->guide_color = 0xFF000000u | (b << 16) | (g << 8) | r;
    } else {
        d->guide_color = static_cast<uint32_t>(obs_data_get_int(s, kColor));
    }
    const char *gp = obs_data_get_string(s, kCustomGoboPath);
    d->custom_gobo_path = gp ? gp : "";
    d->custom_gobo_style = static_cast<int>(obs_data_get_int(s, kCustomGoboStyle));
}

void *light_create(obs_data_t *s, obs_source_t *source)
{
    auto *d = new LightData();
    d->source = source;
    light_update(d, s);
    return d;
}

void light_destroy(void *data)
{
    auto *d = static_cast<LightData *>(data);
    if (d->gobo_img_loaded) {
        obs_enter_graphics();
        d->release_gobo_gpu();
        obs_leave_graphics();
    }
    delete d;
}

void light_render(void *data, gs_effect_t *)
{
    auto *d = static_cast<LightData *>(data);
    if (is_compositor_capturing_base())
        return;
    bool show_guide = false;
    uint32_t col = 0;
    {
        std::lock_guard<std::mutex> lk(d->mutex);
        show_guide = d->show_guide;
        col = d->guide_color;
    }
    if (!show_guide)
        return;

    // Lightweight #3CA0FF placement crosshair / ring gizmo inside OBS preview.
    gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
    gs_eparam_t *pCol = gs_effect_get_param_by_name(solid, "color");
    vec4 rgba = obs_abgr_to_vec4_with_alpha(col, 0.65f);
    gs_effect_set_vec4(pCol, &rgba);
    while (gs_effect_loop(solid, "Solid")) {
        gs_render_start(true);
        constexpr int segs = 48;
        for (int i = 0; i <= segs; ++i) {
            const float a = static_cast<float>(i) * (6.2831853f / segs);
            gs_vertex2f(256.0f + std::cos(a) * 240.0f, 256.0f + std::sin(a) * 240.0f);
        }
        gs_render_stop(GS_LINESTRIP);

        gs_render_start(true);
        gs_vertex2f(256.0f, 16.0f);
        gs_vertex2f(256.0f, 496.0f);
        gs_vertex2f(16.0f, 256.0f);
        gs_vertex2f(496.0f, 256.0f);
        gs_render_stop(GS_LINES);
    }
}

bool light_mode_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const int mode = static_cast<int>(obs_data_get_int(s, kLightMode));
    const bool is_spot = (mode == GLOW_LIGHT_SPOTLIGHT);
    const bool is_wash = (mode == GLOW_LIGHT_WASH);
    const bool is_canopy = (mode == GLOW_LIGHT_CANOPY);
    const bool is_custom_gobo = (mode == GLOW_LIGHT_CUSTOM_GOBO);
    const bool is_gobo = (mode >= GLOW_LIGHT_BLINDS);
    const bool is_slats = (mode == GLOW_LIGHT_BLINDS || mode == GLOW_LIGHT_CYBER_GRID);
    const bool is_caustic = (mode == GLOW_LIGHT_CAUSTICS);

    auto show = [&](const char *k, bool v) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, v);
    };

    show(kBrightness, !is_wash);
    show(kWashIntensity, is_wash);
    show(kWashBlend, is_wash);
    show(kDarkness, is_spot);
    show(kTilt, is_spot);
    show(kFalloff, !is_wash);
    show(kCoverageFull, mode >= GLOW_LIGHT_DIRECTIONAL);
    show(kEdgeColor, is_spot || is_canopy);
    show("grp_canopy", is_canopy);
    show("grp_gobo", is_gobo);
    show(kSlatCount, is_slats);
    show(kSlatOpen, is_slats);
    show(kSlatFan, mode == GLOW_LIGHT_BLINDS);
    show(kCausticSpeed, is_caustic);
    show(kCustomGoboPath, is_custom_gobo);
    show(kCustomGoboStyle, is_custom_gobo);
    const bool is_kelvin = (obs_data_get_int(s, kColorMode) == 1);
    show(kColor, !is_kelvin);
    show(kKelvinTemp, is_kelvin);
    show(kKelvinTint, is_kelvin);
    const bool is_anim = (obs_data_get_int(s, kBehaviorMode) > 0);
    show(kBehaviorSpeed, is_anim);
    show(kBehaviorAmount, is_anim);
    show(kBehaviorPhase, is_anim);
    show("grp_rays", !is_wash);
    return true;
}

bool light_preset_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const int pid = static_cast<int>(obs_data_get_int(s, kPreset));
    if (pid <= 0)
        return false;
    GlowLightPresetOut out{};
    if (!glow_apply_light_preset(pid, &out))
        return false;
    obs_data_set_int(s, kLightMode, out.light_mode);
    obs_data_set_int(s, kColor, argb_to_obs_abgr(out.color_argb));
    obs_data_set_int(s, kEdgeColor, argb_to_obs_abgr(out.edge_color_argb));
    obs_data_set_int(s, kLeafShadowColor, argb_to_obs_abgr(out.leaf_shadow_color_argb));
    obs_data_set_int(s, kLeafTint, argb_to_obs_abgr(out.leaf_tint_argb));
    obs_data_set_double(s, kBrightness, out.brightness_ev);
    obs_data_set_double(s, kDarkness, out.darkness);
    obs_data_set_double(s, kSoftness, out.softness);
    obs_data_set_double(s, kTilt, out.tilt_deg);
    obs_data_set_double(s, kFalloff, out.falloff);
    obs_data_set_double(s, kWashIntensity, out.wash_intensity);
    obs_data_set_int(s, kWashBlend, out.wash_blend);
    obs_data_set_double(s, kCoverageFull, out.coverage_full);
    obs_data_set_double(s, kOpacity, out.opacity);
    obs_data_set_double(s, kGoboScale, out.gobo_scale);
    obs_data_set_double(s, kGoboAmount, out.gobo_amount);
    obs_data_set_double(s, kSlatCount, out.slat_count);
    obs_data_set_double(s, kSlatOpen, out.slat_open);
    obs_data_set_double(s, kSlatFan, out.slat_fan);
    obs_data_set_double(s, kRaysAmount, out.rays_amount);
    obs_data_set_double(s, kRaysWidth, out.rays_width);
    obs_data_set_double(s, kRaysDetail, out.rays_detail);
    obs_data_set_double(s, kRaysSpeed, out.rays_speed);
    obs_data_set_int(s, kPreset, 0);
    light_mode_changed(p, nullptr, s);
    return true;
}

bool canopy_preset_clicked(obs_properties_t *p, obs_property_t *, void *data)
{
    auto *d = static_cast<LightData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const int pid = static_cast<int>(obs_data_get_int(s, kCanopyPreset));
    GlowCanopyParams cp{};
    float soft = 0.42f, dep = 0.6f, sc = 0.9f, rot = 119.0f;
    glow_canopy_preset(pid, &cp, &soft, &dep, &sc, &rot);
    obs_data_set_double(s, kCanopyCoverage, cp.coverage);
    obs_data_set_double(s, kCanopyCurve, cp.curve);
    obs_data_set_double(s, kCanopyForks, cp.forks);
    obs_data_set_double(s, kCanopyClumping, cp.clumping);
    obs_data_set_double(s, kCanopyLeafSize, cp.leaf_size);
    obs_data_set_int(s, kCanopySeed, static_cast<long long>(cp.seed));
    obs_data_set_double(s, kLeafSoftness, soft);
    obs_data_set_double(s, kLeafDepth, dep);
    obs_data_set_double(s, kCanopyScale, sc);
    obs_data_set_double(s, kCanopyRotation, rot);
    obs_source_update(d->source, s);
    obs_data_release(s);
    (void)p;
    return true;
}

bool canopy_shuffle_clicked(obs_properties_t *, obs_property_t *, void *data)
{
    auto *d = static_cast<LightData *>(data);
    if (!d || !d->source)
        return false;
    obs_data_t *s = obs_source_get_settings(d->source);
    const uint32_t seed = static_cast<uint32_t>(obs_data_get_int(s, kCanopySeed));
    obs_data_set_int(s, kCanopySeed, static_cast<long long>(glow_canopy_shuffle_seed(seed)));
    obs_source_update(d->source, s);
    obs_data_release(s);
    return true;
}

obs_properties_t *light_properties(void *data)
{
    obs_properties_t *p = obs_properties_create();
    obs_property_t *pr = obs_properties_add_list(p, kPreset, "Quick Preset",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(pr, "-- Select Preset --", 0);
    for (int i = 1; i <= 8; ++i) {
        GlowLightPresetOut lp{};
        if (glow_apply_light_preset(i, &lp))
            obs_property_list_add_int(pr, lp.name, i);
    }
    obs_property_set_modified_callback(pr, light_preset_changed);

    obs_property_t *mode = obs_properties_add_list(p, kLightMode, "Light & Gobo Mode",
                                                   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(mode, "Spotlight (3D Cone)", GLOW_LIGHT_SPOTLIGHT);
    obs_property_list_add_int(mode, "Light Wash", GLOW_LIGHT_WASH);
    obs_property_list_add_int(mode, "Directional Beam", GLOW_LIGHT_DIRECTIONAL);
    obs_property_list_add_int(mode, "Foliage Canopy (GPU Mesh)", GLOW_LIGHT_CANOPY);
    obs_property_list_add_int(mode, "Window Blinds / Venetian Gobo", GLOW_LIGHT_BLINDS);
    obs_property_list_add_int(mode, "Cyber Slits / Grid Gobo", GLOW_LIGHT_CYBER_GRID);
    obs_property_list_add_int(mode, "Water Caustics", GLOW_LIGHT_CAUSTICS);
    obs_property_list_add_int(mode, "Custom Image Gobo", GLOW_LIGHT_CUSTOM_GOBO);
    obs_property_set_modified_callback(mode, light_mode_changed);

    obs_properties_add_bool(p, kShowGuide, "Show Placement Gizmo in Preview");
    obs_properties_add_bool(p, kSoloLight, "Solo This Light");
    obs_properties_add_bool(p, kMuteLight, "Mute This Light");

    obs_properties_t *ls = obs_properties_create();
    obs_properties_add_float_slider(ls, kOpacity, "Opacity", 0.0, 1.0, 0.01);
    obs_property_t *cm = obs_properties_add_list(ls, kColorMode, "Color Mode",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(cm, "RGB Picker", 0);
    obs_property_list_add_int(cm, "Studio Kelvin Temperature", 1);
    obs_property_set_modified_callback(cm, light_mode_changed);
    obs_properties_add_color(ls, kColor, "Light Color");
    obs_property_t *kt = obs_properties_add_float_slider(ls, kKelvinTemp, "Color Temperature", 2000.0, 12000.0, 50.0);
    obs_property_float_set_suffix(kt, " K");
    obs_properties_add_float_slider(ls, kKelvinTint, "Green / Magenta Tint", -1.0, 1.0, 0.02);
    obs_properties_add_color(ls, kEdgeColor, "Transition / Fringe Color");
    obs_properties_add_bool(ls, kSurfaceLighting, "Light Surfaces");
    obs_property_t *ev = obs_properties_add_float_slider(ls, kBrightness, "Intensity", 0.0, 2.5, 0.02);
    obs_property_float_set_suffix(ev, " EV");
    obs_properties_add_float_slider(ls, kWashIntensity, "Wash Intensity", 0.0, 1.0, 0.01);
    obs_property_t *wb = obs_properties_add_list(ls, kWashBlend, "Wash Blend",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(wb, "Add", 0);
    obs_property_list_add_int(wb, "Screen", 1);
    obs_property_list_add_int(wb, "Color Dodge", 2);
    obs_properties_add_float_slider(ls, kDarkness, "Outside Darkness", 0.0, 8.0, 0.05);
    obs_properties_add_float_slider(ls, kCoverageFull, "Full-Scene Coverage", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ls, kSoftness, "Edge Softness", 0.01, 1.0, 0.01);
    obs_properties_add_float_slider(ls, kTilt, "Tilt Angle", 0.0, 80.0, 1.0);
    obs_properties_add_float_slider(ls, kFalloff, "Distance Falloff", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_light", "Light & Shape", OBS_GROUP_NORMAL, ls);

    obs_properties_t *gb = obs_properties_create();
    obs_properties_add_float_slider(gb, kGoboAmount, "Gobo Contrast", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(gb, kGoboScale, "Gobo Scale", 0.25, 4.0, 0.05);
    obs_properties_add_float_slider(gb, kSlatCount, "Slat / Grid Count", 2.0, 28.0, 1.0);
    obs_properties_add_float_slider(gb, kSlatOpen, "Open Ratio", 0.05, 0.95, 0.01);
    obs_properties_add_float_slider(gb, kSlatFan, "Perspective Fan", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(gb, kCausticSpeed, "Wave Speed", 0.0, 4.0, 0.05);
    obs_properties_add_path(gb, kCustomGoboPath, "Gobo Image File", OBS_PATH_FILE,
                            "Images (*.png *.jpg *.jpeg *.bmp *.tga *.webp *.gif)", nullptr);
    obs_property_t *cgs = obs_properties_add_list(gb, kCustomGoboStyle, "Custom Gobo Style",
                                                  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(cgs, "Cookie Mask (Bright Passes Light)", 0);
    obs_property_list_add_int(cgs, "Shadow Silhouette (Opaque Blocks Light)", 1);
    obs_property_list_add_int(cgs, "Stained Glass (Full Color Projection)", 2);
    obs_properties_add_group(p, "grp_gobo", "Gobo Pattern", OBS_GROUP_NORMAL, gb);

    obs_properties_t *cn = obs_properties_create();
    obs_property_t *cp = obs_properties_add_list(cn, kCanopyPreset, "Canopy Preset",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    const char *cnames[] = {"Default Sunlit Canopy", "Soft Garden Shade", "Fine Birch Branches",
                            "Broad Tropical Boughs", "Open Forest Clearing", "Deep Layered Pergola"};
    for (int i = 0; i < 6; ++i)
        obs_property_list_add_int(cp, cnames[i], i);
    obs_properties_add_button2(cn, "btn_apply_canopy", "Apply Canopy Preset", canopy_preset_clicked, data);
    obs_properties_add_button2(cn, "btn_shuffle_canopy", "Shuffle Canopy Seed", canopy_shuffle_clicked, data);
    obs_properties_add_float_slider(cn, kCanopyCoverage, "Coverage", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kCanopyCurve, "Branch Curves", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kCanopyForks, "Branching", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kCanopyClumping, "Leaf Clumping", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kCanopyLeafSize, "Leaf Size", 0.5, 1.5, 0.01);
    obs_properties_add_float_slider(cn, kCanopyScale, "Pattern Scale", 0.5, 2.0, 0.01);
    obs_properties_add_float_slider(cn, kCanopyRotation, "Pattern Angle", -180.0, 180.0, 1.0);
    obs_properties_add_float_slider(cn, kLeafSoftness, "Shadow Softness", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kLeafDepth, "Layer Variation", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kLeafSpeed, "Wind Speed", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kLeafSway, "Wind Strength", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kLeafShimmer, "Leaf Flutter", 0.0, 1.0, 0.01);
    obs_properties_add_color(cn, kLeafShadowColor, "Shadow Color");
    obs_properties_add_float_slider(cn, kLeafShadowLevel, "Shade Brightness", 0.0, 1.0, 0.01);
    obs_properties_add_color(cn, kLeafTint, "Reflected Leaf Tint");
    obs_properties_add_float_slider(cn, kLeafVariation, "Reflected Tint Amount", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(cn, kLeafEdgeAmount, "Penumbra Tint", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_canopy", "Foliage Canopy", OBS_GROUP_NORMAL, cn);

    obs_properties_t *ry = obs_properties_create();
    obs_properties_add_float_slider(ry, kRaysAmount, "Amount", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysWidth, "Ray Width", 0.05, 1.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysDetail, "Detail", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysSpeed, "Drift Speed", 0.0, 2.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysDrift, "Ray Sway", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysOpposing, "Crossing Rays", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(ry, kRaysFading, "Ray Fading", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_rays", "Volumetric God Rays", OBS_GROUP_NORMAL, ry);

    obs_properties_t *bh = obs_properties_create();
    obs_property_t *bm = obs_properties_add_list(bh, kBehaviorMode, "Behavior",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    const char *bnames[] = {
        "Static",
        "Candle / Firelight",
        "Faulty Neon Sign",
        "Thunderstorm Lightning",
        "Police / Emergency Strobe",
        "Smooth Breathing",
        "CRT / Television Flicker",
        "Rotating Lighthouse",
        "Passing Street Traffic",
        "Underwater Aquarium",
    };
    for (int i = 0; i < 10; ++i)
        obs_property_list_add_int(bm, bnames[i], i);
    obs_property_set_modified_callback(bm, light_mode_changed);
    obs_properties_add_float_slider(bh, kBehaviorSpeed, "Speed", 0.1, 4.0, 0.05);
    obs_properties_add_float_slider(bh, kBehaviorAmount, "Intensity", 0.0, 1.0, 0.02);
    obs_properties_add_float_slider(bh, kBehaviorPhase, "Phase / Seed Offset", 0.0, 10.0, 0.1);
    obs_properties_add_group(p, "grp_behavior", "Animated Behavior", OBS_GROUP_NORMAL, bh);

    obs_data_t *s = data ? obs_source_get_settings(static_cast<LightData *>(data)->source)
                         : obs_data_create();
    if (!data)
        light_defaults(s);
    light_mode_changed(p, nullptr, s);
    obs_data_release(s);
    return p;
}

struct LightEntry {
    obs_source_t *src = nullptr;
    float cx = 0.0f, cy = 0.0f, radius = 0.0f, dir_deg = 0.0f;
};

void scan_scene_lights(obs_scene_t *scene, const matrix4 &parent, unsigned depth,
                       std::vector<LightEntry> &out)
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
        if (is_glow_light_source(src)) {
            matrix4 box{}, world{};
            obs_sceneitem_force_update_transform(item);
            obs_sceneitem_get_box_transform(item, &box);
            matrix4_mul(&world, &box, &parent);
            vec3 a, b, c, m;
            vec3_set(&a, 0.0f, 0.0f, 0.0f);
            vec3_set(&b, 1.0f, 0.0f, 0.0f);
            vec3_set(&c, 0.0f, 1.0f, 0.0f);
            vec3_set(&m, 0.5f, 0.5f, 0.0f);
            vec3_transform(&a, &a, &world);
            vec3_transform(&b, &b, &world);
            vec3_transform(&c, &c, &world);
            vec3_transform(&m, &m, &world);
            const float rad = 0.5f * std::min(std::hypot(b.x - a.x, b.y - a.y),
                                              std::hypot(c.x - a.x, c.y - a.y));
            if (std::isfinite(rad) && rad > 1.0f) {
                LightEntry e;
                e.src = src;
                e.cx = m.x;
                e.cy = m.y;
                e.radius = rad;
                e.dir_deg = std::atan2(b.y - a.y, b.x - a.x) * 57.295779513f;
                out.push_back(e);
            }
        } else if (obs_sceneitem_is_group(item)) {
            matrix4 draw{}, nested_parent{};
            obs_sceneitem_get_draw_transform(item, &draw);
            matrix4_mul(&nested_parent, &draw, &parent);
            scan_scene_lights(obs_sceneitem_group_get_scene(item), nested_parent, depth + 1, out);
        }
    }

    for (obs_sceneitem_t *item : items)
        obs_sceneitem_release(item);
}

} // namespace

namespace plexus::glow {

size_t resolve_scene_lights(obs_scene_t *scene, uint32_t canvas_w, uint32_t canvas_h,
                            float subject_depth, float shadow_amount, bool shadow_follow,
                            float shadow_scale, float shadow_distance, float shadow_angle_deg,
                            float shadow_softness, ResolvedSceneLight out_lights[kMaxSceneLights])
{
    for (size_t i = 0; i < kMaxSceneLights; ++i)
        out_lights[i] = ResolvedSceneLight{};
    if (!scene || canvas_w == 0 || canvas_h == 0)
        return 0;

    std::vector<LightEntry> found;
    matrix4 ident{};
    matrix4_identity(&ident);
    scan_scene_lights(scene, ident, 0, found);
    if (found.empty())
        return 0;

    // OBS enumerates items back-to-front; reverse so topmost visible light is Primary Key Light [0].
    std::reverse(found.begin(), found.end());

    // Honor Solo / Mute flags across all visible Plexus Scene Lights.
    bool any_solo = false;
    std::vector<LightEntry> active_entries;
    active_entries.reserve(found.size());
    for (const LightEntry &e : found) {
        obs_data_t *s = obs_source_get_settings(e.src);
        if (!s)
            continue;
        if (obs_data_get_bool(s, kSoloLight))
            any_solo = true;
        obs_data_release(s);
    }
    for (const LightEntry &e : found) {
        obs_data_t *s = obs_source_get_settings(e.src);
        if (!s)
            continue;
        const bool muted = obs_data_get_bool(s, kMuteLight);
        const bool solo = obs_data_get_bool(s, kSoloLight);
        obs_data_release(s);
        if (any_solo ? (solo && !muted) : !muted)
            active_entries.push_back(e);
    }
    if (active_entries.empty())
        return 0;

    const double now_sec = glow_animation_seconds();
    const size_t n = std::min(active_entries.size(), kMaxSceneLights);
    size_t count = 0;

    for (size_t i = 0; i < n; ++i) {
        const LightEntry &e = active_entries[i];
        obs_data_t *s = obs_source_get_settings(e.src);
        if (!s)
            continue;

        ResolvedSceneLight &out = out_lights[count++];
        out.present = true;
        out.source = e.src;
        out.center_x_uv = e.cx / static_cast<float>(canvas_w);
        out.center_y_uv = e.cy / static_cast<float>(canvas_h);
        out.radius_norm = std::max(0.01f, e.radius / static_cast<float>(canvas_h));
        out.direction_deg = e.dir_deg;

        GlowSpotlightInput &inp = out.input;
        inp.light_mode = static_cast<int32_t>(obs_data_get_int(s, kLightMode));
        inp.canvas_w = static_cast<float>(canvas_w);
        inp.canvas_h = static_cast<float>(canvas_h);
        inp.center_x_uv = out.center_x_uv;
        inp.center_y_uv = out.center_y_uv;
        inp.radius_norm = out.radius_norm;
        inp.direction_deg = out.direction_deg;
        inp.tilt_deg = static_cast<float>(obs_data_get_double(s, kTilt));
        inp.softness = static_cast<float>(obs_data_get_double(s, kSoftness));
        inp.falloff = static_cast<float>(obs_data_get_double(s, kFalloff));
        inp.brightness_ev = static_cast<float>(obs_data_get_double(s, kBrightness));
        inp.darkness = static_cast<float>(obs_data_get_double(s, kDarkness));
        inp.opacity = static_cast<float>(obs_data_get_double(s, kOpacity));
        inp.surface_lighting = obs_data_get_bool(s, kSurfaceLighting);
        inp.wash_intensity = static_cast<float>(obs_data_get_double(s, kWashIntensity));
        inp.wash_blend = static_cast<int32_t>(obs_data_get_int(s, kWashBlend));
        inp.coverage_full = static_cast<float>(obs_data_get_double(s, kCoverageFull));
        if (obs_data_get_int(s, kColorMode) == 1) {
            glow_kelvin_to_srgb(static_cast<float>(obs_data_get_double(s, kKelvinTemp)),
                                static_cast<float>(obs_data_get_double(s, kKelvinTint)),
                                inp.light_color);
        } else {
            obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kColor)), inp.light_color);
        }
        obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kEdgeColor)), inp.edge_color);
        obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kLeafShadowColor)), inp.leaf_shadow_color);
        obs_abgr_to_rgb_floats(static_cast<uint32_t>(obs_data_get_int(s, kLeafTint)), inp.leaf_tint);
        inp.subject_depth = subject_depth;
        inp.shadow_amount = (count == 1) ? shadow_amount : 0.0f;
        inp.shadow_follow = shadow_follow;
        inp.shadow_scale = shadow_scale;
        inp.shadow_distance = shadow_distance;
        inp.shadow_angle_deg = shadow_angle_deg;
        inp.shadow_softness = shadow_softness;
        inp.gobo_scale = static_cast<float>(obs_data_get_double(s, kGoboScale));
        inp.gobo_amount = static_cast<float>(obs_data_get_double(s, kGoboAmount));
        inp.slat_count = static_cast<float>(obs_data_get_double(s, kSlatCount));
        inp.slat_open = static_cast<float>(obs_data_get_double(s, kSlatOpen));
        inp.slat_fan = static_cast<float>(obs_data_get_double(s, kSlatFan));
        inp.caustic_speed = static_cast<float>(obs_data_get_double(s, kCausticSpeed));
        inp.rays_amount = static_cast<float>(obs_data_get_double(s, kRaysAmount));
        inp.rays_width = static_cast<float>(obs_data_get_double(s, kRaysWidth));
        inp.rays_detail = static_cast<float>(obs_data_get_double(s, kRaysDetail));
        inp.rays_speed = static_cast<float>(obs_data_get_double(s, kRaysSpeed));
        inp.rays_drift = static_cast<float>(obs_data_get_double(s, kRaysDrift));
        inp.rays_opposing = static_cast<float>(obs_data_get_double(s, kRaysOpposing));
        inp.rays_fading = static_cast<float>(obs_data_get_double(s, kRaysFading));
        inp.behavior_mode = static_cast<int32_t>(obs_data_get_int(s, kBehaviorMode));
        inp.behavior_speed = static_cast<float>(obs_data_get_double(s, kBehaviorSpeed));
        inp.behavior_amount = static_cast<float>(obs_data_get_double(s, kBehaviorAmount));
        inp.behavior_phase = static_cast<float>(obs_data_get_double(s, kBehaviorPhase));
        inp.time_sec = now_sec;

        out.canopy_params.coverage = static_cast<float>(obs_data_get_double(s, kCanopyCoverage));
        out.canopy_params.curve = static_cast<float>(obs_data_get_double(s, kCanopyCurve));
        out.canopy_params.forks = static_cast<float>(obs_data_get_double(s, kCanopyForks));
        out.canopy_params.clumping = static_cast<float>(obs_data_get_double(s, kCanopyClumping));
        out.canopy_params.leaf_size = static_cast<float>(obs_data_get_double(s, kCanopyLeafSize));
        out.canopy_params.seed = static_cast<uint32_t>(obs_data_get_int(s, kCanopySeed));
        out.canopy_scale = static_cast<float>(obs_data_get_double(s, kCanopyScale));
        out.canopy_rotation_deg = static_cast<float>(obs_data_get_double(s, kCanopyRotation));
        out.leaf_softness = static_cast<float>(obs_data_get_double(s, kLeafSoftness));
        out.leaf_depth = static_cast<float>(obs_data_get_double(s, kLeafDepth));
        out.leaf_speed = static_cast<float>(obs_data_get_double(s, kLeafSpeed));
        out.leaf_sway = static_cast<float>(obs_data_get_double(s, kLeafSway));
        out.leaf_shimmer = static_cast<float>(obs_data_get_double(s, kLeafShimmer));
        out.leaf_shadow_level = static_cast<float>(obs_data_get_double(s, kLeafShadowLevel));
        out.leaf_edge_amount = static_cast<float>(obs_data_get_double(s, kLeafEdgeAmount));
        out.leaf_variation = static_cast<float>(obs_data_get_double(s, kLeafVariation));

        out.custom_gobo_style = static_cast<int>(obs_data_get_int(s, kCustomGoboStyle));
        if (inp.light_mode == GLOW_LIGHT_CUSTOM_GOBO) {
            if (auto *ld = static_cast<LightData *>(obs_obj_get_data(e.src)))
                out.custom_gobo_tex = ld->ensure_gobo_texture();
        }

        obs_data_release(s);
    }
    return count;
}

gs_texture_t *ensure_canopy_texture(gs_effect_t *canopy_fx,
                                    const ResolvedSceneLight &light,
                                    double time_sec)
{
    if (!canopy_fx)
        return nullptr;
    cache_canopy_params(canopy_fx);

    auto q = [](float v) -> uint32_t {
        return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 2.0f) * 100.0f));
    };
    const std::array<uint32_t, 6> k = {
        q(light.canopy_params.coverage),
        q(light.canopy_params.curve),
        q(light.canopy_params.forks),
        q(light.canopy_params.clumping),
        q(light.canopy_params.leaf_size),
        light.canopy_params.seed,
    };
    if (!g_canopy_gpu.has_key || g_canopy_gpu.key != k) {
        rebuild_canopy_vb(light.canopy_params);
        g_canopy_gpu.key = k;
        g_canopy_gpu.has_key = true;
    }
    if (!g_canopy_gpu.vb || !g_canopy_gpu.ib || g_canopy_gpu.num_indices == 0)
        return nullptr;

    constexpr uint32_t kSize = 512;
    gs_texrender_t *raw = ensure_target(g_canopy_gpu.raw_rt, GS_RGBA);
    gs_texrender_t *mid = ensure_target(g_canopy_gpu.mip_mid_rt, GS_RGBA);
    gs_texrender_t *soft = ensure_target(g_canopy_gpu.mip_soft_rt, GS_RGBA);
    gs_texrender_t *res = ensure_target(g_canopy_gpu.resolved_rt, GS_RGBA);
    if (!raw || !mid || !soft || !res)
        return nullptr;

    const float angle_rad = light.canopy_rotation_deg * 0.0174532925f;
    const vec4 win = {0.0f, 0.0f, 1.0f, 1.0f};

    // Pass 1: Rasterize procedural branches & leaves with MAX blend into 4 depth channels.
    gs_texrender_reset(raw);
    if (!gs_texrender_begin(raw, kSize, kSize))
        return nullptr;
    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_ortho(0.0f, 1.0f, 0.0f, 1.0f, -10.0f, 10.0f);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_MAX);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ONE);
    const gs_cull_mode prev_cull = gs_get_cull_mode();
    gs_set_cull_mode(GS_NEITHER);

    gs_effect_set_float(g_canopy_gpu.pClock, static_cast<float>(time_sec * (0.2 + light.leaf_speed * 2.2)));
    gs_effect_set_float(g_canopy_gpu.pScale, light.canopy_scale);
    gs_effect_set_float(g_canopy_gpu.pAngle, angle_rad);
    gs_effect_set_float(g_canopy_gpu.pSway, light.leaf_sway);
    gs_effect_set_float(g_canopy_gpu.pFlutter, light.leaf_shimmer);
    gs_effect_set_float(g_canopy_gpu.pDepth, light.leaf_depth);
    gs_effect_set_vec4(g_canopy_gpu.pWindow, &win);

    gs_load_vertexbuffer(g_canopy_gpu.vb);
    gs_load_indexbuffer(g_canopy_gpu.ib);
    while (gs_effect_loop(canopy_fx, "CanopyGeometry"))
        gs_draw(GS_TRIS, 0, g_canopy_gpu.num_indices);
    gs_load_indexbuffer(nullptr);
    gs_load_vertexbuffer(nullptr);

    gs_set_cull_mode(prev_cull);
    gs_blend_state_pop();
    gs_texrender_end(raw);

    gs_texture_t *raw_tex = gs_texrender_get_texture(raw);
    if (!raw_tex)
        return nullptr;

    // Pass 2: Downsample mid (128x128)
    gs_texrender_reset(mid);
    if (gs_texrender_begin(mid, 128, 128)) {
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_ortho(0.0f, 128.0f, 0.0f, 128.0f, -10.0f, 10.0f);
        gs_blend_state_push();
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        const vec2 texel = {2.0f / 512.0f, 2.0f / 512.0f};
        gs_effect_set_texture(g_canopy_gpu.pMipIn, raw_tex);
        gs_effect_set_vec2(g_canopy_gpu.pMipTexel, &texel);
        while (gs_effect_loop(canopy_fx, "CanopyDown"))
            gs_draw_sprite(raw_tex, 0, 128, 128);
        gs_blend_state_pop();
        gs_texrender_end(mid);
    }

    gs_texture_t *mid_tex = gs_texrender_get_texture(mid);
    if (!mid_tex)
        return nullptr;

    // Pass 3: Downsample soft (32x32)
    gs_texrender_reset(soft);
    if (gs_texrender_begin(soft, 32, 32)) {
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_ortho(0.0f, 32.0f, 0.0f, 32.0f, -10.0f, 10.0f);
        gs_blend_state_push();
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        const vec2 texel = {2.0f / 128.0f, 2.0f / 128.0f};
        gs_effect_set_texture(g_canopy_gpu.pMipIn, mid_tex);
        gs_effect_set_vec2(g_canopy_gpu.pMipTexel, &texel);
        while (gs_effect_loop(canopy_fx, "CanopyDown"))
            gs_draw_sprite(mid_tex, 0, 32, 32);
        gs_blend_state_pop();
        gs_texrender_end(soft);
    }

    gs_texture_t *soft_tex = gs_texrender_get_texture(soft);
    if (!soft_tex)
        return nullptr;

    // Pass 4: Pack sharp / medium / broad transmission into RGB
    gs_texrender_reset(res);
    if (gs_texrender_begin(res, kSize, kSize)) {
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_ortho(0.0f, static_cast<float>(kSize), 0.0f, static_cast<float>(kSize), -10.0f, 10.0f);
        gs_blend_state_push();
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        gs_effect_set_texture(g_canopy_gpu.pRawTex, raw_tex);
        gs_effect_set_texture(g_canopy_gpu.pMipMid, mid_tex);
        gs_effect_set_texture(g_canopy_gpu.pMipSoft, soft_tex);
        gs_effect_set_float(g_canopy_gpu.pSoftness, light.leaf_softness);
        while (gs_effect_loop(canopy_fx, "CanopyResolve"))
            gs_draw_sprite(raw_tex, 0, kSize, kSize);
        gs_blend_state_pop();
        gs_texrender_end(res);
    }

    return gs_texrender_get_texture(res);
}

void shutdown_canopy_gpu()
{
    if (!g_canopy_gpu.vb && !g_canopy_gpu.ib && !g_canopy_gpu.raw_rt &&
        !g_canopy_gpu.mip_mid_rt && !g_canopy_gpu.mip_soft_rt && !g_canopy_gpu.resolved_rt)
        return;
    obs_enter_graphics();
    g_canopy_gpu.release_gpu();
    obs_leave_graphics();
}

} // namespace plexus::glow

void register_plexus_glow_light_source()
{
    static obs_source_info info{};
    info.id = kSourceId;
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = [](void *) { return obs_module_text("SceneLight.Name"); };
    info.create = light_create;
    info.destroy = light_destroy;
    info.update = light_update;
    info.get_defaults = light_defaults;
    info.get_properties = light_properties;
    info.video_render = light_render;
    info.get_width = [](void *) { return 512u; };
    info.get_height = [](void *) { return 512u; };
    obs_register_source(&info);
}
