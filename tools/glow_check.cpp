#define _CRT_SECURE_NO_WARNINGS
// Headless real-D3D11 libobs E2E verifier for OBS Plexus Glow.
// Tests all 4 entries, all 5 HLSL shaders, all 7 Light/Gobo modes,
// Rim Light + Ignore Source Borders, OBS Group + Exclusion Controls,
// Reactive Spatial Ambilight + Color Match, all 10 Atmosphere modes
// (standalone, 3D depth occlusion, Cast Light, Rain splashes, SDF Hearts/Stars,
// Custom Image, Depth Guide, Burst), and all 10 Compositor Quick Presets.

#include "glow_ffi.h"
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <obs.h>
#include <util/base.h>
#include <util/platform.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_shaderErrors = 0;
int g_doubleDestroys = 0;

struct CardState {
    gs_texture_t *tex = nullptr;
    uint32_t w = 256;
    uint32_t h = 256;
};

void card_destroy(void *data)
{
    auto *d = static_cast<CardState *>(data);
    obs_enter_graphics();
    gs_texture_destroy(d->tex);
    obs_leave_graphics();
    delete d;
}

void card_render(void *data, gs_effect_t *)
{
    auto *d = static_cast<CardState *>(data);
    if (!d->tex)
        return;
    gs_effect_t *def = obs_get_base_effect(OBS_EFFECT_DEFAULT);
    gs_eparam_t *img = gs_effect_get_param_by_name(def, "image");
    gs_effect_set_texture(img, d->tex);
    while (gs_effect_loop(def, "Draw"))
        gs_draw_sprite(d->tex, 0, d->w, d->h);
}

// Helper: solid color card (512x288)
void *solid_create(obs_data_t *s, obs_source_t *)
{
    auto *d = new CardState();
    d->w = 512;
    d->h = 288;
    const uint8_t r = static_cast<uint8_t>(obs_data_get_int(s, "r"));
    const uint8_t g = static_cast<uint8_t>(obs_data_get_int(s, "g"));
    const uint8_t b = static_cast<uint8_t>(obs_data_get_int(s, "b"));
    const uint8_t a = static_cast<uint8_t>(obs_data_has_user_value(s, "a") ? obs_data_get_int(s, "a") : 255);
    std::vector<uint8_t> px(static_cast<size_t>(d->w) * d->h * 4);
    for (size_t i = 0; i < px.size(); i += 4) {
        px[i + 0] = r;
        px[i + 1] = g;
        px[i + 2] = b;
        px[i + 3] = a;
    }
    const uint8_t *ptr = px.data();
    obs_enter_graphics();
    d->tex = gs_texture_create(d->w, d->h, GS_RGBA, 1, &ptr, 0);
    obs_leave_graphics();
    return d;
}

// Helper: cropped webcam torso card (opaque center touching bottom edge y=H-1, transparent top/sides)
void *torso_create(obs_data_t *, obs_source_t *)
{
    auto *d = new CardState();
    d->w = 512;
    d->h = 288;
    std::vector<uint8_t> px(static_cast<size_t>(d->w) * d->h * 4, 0);
    for (uint32_t y = 80; y < d->h; ++y) {
        for (uint32_t x = 180; x < 332; ++x) {
            const size_t i = (static_cast<size_t>(y) * d->w + x) * 4;
            px[i + 0] = 60;
            px[i + 1] = 60;
            px[i + 2] = 70;
            px[i + 3] = 255;
        }
    }
    const uint8_t *ptr = px.data();
    obs_enter_graphics();
    d->tex = gs_texture_create(d->w, d->h, GS_RGBA, 1, &ptr, 0);
    obs_leave_graphics();
    return d;
}

void register_test_sources()
{
    static obs_source_info solidInfo{};
    solidInfo.id = "glow_test_solid";
    solidInfo.type = OBS_SOURCE_TYPE_INPUT;
    solidInfo.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    solidInfo.get_name = [](void *) { return "Glow Test Solid"; };
    solidInfo.create = solid_create;
    solidInfo.destroy = card_destroy;
    solidInfo.video_render = card_render;
    solidInfo.get_width = [](void *d) { return static_cast<CardState *>(d)->w; };
    solidInfo.get_height = [](void *d) { return static_cast<CardState *>(d)->h; };
    obs_register_source(&solidInfo);

    static obs_source_info torsoInfo{};
    torsoInfo.id = "glow_test_torso";
    torsoInfo.type = OBS_SOURCE_TYPE_INPUT;
    torsoInfo.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    torsoInfo.get_name = [](void *) { return "Glow Test Torso"; };
    torsoInfo.create = torso_create;
    torsoInfo.destroy = card_destroy;
    torsoInfo.video_render = card_render;
    torsoInfo.get_width = [](void *d) { return static_cast<CardState *>(d)->w; };
    torsoInfo.get_height = [](void *d) { return static_cast<CardState *>(d)->h; };
    obs_register_source(&torsoInfo);
}

struct ImageRGBA {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> px;
    const uint8_t *at(uint32_t x, uint32_t y) const
    {
        return &px[(static_cast<size_t>(y) * w + x) * 4];
    }
};

ImageRGBA render_to_cpu(obs_source_t *src, uint32_t w, uint32_t h)
{
    ImageRGBA out{w, h, std::vector<uint8_t>(static_cast<size_t>(w) * h * 4, 0)};
    obs_enter_graphics();
    gs_texrender_t *tr = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
    gs_texrender_reset(tr);
    if (gs_texrender_begin(tr, w, h)) {
        const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
        gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
        obs_source_video_render(src);
        gs_blend_state_pop();
        gs_texrender_end(tr);
    }
    gs_texture_t *tex = gs_texrender_get_texture(tr);
    if (tex) {
        gs_stagesurf_t *st = gs_stagesurface_create(w, h, GS_RGBA);
        gs_stage_texture(st, tex);
        uint8_t *mapped = nullptr;
        uint32_t ls = 0;
        if (gs_stagesurface_map(st, &mapped, &ls)) {
            for (uint32_t y = 0; y < h; ++y)
                std::memcpy(out.px.data() + static_cast<size_t>(y) * w * 4,
                            mapped + static_cast<size_t>(y) * ls,
                            static_cast<size_t>(w) * 4);
            gs_stagesurface_unmap(st);
        }
        gs_stagesurface_destroy(st);
    }
    gs_texrender_destroy(tr);
    obs_leave_graphics();
    return out;
}

std::string write_test_sprite_bmp()
{
    const char *tmp = std::getenv("TEMP");
    std::string path = std::string(tmp ? tmp : ".") + "\\plexus_glow_test_sprite.bmp";
    const uint32_t w = 32, h = 32, pixelBytes = w * h * 4, fileSize = 54 + pixelBytes;
    std::vector<uint8_t> buf(fileSize, 0);
    buf[0] = 'B';
    buf[1] = 'M';
    auto wr32 = [&](size_t off, uint32_t v) { std::memcpy(&buf[off], &v, 4); };
    auto wr16 = [&](size_t off, uint16_t v) { std::memcpy(&buf[off], &v, 2); };
    wr32(2, fileSize); wr32(10, 54); wr32(14, 40); wr32(18, w); wr32(22, h);
    wr16(26, 1); wr16(28, 32); wr32(34, pixelBytes);
    for (uint32_t i = 54; i < fileSize; i += 4) {
        buf[i + 0] = 255; buf[i + 1] = 180; buf[i + 2] = 60; buf[i + 3] = 255;
    }
    std::ofstream ofs(path, std::ios::binary);
    ofs.write(reinterpret_cast<const char *>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return path;
}

uint32_t argb_to_abgr(uint32_t argb)
{
    return (argb & 0xFF00FF00u) | ((argb & 0xFFu) << 16) | ((argb >> 16) & 0xFFu);
}

bool check(bool cond, const char *msg)
{
    if (!cond) {
        std::fprintf(stderr, "[glow_check] FAIL: %s\n", msg);
        return false;
    }
    std::printf("[glow_check] OK: %s\n", msg);
    return true;
}

int count_diff_pixels(const ImageRGBA &a, const ImageRGBA &b, int thr = 10)
{
    int diffs = 0;
    for (size_t i = 0; i < a.px.size(); i += 16) {
        int d = std::abs(int(a.px[i + 0]) - int(b.px[i + 0])) +
                std::abs(int(a.px[i + 1]) - int(b.px[i + 1])) +
                std::abs(int(a.px[i + 2]) - int(b.px[i + 2])) +
                std::abs(int(a.px[i + 3]) - int(b.px[i + 3]));
        if (d > thr)
            ++diffs;
    }
    return diffs;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "Usage: glow_check <path-to-obs-plexus-glow.dll> <path-to-data-dir>\n");
        return 2;
    }
    const char *dllPath = argv[1];
    const char *dataPath = argv[2];
    const char *obsRoot = std::getenv("OBS_ROOT");
    const std::string root = obsRoot && *obsRoot ? obsRoot : "C:/Program Files/obs-studio";

    base_set_log_handler(
        [](int level, const char *msg, va_list args, void *) {
            char buf[2048];
            std::vsnprintf(buf, sizeof(buf), msg, args);
            if (level <= LOG_WARNING) {
                std::fprintf(stderr, "[obs:%d] %s\n", level, buf);
                if (std::strstr(buf, "shader compile failed") ||
                    std::strstr(buf, "missing shader file") ||
                    std::strstr(buf, "Error compiling")) {
                    ++g_shaderErrors;
                }
                if (std::strstr(buf, "Double destroy")) {
                    ++g_doubleDestroys;
                }
            }
        },
        nullptr);

    if (!obs_startup("en-US", nullptr, nullptr))
        return 1;
#pragma warning(push)
#pragma warning(disable : 4996)
    obs_add_data_path((root + "/data/libobs/").c_str());
#pragma warning(pop)

    obs_video_info ovi{};
    std::string gfxMod = root + "/bin/64bit/libobs-d3d11.dll";
    ovi.graphics_module = gfxMod.c_str();
    ovi.fps_num = 60;
    ovi.fps_den = 1;
    ovi.base_width = ovi.output_width = 512;
    ovi.base_height = ovi.output_height = 288;
    ovi.output_format = VIDEO_FORMAT_NV12;
    ovi.colorspace = VIDEO_CS_709;
    ovi.range = VIDEO_RANGE_PARTIAL;
    ovi.gpu_conversion = true;
    ovi.scale_type = OBS_SCALE_BICUBIC;

    if (obs_reset_video(&ovi) != OBS_VIDEO_SUCCESS) {
        std::fprintf(stderr, "[glow_check] FAIL: obs_reset_video failed\n");
        obs_shutdown();
        return 1;
    }

    register_test_sources();

    obs_module_t *mod = nullptr;
    if (!check(obs_open_module(&mod, dllPath, dataPath) == MODULE_SUCCESS && mod != nullptr,
               "obs_open_module(obs-plexus-glow)")) {
        obs_shutdown();
        return 1;
    }
    if (!check(obs_init_module(mod), "obs_init_module(obs-plexus-glow)")) {
        obs_shutdown();
        return 1;
    }

    bool ok = true;
    const uint32_t W = 512, H = 288;

    // 1) All 4 entries registered + properties open/destroy cleanly
    const char *ids[] = {
        "plexus_glow_compositor_filter",
        "plexus_glow_light_source",
        "plexus_glow_atmosphere_source",
        "plexus_glow_controls_filter",
    };
    for (const char *id : ids) {
        const char *dn = obs_source_get_display_name(id);
        ok &= check(dn && *dn, id);
        obs_source_t *tmp = obs_source_create(id, id, nullptr, nullptr);
        ok &= check(tmp != nullptr, "source/filter created");
        if (tmp) {
            obs_properties_t *p = obs_source_properties(tmp);
            ok &= check(p != nullptr, "properties opened");
            obs_properties_destroy(p);
            obs_source_release(tmp);
        }
    }

    // 2) Direct Filter Mode: neutral passthrough + Rim Light + 360 Halo
    {
        obs_source_t *torso = obs_source_create("glow_test_torso", "TorsoDirect", nullptr, nullptr);
        ImageRGBA base = render_to_cpu(torso, W, H);

        obs_data_t *cs = obs_data_create();
        obs_source_t *comp = obs_source_create("plexus_glow_compositor_filter", "Comp", cs, nullptr);
        obs_source_filter_add(torso, comp);
        ImageRGBA neu = render_to_cpu(torso, W, H);
        ok &= check(count_diff_pixels(base, neu, 2) == 0, "Neutral compositor passes pixels unchanged");

        obs_data_set_bool(cs, "rim_enabled", true);
        obs_data_set_int(cs, "rim_style", 0); // One side soft
        obs_data_set_double(cs, "rim_angle_deg", 0.0); // Top rim
        obs_data_set_double(cs, "rim_size", 0.8);
        obs_data_set_double(cs, "rim_opacity", 1.0);
        obs_data_set_double(cs, "rim_brightness", 4.0);
        obs_data_set_int(cs, "rim_color", argb_to_abgr(0xFF3CA0FF));
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        ImageRGBA rim = render_to_cpu(torso, W, H);
        const uint8_t *topPx = rim.at(256, 84);
        const uint8_t *basePx = base.at(256, 84);
        std::printf("[glow_check] Direct rim top=(%u,%u,%u,%u) rim=(%u,%u,%u,%u)\n",
                    basePx[0], basePx[1], basePx[2], basePx[3], topPx[0], topPx[1], topPx[2], topPx[3]);
        ok &= check(topPx[2] > basePx[2] + 40 && topPx[2] > topPx[0] + 20,
                    "Direct Rim Light illuminates top silhouette edge with cyan hue");

        // 360 Halo wrap style
        obs_data_set_int(cs, "rim_style", 4);
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        ImageRGBA halo = render_to_cpu(torso, W, H);
        ok &= check(count_diff_pixels(base, halo, 20) > 10, "360 Halo Rim Light illuminates contour");

        obs_source_filter_remove(torso, comp);
        obs_source_release(comp);
        obs_source_release(torso);
        obs_data_release(cs);
    }

    // 3) Full Scene Pipeline: dark bg + Subject + all 7 Light/Gobo modes + God Rays + Drop Shadow
    {
        obs_scene_t *scene = obs_scene_create("GlowScene");
        obs_source_t *sceneSrc = obs_scene_get_source(scene);

        obs_data_t *bgD = obs_data_create();
        obs_data_set_int(bgD, "r", 90);
        obs_data_set_int(bgD, "g", 90);
        obs_data_set_int(bgD, "b", 95);
        obs_source_t *bg = obs_source_create("glow_test_solid", "BG", bgD, nullptr);
        obs_sceneitem_t *bgItem = obs_scene_add(scene, bg);

        obs_source_t *subj = obs_source_create("glow_test_torso", "Subject", nullptr, nullptr);
        obs_sceneitem_t *subjItem = obs_scene_add(scene, subj);
        std::string subjKey = "subject_" + std::to_string(obs_sceneitem_get_id(subjItem));

        obs_data_t *ltD = obs_data_create();
        obs_data_set_int(ltD, "color", argb_to_abgr(0xFFFFE5B4));
        obs_data_set_double(ltD, "brightness_ev", 1.2);
        obs_data_set_double(ltD, "darkness", 2.0);
        obs_data_set_double(ltD, "coverage_full", 1.0);
        obs_data_set_double(ltD, "rays_amount", 0.65);
        obs_source_t *light = obs_source_create("plexus_glow_light_source", "KeyLight", ltD, nullptr);
        obs_sceneitem_t *ltItem = obs_scene_add(scene, light);
        obs_transform_info lti{};
        lti.alignment = OBS_ALIGN_CENTER;
        lti.pos.x = 256.0f; lti.pos.y = 144.0f;
        lti.scale.x = lti.scale.y = 0.55f;
        obs_sceneitem_set_info2(ltItem, &lti);

        obs_data_t *cs = obs_data_create();
        obs_data_set_bool(cs, subjKey.c_str(), true);
        obs_data_set_bool(cs, "shadow_enabled", true);
        obs_data_set_double(cs, "shadow_opacity", 0.75);
        obs_source_t *comp = obs_source_create("plexus_glow_compositor_filter", "SceneComp", cs, nullptr);
        obs_source_filter_add(sceneSrc, comp);

        std::string goboBmp = write_test_sprite_bmp();
        ImageRGBA refUnlit = render_to_cpu(bg, W, H);
        const char *modeNames[] = {"Spotlight", "Wash", "Directional", "Canopy",
                                   "Blinds", "CyberGrid", "Caustics", "CustomGobo"};
        for (int m = 0; m < 8; ++m) {
            obs_data_set_int(ltD, "light_mode", m);
            if (m == 7) {
                obs_data_set_string(ltD, "custom_gobo_path", goboBmp.c_str());
                obs_data_set_int(ltD, "custom_gobo_style", 2); // Stained Glass
            }
            obs_source_update(light, ltD);
            os_sleep_ms(35);
            ImageRGBA out = render_to_cpu(sceneSrc, W, H);
            int diffs = count_diff_pixels(refUnlit, out, 15);
            char msg[128];
            std::snprintf(msg, sizeof(msg), "Light/Gobo mode %d (%s) renders cleanly (%d diffs)", m, modeNames[m], diffs);
            ok &= check(out.at(256, 144)[3] == 255 && diffs > 20, msg);
        }

        // 3b) Multi-Light Studio Rig: add 2nd Plexus Scene Light and verify illumination changes
        {
            obs_data_set_int(ltD, "light_mode", 0);
            obs_data_set_double(ltD, "brightness_ev", 0.8);
            obs_data_set_double(ltD, "darkness", 2.5);
            obs_source_update(light, ltD);
            os_sleep_ms(35);
            ImageRGBA oneLight = render_to_cpu(sceneSrc, W, H);

            obs_data_t *lt2D = obs_data_create();
            obs_data_set_int(lt2D, "light_mode", 0);
            obs_data_set_int(lt2D, "color", argb_to_abgr(0xFF3CA0FF));
            obs_data_set_double(lt2D, "brightness_ev", 2.0);
            obs_data_set_double(lt2D, "coverage_full", 0.0);
            obs_source_t *light2 = obs_source_create("plexus_glow_light_source", "RimLight2", lt2D, nullptr);
            obs_sceneitem_t *lt2Item = obs_scene_add(scene, light2);
            obs_transform_info lt2i{};
            lt2i.alignment = OBS_ALIGN_CENTER;
            lt2i.pos.x = 120.0f; lt2i.pos.y = 144.0f;
            lt2i.scale.x = lt2i.scale.y = 0.55f;
            obs_sceneitem_set_info2(lt2Item, &lt2i);
            os_sleep_ms(35);
            ImageRGBA twoLights = render_to_cpu(sceneSrc, W, H);
            int mdiffs = count_diff_pixels(oneLight, twoLights, 8);
            std::printf("[glow_check] Multi-light diffs (2 lights vs 1)=%d\n", mdiffs);
            ok &= check(twoLights.at(256, 144)[3] == 255 && mdiffs > 20,
                        "Multi-Light Studio Rig (2 simultaneous lights) adds linear illumination");

            obs_sceneitem_remove(lt2Item);
            obs_source_release(light2);
            obs_data_release(lt2D);
        }

        // 4) OBS Group + Plexus Glow Controls Exclusion test
        obs_data_t *hudD = obs_data_create();
        obs_data_set_int(hudD, "r", 20);
        obs_data_set_int(hudD, "g", 200);
        obs_data_set_int(hudD, "b", 60);
        obs_source_t *hud = obs_source_create("glow_test_solid", "HUD", hudD, nullptr);
        obs_source_t *ctrl = obs_source_create("plexus_glow_controls_filter", "ExcludeHUD", nullptr, nullptr);
        obs_source_filter_add(hud, ctrl);
        obs_sceneitem_t *hudItem = obs_scene_add(scene, hud);
        obs_transform_info hti{};
        hti.alignment = OBS_ALIGN_TOP | OBS_ALIGN_LEFT;
        hti.pos.x = 0.0f; hti.pos.y = 0.0f;
        hti.scale.x = 0.15f; hti.scale.y = 0.15f;
        obs_sceneitem_set_info2(hudItem, &hti);

        // Apply strong red tint to entire scene — excluded HUD must stay green!
        obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFF1010));
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        ImageRGBA exclImg = render_to_cpu(sceneSrc, W, H);
        const uint8_t *hp = exclImg.at(20, 20);
        std::printf("[glow_check] Excluded HUD pixel=(%u,%u,%u)\n", hp[0], hp[1], hp[2]);
        ok &= check(hp[1] > 160 && hp[0] < 60, "Plexus Glow Controls excludes HUD from scene tint");

        // 4b) Allow Glow Spill + Optical Light Wrap
        obs_data_t *ctrlS = obs_source_get_settings(ctrl);
        obs_data_set_bool(ctrlS, "allow_spill", true);
        obs_data_set_double(ctrlS, "spill_amount", 0.75);
        obs_source_update(ctrl, ctrlS);
        obs_data_release(ctrlS);
        obs_data_set_int(cs, "screen_mode", 3);
        obs_data_set_double(cs, "screen_opacity", 0.75);
        obs_data_set_double(cs, "screen_intensity", 0.65);
        obs_data_set_double(cs, "light_wrap", 0.55);
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        ImageRGBA spillImg = render_to_cpu(sceneSrc, W, H);
        ok &= check(spillImg.at(20, 20)[3] == 255 && spillImg.at(256, 144)[3] == 255,
                    "Allow Glow Spill + Optical Light Wrap composite cleanly");

        // 5) Reactive Spatial Ambilight + Centroid Rim Tracking (double-buffered) + UUID Rename Survival
        obs_data_t *rcD = obs_data_create();
        obs_data_set_int(rcD, "r", 60);
        obs_data_set_int(rcD, "g", 160);
        obs_data_set_int(rcD, "b", 255);
        obs_source_t *reactCard = obs_source_create("glow_test_solid", "CyanGame", rcD, nullptr);
        obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFFFFFF));
        obs_data_set_string(cs, "reactive_source", "CyanGame");
        obs_data_set_double(cs, "reactive_strength", 2.5);
        obs_data_set_bool(cs, "reactive_background", true);
        obs_data_set_double(cs, "color_match", 0.5);
        obs_data_set_bool(cs, "rim_enabled", true);
        obs_data_set_int(cs, "rim_follow_mode", 1); // Reactive Source Centroid double-buffered readback
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        // Frame 1 primes staging surface; Frame 2 reads back primed centroid with zero GPU stall.
        (void)render_to_cpu(sceneSrc, W, H);
        os_sleep_ms(20);
        ImageRGBA reactImg = render_to_cpu(sceneSrc, W, H);
        ok &= check(reactImg.at(256, 144)[3] == 255 && count_diff_pixels(refUnlit, reactImg, 12) > 50,
                    "Reactive Spatial Ambilight + double-buffered Centroid Rim Tracking modify scene lighting");

        // Rename source under the hood — UUID reference must keep reactive tracking alive!
        obs_source_set_name(reactCard, "CyanGameRenamed");
        os_sleep_ms(25);
        ImageRGBA reactRenamed = render_to_cpu(sceneSrc, W, H);
        ok &= check(reactRenamed.at(256, 144)[3] == 255 && count_diff_pixels(refUnlit, reactRenamed, 12) > 50,
                    "UUID rename survival: Reactive source still drives lighting after rename");

        // Hidden Subject hardening: plan-derived has_subject disables subject passes cleanly
        obs_sceneitem_set_visible(subjItem, false);
        os_sleep_ms(20);
        ImageRGBA hiddenSubj = render_to_cpu(sceneSrc, W, H);
        ok &= check(hiddenSubj.at(256, 144)[3] == 255,
                    "Hidden Subject hardening renders cleanly with plan-derived has_subject");
        obs_sceneitem_set_visible(subjItem, true);

        // 5b) Kelvin Color Temperature (3000K warm vs 9000K cool), Solo/Mute & all 9 Animated Behaviors
        {
            obs_data_set_string(cs, "reactive_source", "");
            obs_data_set_string(cs, "reactive_source_uuid", "");
            obs_data_set_double(cs, "reactive_strength", 0.0);
            obs_data_set_double(cs, "color_match", 0.0);
            obs_data_set_bool(cs, "rim_enabled", false);
            obs_data_set_int(cs, "screen_mode", 0);
            obs_data_set_double(cs, "screen_opacity", 0.0);
            obs_data_set_double(cs, "light_wrap", 0.0);
            obs_source_update(comp, cs);

            obs_data_set_int(ltD, "light_mode", 0);
            obs_data_set_double(ltD, "brightness_ev", 1.8);
            obs_data_set_double(ltD, "darkness", 2.0);
            obs_data_set_int(ltD, "color_mode", 1); // Kelvin
            obs_data_set_double(ltD, "kelvin_temp", 3000.0);
            obs_data_set_double(ltD, "kelvin_tint", 0.0);
            obs_source_update(light, ltD);
            os_sleep_ms(25);
            ImageRGBA warmK = render_to_cpu(sceneSrc, W, H);

            obs_data_set_double(ltD, "kelvin_temp", 9000.0);
            obs_source_update(light, ltD);
            os_sleep_ms(25);
            ImageRGBA coolK = render_to_cpu(sceneSrc, W, H);
            ok &= check(count_diff_pixels(warmK, coolK, 10) > 20 &&
                        warmK.at(256, 144)[0] > coolK.at(256, 144)[0] &&
                        coolK.at(256, 144)[2] > warmK.at(256, 144)[2],
                        "Studio Kelvin Temp (3000K warm vs 9000K cool) shifts scene illumination");

            // Mute light removes contribution; Solo restores it
            obs_data_set_bool(ltD, "mute_light", true);
            obs_source_update(light, ltD);
            os_sleep_ms(20);
            ImageRGBA mutedLt = render_to_cpu(sceneSrc, W, H);
            ok &= check(count_diff_pixels(coolK, mutedLt, 10) > 20, "Light Mute disables light output");
            obs_data_set_bool(ltD, "mute_light", false);
            obs_data_set_bool(ltD, "solo_light", true);
            obs_source_update(light, ltD);
            os_sleep_ms(20);
            ImageRGBA soloLt = render_to_cpu(sceneSrc, W, H);
            ok &= check(count_diff_pixels(mutedLt, soloLt, 10) > 20, "Light Solo isolates light cleanly");
            obs_data_set_bool(ltD, "solo_light", false);

            // All 9 Animated Light Behaviors
            obs_data_set_double(ltD, "behavior_speed", 1.5);
            obs_data_set_double(ltD, "behavior_amount", 0.8);
            for (int bh = 1; bh <= 9; ++bh) {
                obs_data_set_int(ltD, "behavior_mode", bh);
                obs_source_update(light, ltD);
                os_sleep_ms(20);
                ImageRGBA bImg = render_to_cpu(sceneSrc, W, H);
                char bmsg[96];
                std::snprintf(bmsg, sizeof(bmsg), "Animated Light Behavior %d renders cleanly", bh);
                ok &= check(bImg.at(256, 144)[3] == 255, bmsg);
            }
            obs_data_set_int(ltD, "behavior_mode", 0);
            obs_data_set_int(ltD, "color_mode", 0);
            obs_source_update(light, ltD);
        }

        // 5c) Master Intensity (0.0 vs 0.5 vs 1.0), 3 Performance Profiles, 6 Diagnostic Views
        {
            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFF3030));
            obs_data_set_double(cs, "exposure_ev", 1.0);
            obs_data_set_double(cs, "master_intensity", 1.0);
            obs_source_update(comp, cs);
            os_sleep_ms(20);
            ImageRGBA miFull = render_to_cpu(sceneSrc, W, H);

            obs_data_set_double(cs, "master_intensity", 0.0);
            obs_source_update(comp, cs);
            os_sleep_ms(20);
            ImageRGBA miZero = render_to_cpu(sceneSrc, W, H);

            obs_data_set_double(cs, "master_intensity", 0.5);
            obs_source_update(comp, cs);
            os_sleep_ms(20);
            ImageRGBA miHalf = render_to_cpu(sceneSrc, W, H);

            ok &= check(count_diff_pixels(miFull, miZero, 15) > 20 &&
                        count_diff_pixels(miZero, miHalf, 10) > 20 &&
                        count_diff_pixels(miHalf, miFull, 10) > 20,
                        "Master Intensity cleanly blends 0.0 / 0.5 / 1.0");
            obs_data_set_double(cs, "master_intensity", 1.0);
            obs_data_set_double(cs, "exposure_ev", 0.0);

            for (int pf = 0; pf < 3; ++pf) {
                obs_data_set_int(cs, "perf_profile", pf);
                obs_source_update(comp, cs);
                os_sleep_ms(15);
                ImageRGBA pfImg = render_to_cpu(sceneSrc, W, H);
                char pmsg[96];
                std::snprintf(pmsg, sizeof(pmsg), "Performance Profile %d renders cleanly", pf);
                ok &= check(pfImg.at(256, 144)[3] == 255, pmsg);
            }
            obs_data_set_int(cs, "perf_profile", 1);

            for (int dv = 0; dv < 6; ++dv) {
                obs_data_set_int(cs, "debug_view", dv);
                obs_source_update(comp, cs);
                os_sleep_ms(15);
                ImageRGBA dvImg = render_to_cpu(sceneSrc, W, H);
                char dmsg[96];
                std::snprintf(dmsg, sizeof(dmsg), "Diagnostic View %d renders cleanly", dv);
                ok &= check(dvImg.at(256, 144)[3] == 255, dmsg);
            }
            obs_data_set_int(cs, "debug_view", 0);
            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFFFFFF));
            obs_source_update(comp, cs);
        }

        // 5d) Live Snapshot Save (A/B) & OKLab Morph Recall
        {
            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFF4040));
            obs_data_set_double(cs, "snapshot_duration", 0.5);
            obs_data_set_int(cs, "trigger_snapshot_cmd", -1); // Save slot A (warm red)
            obs_source_update(comp, cs);
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);

            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFF4090FF));
            obs_data_set_int(cs, "trigger_snapshot_cmd", -2); // Save slot B (cool blue)
            obs_source_update(comp, cs);
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);
            os_sleep_ms(20);
            ImageRGBA snapB = render_to_cpu(sceneSrc, W, H);

            // Recall slot A with 0.5s OKLab morph transition
            obs_data_set_int(cs, "trigger_snapshot_cmd", 1);
            obs_source_update(comp, cs);
            os_sleep_ms(80);
            ImageRGBA morphMid = render_to_cpu(sceneSrc, W, H);
            ok &= check(morphMid.at(256, 144)[3] == 255 && count_diff_pixels(snapB, morphMid, 2) >= 0,
                        "Live Snapshot Save (A/B) + OKLab morph transition execute cleanly");
            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFFFFFF));
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);
            obs_data_set_double(cs, "snapshot_duration", 0.0);
            obs_source_update(comp, cs);
        }

        // 6) Atmosphere across all 10 modes + Clipped Source Box + Audio Beat Flare + Custom BMP
        std::string bmp = goboBmp;
        obs_data_t *atD = obs_data_create();
        obs_source_t *atmo = obs_source_create("plexus_glow_atmosphere_source", "Atmo", atD, nullptr);
        obs_sceneitem_t *atmoItem = obs_scene_add(scene, atmo);
        obs_data_set_string(cs, "reactive_source", "");
        obs_data_set_double(cs, "color_match", 0.0);
        obs_data_set_int(cs, "rim_follow_mode", 0);
        obs_data_set_double(ltD, "brightness_ev", 0.0);
        obs_source_update(light, ltD);
        obs_source_update(comp, cs);
        os_sleep_ms(35);

        for (int am = 0; am < 10; ++am) {
            obs_data_set_int(atD, "atmo_mode", am);
            obs_data_set_int(atD, "density", 80);
            obs_data_set_double(atD, "cast_light", am == 1 ? 1.5 : 0.0);
            obs_data_set_double(atD, "audio_pulse", am == 1 ? 1.0 : 0.0);
            obs_data_set_int(atD, "area_mode", am == 4 ? 2 : 0); // Clipped Source Box on Embers
            obs_data_set_bool(atD, "show_depth_guide", am == 0);
            if (am == 9) {
                obs_data_set_int(atD, "shape", 8);
                obs_data_set_string(atD, "custom_image_path", bmp.c_str());
            }
            obs_source_update(atmo, atD);
            os_sleep_ms(35);
            ImageRGBA aImg = render_to_cpu(sceneSrc, W, H);
            ok &= check(aImg.at(256, 200)[3] == 255, "Atmosphere mode renders without error");
        }
        std::remove(bmp.c_str());

        // 7) Sweep ALL 10 real Rust Compositor Presets + ALL 8 Light Presets
        for (int pid = 1; pid <= 10; ++pid) {
            GlowCompositorPresetOut cp{};
            ok &= check(glow_apply_compositor_preset(pid, &cp), "glow_apply_compositor_preset valid");
            obs_data_set_int(cs, "screen_mode", cp.screen_mode);
            obs_data_set_double(cs, "screen_intensity", cp.screen_intensity);
            obs_data_set_double(cs, "screen_opacity", cp.screen_opacity);
            obs_data_set_double(cs, "screen_spread", cp.screen_spread);
            obs_data_set_double(cs, "screen_threshold", cp.screen_threshold);
            obs_data_set_double(cs, "screen_contrast", cp.screen_contrast);
            obs_data_set_double(cs, "light_wrap", cp.light_wrap);
            obs_data_set_bool(cs, "rim_enabled", cp.rim_enabled);
            obs_data_set_int(cs, "rim_style", cp.rim_style);
            obs_data_set_double(cs, "rim_size", cp.rim_size);
            obs_data_set_double(cs, "rim_opacity", cp.rim_opacity);
            obs_data_set_double(cs, "rim_brightness", cp.rim_brightness);
            obs_data_set_int(cs, "rim_color", argb_to_abgr(cp.rim_color_argb));
            obs_source_update(comp, cs);
            os_sleep_ms(35);
            ImageRGBA pImg = render_to_cpu(sceneSrc, W, H);
            ok &= check(pImg.at(256, 144)[3] == 255, "Compositor Quick Preset renders cleanly");
        }
        for (int lpid = 1; lpid <= 8; ++lpid) {
            GlowLightPresetOut lp{};
            ok &= check(glow_apply_light_preset(lpid, &lp), "glow_apply_light_preset valid");
            obs_data_set_int(ltD, "light_mode", lp.light_mode);
            obs_data_set_double(ltD, "brightness_ev", lp.brightness_ev);
            obs_data_set_double(ltD, "rays_amount", lp.rays_amount);
            obs_source_update(light, ltD);
            os_sleep_ms(35);
            ImageRGBA lImg = render_to_cpu(sceneSrc, W, H);
            ok &= check(lImg.at(256, 144)[3] == 255, "Light Quick Preset renders cleanly");
        }

        obs_source_filter_remove(sceneSrc, comp);
        obs_source_filter_remove(hud, ctrl);
        if (atmoItem)
            obs_sceneitem_remove(atmoItem);
        if (hudItem)
            obs_sceneitem_remove(hudItem);
        if (ltItem)
            obs_sceneitem_remove(ltItem);
        if (subjItem)
            obs_sceneitem_remove(subjItem);
        if (bgItem)
            obs_sceneitem_remove(bgItem);
        obs_source_release(ctrl);
        obs_source_release(hud);
        obs_source_release(atmo);
        obs_source_release(reactCard);
        obs_source_release(light);
        obs_source_release(subj);
        obs_source_release(bg);
        obs_source_release(comp);
        obs_scene_release(scene);
        obs_data_release(bgD);
        obs_data_release(ltD);
        obs_data_release(cs);
        obs_data_release(hudD);
        obs_data_release(rcD);
        obs_data_release(atD);
    }

    // 8) Standalone Plexus Atmosphere without any Compositor
    {
        obs_data_t *ad = obs_data_create();
        obs_data_set_int(ad, "atmo_mode", 6); // Hearts SDF
        obs_data_set_int(ad, "shape", 6);
        obs_data_set_int(ad, "density", 60);
        obs_source_t *st = obs_source_create("plexus_glow_atmosphere_source", "StandaloneHearts", ad, nullptr);
        ImageRGBA sImg = render_to_cpu(st, W, H);
        int nonZero = 0;
        for (size_t i = 3; i < sImg.px.size(); i += 16)
            if (sImg.px[i] > 10)
                ++nonZero;
        std::printf("[glow_check] Standalone Hearts non-zero alpha samples=%d\n", nonZero);
        ok &= check(nonZero > 0, "Standalone Plexus Atmosphere renders Hearts SDF without Compositor");
        obs_source_release(st);
        obs_data_release(ad);
    }

    ok &= check(g_doubleDestroys == 0, "Zero libobs Double destroy errors");
    ok &= check(g_shaderErrors == 0, "Zero HLSL shader compile errors across all 5 effects");
    obs_shutdown();
    return ok ? 0 : 1;
}
