#define _CRT_SECURE_NO_WARNINGS
// Headless real-D3D11 libobs E2E verifier for OBS Plexus Glow.
// Tests all 4 entries, all 6 HLSL shaders, all 8 Light/Gobo modes,
// Rim Light + Ignore Source Borders, OBS Group + Exclusion Controls,
// Reactive Spatial Ambilight + Color Match, all 11 Atmosphere modes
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

// ---------------------------------------------------------------------------
// Pixel-correctness checks: assert what the picture looks like, not that it changed.
// ---------------------------------------------------------------------------
using PixelFn = void (*)(uint32_t x, uint32_t y, uint8_t *px);
PixelFn g_painter = nullptr;

void *painted_create(obs_data_t *, obs_source_t *)
{
    auto *d = new CardState();
    d->w = 512;
    d->h = 288;
    std::vector<uint8_t> px(static_cast<size_t>(d->w) * d->h * 4, 0);
    for (uint32_t y = 0; y < d->h; ++y)
        for (uint32_t x = 0; x < d->w; ++x)
            g_painter(x, y, &px[(static_cast<size_t>(y) * d->w + x) * 4]);
    const uint8_t *ptr = px.data();
    obs_enter_graphics();
    d->tex = gs_texture_create(d->w, d->h, GS_RGBA, 1, &ptr, 0);
    obs_leave_graphics();
    return d;
}

void register_painted_source()
{
    static obs_source_info info{};
    info.id = "glow_test_painted";
    info.type = OBS_SOURCE_TYPE_INPUT;
    info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    info.get_name = [](void *) { return "Glow Test Painted"; };
    info.create = painted_create;
    info.destroy = card_destroy;
    info.video_render = card_render;
    info.get_width = [](void *d) { return static_cast<CardState *>(d)->w; };
    info.get_height = [](void *d) { return static_cast<CardState *>(d)->h; };
    obs_register_source(&info);
}

template<int V> void paint_grey(uint32_t, uint32_t, uint8_t *p)
{
    p[0] = p[1] = p[2] = V;
    p[3] = 255;
}
void paint_ramp(uint32_t x, uint32_t, uint8_t *p)
{
    p[0] = p[1] = p[2] = static_cast<uint8_t>(x * 255 / 511);
    p[3] = 255;
}
void paint_white_square(uint32_t x, uint32_t y, uint8_t *p)
{
    const bool on = x >= 226 && x < 286 && y >= 114 && y < 174;
    p[0] = p[1] = p[2] = on ? 255 : 0;
    p[3] = 255;
}
void paint_spot(uint32_t x, uint32_t y, uint8_t *p)
{
    const float dx = static_cast<float>(x) - 100.0f, dy = static_cast<float>(y) - 60.0f;
    p[0] = p[1] = p[2] = dx * dx + dy * dy < 36.0f ? 255 : 25;
    p[3] = 255;
}
void paint_stripes(uint32_t x, uint32_t y, uint8_t *p)
{
    p[0] = p[1] = p[2] = (((x / 16) + (y / 16)) & 1) ? 170 : 40;
    p[3] = 255;
}
void paint_disc_subject(uint32_t x, uint32_t y, uint8_t *p)
{
    const float dx = static_cast<float>(x) - 256.0f, dy = static_cast<float>(y) - 144.0f;
    const bool on = dx * dx + dy * dy < 80.0f * 80.0f;
    p[0] = p[1] = p[2] = on ? 70 : 0;
    p[3] = on ? 255 : 0;
}
void paint_subject(uint32_t x, uint32_t y, uint8_t *p)
{
    const bool on = x >= 206 && x < 306 && y >= 94 && y < 194;
    p[0] = p[1] = p[2] = on ? 100 : 0;
    p[3] = on ? 255 : 0;
}

// One scene + one compositor, torn down automatically.
struct Stage {
    obs_scene_t *scene = nullptr;
    obs_source_t *src = nullptr;
    obs_source_t *comp = nullptr;
    obs_data_t *cs = nullptr;
    std::vector<obs_source_t *> owned;

    Stage()
    {
        static int n = 0;
        const std::string tag = std::to_string(n++);
        scene = obs_scene_create(("Stage" + tag).c_str());
        src = obs_scene_get_source(scene);
        cs = obs_data_create();
        comp = obs_source_create("plexus_glow_compositor_filter", ("StageComp" + tag).c_str(), cs, nullptr);
        obs_source_filter_add(src, comp);
    }
    ~Stage()
    {
        obs_source_filter_remove(src, comp);
        obs_source_release(comp);
        std::vector<obs_sceneitem_t *> rem;
        obs_scene_enum_items(
            scene,
            [](obs_scene_t *, obs_sceneitem_t *it, void *param) {
                obs_sceneitem_addref(it);
                static_cast<std::vector<obs_sceneitem_t *> *>(param)->push_back(it);
                return true;
            },
            &rem);
        for (obs_sceneitem_t *it : rem) {
            obs_sceneitem_remove(it);
            obs_sceneitem_release(it);
        }
        for (obs_source_t *s : owned)
            obs_source_release(s);
        obs_scene_release(scene);
        obs_data_release(cs);
    }
    obs_sceneitem_t *add(PixelFn fn, bool subject = false)
    {
        g_painter = fn;
        obs_source_t *s = obs_source_create_private("glow_test_painted", "Painted", nullptr);
        owned.push_back(s);
        obs_sceneitem_t *it = obs_scene_add(scene, s);
        if (subject)
            obs_data_set_bool(cs, ("subject_" + std::to_string(obs_sceneitem_get_id(it))).c_str(), true);
        return it;
    }
    void add_light(int mode, float radius_px, double coverage)
    {
        obs_data_t *d = obs_data_create();
        obs_data_set_int(d, "light_mode", mode);
        obs_data_set_double(d, "coverage_full", coverage);
        obs_data_set_double(d, "wash_intensity", 1.0);
        obs_source_t *l = obs_source_create_private("plexus_glow_light_source", "StageLight", d);
        obs_data_release(d);
        owned.push_back(l);
        obs_sceneitem_t *it = obs_scene_add(scene, l);
        obs_transform_info ti{};
        ti.alignment = OBS_ALIGN_CENTER;
        ti.pos.x = 256.0f;
        ti.pos.y = 144.0f;
        ti.scale.x = ti.scale.y = 2.0f * radius_px / static_cast<float>(obs_source_get_width(l));
        obs_sceneitem_set_info2(it, &ti);
    }
    ImageRGBA render()
    {
        obs_source_update(comp, cs);
        os_sleep_ms(35);
        (void)render_to_cpu(src, 512, 288);
        return render_to_cpu(src, 512, 288);
    }
};

int max_channel_delta(const uint8_t *a, const uint8_t *b)
{
    return std::max({std::abs(int(a[0]) - int(b[0])), std::abs(int(a[1]) - int(b[1])),
                     std::abs(int(a[2]) - int(b[2]))});
}

bool run_pixel_checks()
{
    bool ok = true;
    register_painted_source();

    { // Rim light must not touch the scene when no Subject is visible
        Stage st;
        st.add(paint_grey<60>);
        obs_sceneitem_t *subj = st.add(paint_subject, true);
        obs_data_set_bool(st.cs, "rim_enabled", true);
        ImageRGBA on = st.render();
        const uint8_t grey[3] = {60, 60, 60};
        ok &= check(on.at(256, 96)[2] > on.at(256, 180)[2] + 20, "Rim Light brightens the Subject edge, not its body");
        obs_sceneitem_set_visible(subj, false);
        ImageRGBA off = st.render();
        ok &= check(max_channel_delta(off.at(20, 20), grey) <= 2, "Rim Light leaves the scene alone when the Subject is hidden");
    }

    { // The rim follows the form: thick where it faces the light, thinning to nothing around the side
        Stage st;
        st.add(paint_grey<40>);
        st.add(paint_disc_subject, true);
        obs_data_set_bool(st.cs, "rim_enabled", true);
        obs_data_set_int(st.cs, "rim_style", GLOW_RIM_ONE_SOFT);
        obs_data_set_double(st.cs, "rim_angle_deg", -90.0); // light from the left
        ImageRGBA im = st.render();
        auto thickness = [&](float deg) {
            int n = 0;
            const float a = deg * 0.0174533f;
            for (int k = 0; k < 60; ++k) {
                const float r = 78.0f - static_cast<float>(k);
                n += im.at(static_cast<uint32_t>(256.0f + std::cos(a) * r),
                           static_cast<uint32_t>(144.0f - std::sin(a) * r))[2] > 95;
            }
            return n;
        };
        const int facing = thickness(180.0f), slanted = thickness(125.0f), away = thickness(0.0f);
        std::printf("[glow_check] Rim thickness: facing=%d slanted=%d away=%d px\n", facing, slanted, away);
        int soft = 0; // width of the gradual fade between the bright edge and the bare body
        for (uint32_t x = 178; x < 240; ++x) {
            const int b = im.at(x, 144)[2];
            soft += b > 78 && b < 200;
        }
        std::printf("[glow_check] Rim inner fade: %d px, profile", soft);
        for (uint32_t x = 176; x < 206; x += 2)
            std::printf(" %d", im.at(x, 144)[2]);
        std::printf("\n");
        ok &= check(soft >= 8, "Rim Light spills softly around the form instead of ending in a hard line");
        ok &= check(facing > slanted && slanted > 0 && away == 0, "Rim Light tapers around the Subject's form");
        ok &= check(im.at(183, 144)[2] < 250 && im.at(256, 144)[2] < 80, "Rim Light fades inward and leaves the middle alone");
    }

    { // Second and third lights must know who the Subject is, exactly like the first
        ImageRGBA one, two;
        for (int n = 1; n <= 2; ++n) {
            Stage st;
            st.add(paint_grey<110>);
            st.add(paint_subject, true);
            for (int k = 0; k < n; ++k)
                st.add_light(GLOW_LIGHT_BLINDS, 200.0f, 1.0);
            (n == 1 ? one : two) = st.render();
        }
        int hi = 0, lo2 = 255, hi2 = 0;
        for (uint32_t y = 0; y < 288; ++y)
            hi = std::max<int>(hi, one.at(30, y)[0]);
        for (uint32_t y = 0; y < 288; ++y)
            if (one.at(30, y)[0] >= hi - 1) {
                lo2 = std::min<int>(lo2, two.at(30, y)[0]);
                hi2 = std::max<int>(hi2, two.at(30, y)[0]);
            }
        std::printf("[glow_check] Stacked blinds, lit slats on the wall: %d..%d\n", lo2, hi2);
        ok &= check(hi2 - lo2 <= 12, "A second light lands on the wall where the first one does");
    }

    { // Drifting fog
        Stage st;
        st.add(paint_grey<40>);
        st.add(paint_subject, true);
        obs_data_set_double(st.cs, "exposure_ev", 0.01);
        ImageRGBA off = st.render();
        obs_data_set_double(st.cs, "fog_amount", 0.8);
        obs_data_set_double(st.cs, "fog_height", 1.0);
        ImageRGBA full = st.render();
        auto row_mean = [](const ImageRGBA &a, const ImageRGBA &b, uint32_t y0, uint32_t y1) {
            double s = 0.0;
            int n = 0;
            for (uint32_t y = y0; y < y1; ++y)
                for (uint32_t x = 0; x < 180; ++x, ++n)
                    s += max_channel_delta(a.at(x, y), b.at(x, y));
            return s / n;
        };
        const double wall = row_mean(off, full, 0, 288);
        double body = 0.0;
        for (uint32_t y = 110; y < 180; ++y)
            for (uint32_t x = 220; x < 292; ++x)
                body += max_channel_delta(off.at(x, y), full.at(x, y)) / (70.0 * 72.0);
        std::printf("[glow_check] Fog change: wall %.1f, Subject %.1f\n", wall, body);
        ok &= check(wall > 6.0, "Fog fills the room");
        ok &= check(body < 14.0, "Fog stays thin across the Subject");

        os_sleep_ms(50);
        for (int i = 0; i < 60; ++i) {
            os_sleep_ms(16);
            (void)render_to_cpu(st.src, 512, 288);
        }
        ok &= check(row_mean(full, render_to_cpu(st.src, 512, 288), 0, 288) > 0.4, "Fog drifts over time");

        obs_data_set_double(st.cs, "fog_height", 0.2);
        ImageRGBA low = st.render();
        ok &= check(row_mean(off, low, 200, 288) > row_mean(off, low, 0, 88) * 2.0 + 1.0, "Low fog hugs the floor");
        obs_data_set_double(st.cs, "fog_amount", 0.0);
        ok &= check(row_mean(off, st.render(), 0, 288) < 0.6, "Fog at zero leaves no trace");
    }

    { // Scenery & lens: each effect does its own thing, behind the Subject, and leaves no trace at zero
        auto body_delta = [](const ImageRGBA &a, const ImageRGBA &b) {
            int m = 0;
            for (uint32_t y = 130; y < 170; ++y)
                for (uint32_t x = 236; x < 276; ++x)
                    m = std::max<int>(m, max_channel_delta(a.at(x, y), b.at(x, y)));
            return m;
        };
        auto wall_delta = [](const ImageRGBA &a, const ImageRGBA &b) {
            double s = 0.0;
            for (uint32_t y = 0; y < 288; ++y)
                for (uint32_t x = 0; x < 170; ++x)
                    s += max_channel_delta(a.at(x, y), b.at(x, y));
            return s / (288.0 * 170.0);
        };

        {
            Stage st;
            st.add(paint_grey<40>);
            st.add(paint_disc_subject, true);
            obs_data_set_double(st.cs, "exposure_ev", 0.01);
            ImageRGBA off = st.render();

            obs_data_set_double(st.cs, "beam_amount", 1.0);
            ImageRGBA beams = st.render();
            ok &= check(wall_delta(off, beams) > 6.0, "Stage Beams light the room");
            ok &= check(body_delta(off, beams) < 24, "Stage Beams stay behind the Subject");
            { // Light from behind reaches the Subject's outline, not the middle
                double edge = 0.0, middle = 0.0;
                int ne = 0, nm = 0;
                for (uint32_t y = 0; y < 288; ++y)
                    for (uint32_t x = 0; x < 512; ++x) {
                        const double r = std::hypot(x - 256.0, y - 150.0);
                        if (off.at(x, y)[0] < 60) // wall, not Subject
                            continue;
                        const int dl = max_channel_delta(off.at(x, y), beams.at(x, y));
                        const bool near_wall = off.at(x > 4 ? x - 4 : 0, y)[0] < 60 ||
                                               off.at(std::min(x + 4, 511u), y)[0] < 60;
                        if (near_wall) { edge += dl; ++ne; }
                        else if (r < 20.0) { middle += dl; ++nm; }
                    }
                edge /= std::max(ne, 1);
                middle /= std::max(nm, 1);
                std::printf("[glow_check] Beam light on the Subject: edge +%.1f, middle +%.1f\n", edge, middle);
                ok &= check(ne > 50 && nm > 50 && edge > middle * 1.5 + 15.0, "Stage Beams light the Subject's edges");
            }
            for (int i = 0; i < 40; ++i) {
                os_sleep_ms(16);
                (void)render_to_cpu(st.src, 512, 288);
            }
            ok &= check(wall_delta(beams, render_to_cpu(st.src, 512, 288)) > 0.8, "Stage Beams move");
            obs_data_set_double(st.cs, "beam_amount", 0.0);

            obs_data_set_double(st.cs, "aurora_amount", 1.0);
            ImageRGBA aurora = st.render();
            double green = 0.0, floor = 0.0;
            for (uint32_t x = 0; x < 512; ++x) {
                for (uint32_t y = 0; y < 150; ++y)
                    green += aurora.at(x, y)[1] - off.at(x, y)[1];
                for (uint32_t y = 250; y < 288; ++y)
                    floor += max_channel_delta(aurora.at(x, y), off.at(x, y));
            }
            green /= 512.0 * 150.0;
            floor /= 512.0 * 38.0;
            std::printf("[glow_check] Northern lights: sky green +%.1f, floor %.1f\n", green, floor);
            // They light the room a little, so the floor may pick up a faint tint but never the curtains
            ok &= check(green > 5.0 && floor < green * 0.2, "Northern Lights hang in the sky, not on the floor");
            obs_data_set_double(st.cs, "aurora_amount", 0.0);

            // Watch six seconds of storm: strikes must appear, go dark again, and miss the Subject
            obs_data_set_double(st.cs, "bolt_amount", 1.0);
            obs_data_set_double(st.cs, "bolt_frequency", 1.0);
            (void)st.render();
            int brightest = 0, body = 0, dark_frames = 0;
            double halo = 0.0;
            for (int i = 0; i < 300; ++i) {
                os_sleep_ms(16);
                ImageRGBA im = render_to_cpu(st.src, 512, 288);
                int peak = 0;
                double mean = 0.0;
                for (uint32_t y = 0; y < 288; y += 3)
                    for (uint32_t x = 0; x < 512; ++x) {
                        const int dl = max_channel_delta(off.at(x, y), im.at(x, y));
                        peak = std::max(peak, dl);
                        mean += dl / (512.0 * 96.0);
                    }
                brightest = std::max(brightest, peak);
                halo = std::max(halo, mean);
                dark_frames += peak <= 2;
                body = std::max(body, body_delta(off, im));
            }
            std::printf("[glow_check] Bolts: peak +%d, brightest frame mean +%.1f, dark frames %d/300, Subject +%d\n",
                        brightest, halo, dark_frames, body);
            ok &= check(brightest > 150 && halo > 6.0, "Lightning Bolts strike and light the room");
            ok &= check(dark_frames > 60, "Lightning Bolts go dark between strikes");
            ok &= check(body < 60, "Lightning Bolts strike behind the Subject");
            obs_data_set_double(st.cs, "bolt_amount", 0.0);
            ok &= check(wall_delta(off, st.render()) < 0.6, "Scenery at zero leaves no trace");
        }
        {
            Stage st;
            st.add(paint_stripes);
            st.add(paint_disc_subject, true);
            obs_data_set_double(st.cs, "exposure_ev", 0.01);
            ImageRGBA off = st.render();
            obs_data_set_double(st.cs, "glass_amount", 0.9);
            ImageRGBA glass = st.render();
            ok &= check(wall_delta(off, glass) > 4.0, "Rain on Glass bends and mists the room");
            ok &= check(body_delta(off, glass) <= 2, "Rain on Glass keeps the Subject clean by default");
            obs_data_set_double(st.cs, "glass_amount", 0.0);
            for (int mode = 1; mode <= 2; ++mode) {
                obs_data_set_int(st.cs, "wave_mode", mode);
                obs_data_set_double(st.cs, "wave_amount", 1.0);
                ImageRGBA wave = st.render();
                ok &= check(wall_delta(off, wave) > 1.5, mode == 1 ? "Heat Shimmer bends the room"
                                                                  : "Underwater Ripple bends the room");
            }
            obs_data_set_int(st.cs, "wave_mode", 0);
            ok &= check(wall_delta(off, st.render()) < 0.6, "Glass & lens at zero leave no trace");
        }
        {
            Stage st;
            st.add(paint_grey<90>);
            obs_data_set_double(st.cs, "exposure_ev", 0.01);
            ImageRGBA off = st.render();
            obs_data_set_double(st.cs, "glass_amount", 0.9);
            ImageRGBA glass = st.render();
            double mean = 0.0;
            for (uint32_t y = 0; y < 288; ++y)
                for (uint32_t x = 0; x < 512; ++x)
                    mean += (glass.at(x, y)[0] - off.at(x, y)[0]) / (512.0 * 288.0);
            std::printf("[glow_check] Glass over flat grey shifts brightness by %+.2f\n", mean);
            ok &= check(std::fabs(mean) < 6.0, "Rain on Glass does not brighten or darken the room");
        }
        {
            Stage st;
            st.add(paint_spot);
            obs_data_set_double(st.cs, "exposure_ev", 0.01);
            ImageRGBA off = st.render();
            obs_data_set_double(st.cs, "streak_amount", 1.0);
            ImageRGBA im = st.render();
            const int side = im.at(135, 60)[2] - off.at(135, 60)[2];
            const int below = im.at(100, 95)[2] - off.at(100, 95)[2];
            std::printf("[glow_check] Lens streak: 35 px sideways +%d, 35 px down +%d\n", side, below);
            ok &= check(side >= 6 && below <= 1, "Lens Streaks run sideways from highlights only");
        }
        { // A soft spotlight has no visible outline
            Stage st;
            st.add(paint_grey<128>);
            obs_data_t *d = obs_data_create();
            obs_data_set_int(d, "light_mode", GLOW_LIGHT_SPOTLIGHT);
            obs_data_set_double(d, "softness", 0.8);
            obs_data_set_double(d, "brightness_ev", 1.0);
            obs_data_set_double(d, "darkness", 2.0);
            obs_source_t *l = obs_source_create_private("plexus_glow_light_source", "SoftSpot", d);
            obs_data_release(d);
            st.owned.push_back(l);
            obs_sceneitem_t *it = obs_scene_add(st.scene, l);
            obs_transform_info ti{};
            ti.alignment = OBS_ALIGN_CENTER;
            ti.pos.x = 256.0f;
            ti.pos.y = 144.0f;
            ti.scale.x = ti.scale.y = 200.0f / static_cast<float>(obs_source_get_width(l));
            obs_sceneitem_set_info2(it, &ti);
            ImageRGBA im = st.render();
            int steepest = 0;
            for (uint32_t x = 20; x < 488; ++x)
                steepest = std::max(steepest, std::abs(im.at(x + 4, 144)[1] - im.at(x, 144)[1]));
            std::printf("[glow_check] Soft spotlight: steepest 4 px step %d, centre %d, corner %d\n", steepest,
                        im.at(256, 144)[1], im.at(5, 5)[1]);
            ok &= check(im.at(256, 144)[1] > im.at(5, 5)[1] + 60, "Spotlight still pools light");
            ok &= check(steepest <= 14, "A soft Spotlight fades out without a visible ring");
        }
    }

    { // Environments load the whole particle recipe, and nothing leaks from one into the next
        struct Expect { int env, shape; bool behind; const char *name; };
        const Expect envs[] = {
            {1, GLOW_SHAPE_RAIN_STREAK, false, "Thunderstorm"}, {2, GLOW_SHAPE_EMBER_CINDER, false, "Campfire"},
            {3, GLOW_SHAPE_AIR_BUBBLE, false, "Underwater"},    {4, GLOW_SHAPE_SOFT_DOT, false, "Haunted"},
            {5, GLOW_SHAPE_GLOW_ORB, true, "Outer Space"},      {6, GLOW_SHAPE_RAIN_STREAK, false, "Cyberpunk Alley"},
            {7, GLOW_SHAPE_SNOW_CLUMP, true, "Winter Cabin"},
            {8, GLOW_SHAPE_SOFT_DOT, false, "Concert Stage"},
        };
        Stage st;
        st.add(paint_grey<60>);
        (void)st.render();
        const std::string base = obs_source_get_name(st.src);
        for (const Expect &e : envs) {
            obs_data_t *cmd = obs_data_create();
            obs_data_set_int(cmd, "apply_environment_cmd", e.env);
            obs_source_update(st.comp, cmd);
            obs_data_release(cmd);
            os_sleep_ms(35);
            (void)render_to_cpu(st.src, 512, 288);
            obs_sceneitem_t *it = obs_scene_find_source(st.scene, (base + " [Env Atmosphere]").c_str());
            obs_data_t *s = it ? obs_source_get_settings(obs_sceneitem_get_source(it)) : nullptr;
            bool good = s && obs_data_get_int(s, "shape") == e.shape &&
                        (obs_data_get_int(s, "depth_placement") == GLOW_DEPTH_BEHIND) == e.behind;
            obs_data_release(s);
            ok &= check(good, (std::string("Environment uses its own particles: ") + e.name).c_str());
        }
        { // Concert Stage brings its beams, takes them away again, and answers the external trigger
            obs_data_t *cs = obs_source_get_settings(st.comp);
            ok &= check(obs_data_get_double(cs, "beam_amount") > 0.5, "Concert Stage turns on Stage Beams");
            auto trigger = [&](const char *action) {
                calldata_t cd = {};
                calldata_set_string(&cd, "target", "");
                calldata_set_string(&cd, "action", action);
                proc_handler_call(obs_get_proc_handler(), "plexus_glow_trigger", &cd);
                const bool success = calldata_bool(&cd, "success");
                calldata_free(&cd);
                return success;
            };
            ok &= check(trigger("env_7") && obs_data_get_double(cs, "beam_amount") < 0.001,
                        "Leaving Concert Stage turns Stage Beams off");
            ok &= check(trigger("env_8") && obs_data_get_double(cs, "beam_amount") > 0.5,
                        "External trigger env_8 applies Concert Stage");
            (void)trigger("env_7");
            obs_data_release(cs);
        }
        obs_sceneitem_t *lt = obs_scene_find_source(st.scene, (base + " [Env Light]").c_str());
        obs_data_t *ls = lt ? obs_source_get_settings(obs_sceneitem_get_source(lt)) : nullptr;
        ok &= check(ls && !obs_data_has_user_value(ls, "darkness"), "Environments do not inherit the previous light's settings");
        obs_data_release(ls);
    }

    { // Protected overlay stays solid at every Master Intensity, in split view, and vanishes when hidden
        Stage st;
        st.add(paint_grey<60>);
        obs_sceneitem_t *chat = st.add(paint_white_square);
        obs_source_t *ctrl = obs_source_create_private("plexus_glow_controls_filter", "Exclude", nullptr);
        obs_source_filter_add(obs_sceneitem_get_source(chat), ctrl);
        obs_source_release(ctrl);
        obs_data_set_double(st.cs, "exposure_ev", 0.5);
        bool solid = true;
        for (double mi : {1.0, 0.75, 0.5, 0.25, 0.0}) {
            obs_data_set_double(st.cs, "master_intensity", mi);
            ImageRGBA im = st.render();
            solid &= im.at(256, 144)[0] >= 254 && im.at(20, 20)[0] <= 1;
        }
        ok &= check(solid, "Master Intensity never fades protected chat / alerts");
        obs_data_set_double(st.cs, "master_intensity", 1.0);
        obs_data_set_int(st.cs, "debug_view", 1);
        ok &= check(st.render().at(240, 144)[0] >= 254, "Split view keeps protected overlays on the Before side");
        obs_data_set_int(st.cs, "debug_view", 0);
        obs_sceneitem_set_visible(chat, false);
        ok &= check(st.render().at(256, 144)[0] < 120, "Hidden protected overlay leaves no ghost behind");
    }

    { // Light Wash reaches the canvas at an ordinary size and falls off downstream
        Stage st;
        st.add(paint_grey<90>);
        st.add_light(GLOW_LIGHT_WASH, 144.0f, 0.0);
        ImageRGBA im = st.render();
        ok &= check(im.at(256, 144)[0] > 120 && im.at(256, 10)[0] > im.at(256, 280)[0] + 15,
                    "Light Wash lights the canvas at normal size with a directional gradient");
    }

    { // Drop shadow exists with no light and with every kind of linked light
        struct Case { int mode; bool linked; const char *msg; };
        const Case cases[] = {
            {-1, true, "Drop Shadow renders without a Scene Light"},
            {GLOW_LIGHT_SPOTLIGHT, true, "Linked Drop Shadow renders under Spotlight"},
            {GLOW_LIGHT_WASH, true, "Linked Drop Shadow renders under Wash"},
            {GLOW_LIGHT_DIRECTIONAL, true, "Linked Drop Shadow renders under Directional"},
            {GLOW_LIGHT_BLINDS, true, "Linked Drop Shadow renders under Blinds"},
            {GLOW_LIGHT_DIRECTIONAL, false, "Unlinked Drop Shadow renders under Directional"},
        };
        for (const Case &c : cases) {
            Stage st;
            st.add(paint_grey<150>);
            st.add(paint_subject, true);
            if (c.mode >= 0)
                st.add_light(c.mode, 200.0f, 1.0);
            obs_data_set_double(st.cs, "exposure_ev", 0.05);
            obs_data_set_bool(st.cs, "shadow_follow", c.linked);
            obs_data_set_double(st.cs, "shadow_opacity", 1.0);
            obs_data_set_double(st.cs, "shadow_distance", 0.08);
            obs_data_set_bool(st.cs, "shadow_enabled", false);
            ImageRGBA off = st.render();
            obs_data_set_bool(st.cs, "shadow_enabled", true);
            ImageRGBA on = st.render();
            int shadowed = 0;
            for (uint32_t y = 0; y < 288; ++y)
                for (uint32_t x = 0; x < 512; ++x)
                    shadowed += (off.at(x, y)[0] > on.at(x, y)[0] + 8) ? 1 : 0;
            ok &= check(shadowed > 300, c.msg);
        }
    }

    { // Directional beam respects its width
        Stage st;
        st.add(paint_grey<120>);
        st.add_light(GLOW_LIGHT_DIRECTIONAL, 70.0f, 0.0);
        ImageRGBA im = st.render();
        ok &= check(im.at(256, 144)[0] > im.at(20, 144)[0] + 30, "Directional light is a beam, not a flat fill");
    }

    { // Tone curves: monotonic, highlights never fold to black, contrast pivots on mid-grey
        struct Tone { double bright, contrast, ev; const char *msg; };
        const Tone tones[] = {
            {1.0, 0.0, 2.0, "Brightness +1 at +2 EV keeps highlights bright"},
            {0.0, 1.0, 2.0, "Contrast +1 at +2 EV keeps highlights bright"},
            {-0.5, -1.0, 0.0, "Negative Brightness / Contrast stays monotonic"},
        };
        for (const Tone &t : tones) {
            Stage st;
            st.add(paint_ramp);
            obs_data_set_double(st.cs, "brightness", t.bright);
            obs_data_set_double(st.cs, "contrast", t.contrast);
            obs_data_set_double(st.cs, "exposure_ev", t.ev);
            ImageRGBA im = st.render();
            bool mono = true;
            for (uint32_t x = 1; x < 512; ++x)
                mono &= im.at(x, 144)[0] + 1 >= im.at(x - 1, 144)[0];
            ok &= check(mono && im.at(511, 144)[0] > 120, t.msg);
        }
        Stage st;
        st.add(paint_ramp);
        obs_data_set_double(st.cs, "contrast", 1.0);
        ImageRGBA im = st.render();
        ok &= check(std::abs(int(im.at(256, 144)[0]) - 128) <= 3 && im.at(128, 144)[0] < 60 && im.at(384, 144)[0] > 196,
                    "Contrast pivots on mid-grey");
    }

    { // Glow: more spread means wider, with no loss of total light
        double far_px[2] = {}, total[2] = {};
        for (int i = 0; i < 2; ++i) {
            Stage st;
            st.add(paint_white_square);
            obs_data_set_int(st.cs, "screen_mode", GLOW_SCREEN_GLOW);
            obs_data_set_double(st.cs, "screen_opacity", 1.0);
            obs_data_set_double(st.cs, "screen_intensity", 1.0);
            obs_data_set_double(st.cs, "screen_spread", i == 0 ? 2.0 : 6.0);
            ImageRGBA im = st.render();
            far_px[i] = im.at(316, 144)[0];
            for (uint32_t x = 288; x < 512; ++x)
                total[i] += im.at(x, 144)[0];
        }
        std::printf("[glow_check] Glow spread 2 -> 6: 30px halo %.0f -> %.0f, total %.0f -> %.0f\n",
                    far_px[0], far_px[1], total[0], total[1]);
        ok &= check(far_px[1] > far_px[0] + 5 && total[1] > total[0], "Light Spread widens the glow instead of dimming it");
    }

    { // Soft Light / Diffusion never darken flat areas
        const PixelFn greys[] = {paint_grey<64>, paint_grey<128>, paint_grey<200>};
        const int vals[] = {64, 128, 200};
        for (int mode : {GLOW_SCREEN_SOFT_LIGHT, GLOW_SCREEN_DIFFUSION}) {
            bool lifts = true;
            for (int i = 0; i < 3; ++i) {
                Stage st;
                st.add(greys[i]);
                obs_data_set_int(st.cs, "screen_mode", mode);
                obs_data_set_double(st.cs, "screen_opacity", 1.0);
                obs_data_set_double(st.cs, "screen_intensity", 1.0);
                const int v = st.render().at(256, 144)[0];
                lifts &= v >= vals[i] - 1 && v < vals[i] + 40;
            }
            ok &= check(lifts, mode == GLOW_SCREEN_DIFFUSION ? "Diffusion does not darken flat areas"
                                                             : "Soft Light does not darken flat areas");
        }
    }

    { // Standalone particles show the picked colour
        obs_data_t *d = obs_data_create();
        obs_data_set_int(d, "atmo_mode", GLOW_ATMO_DUST);
        obs_data_set_int(d, "shape", GLOW_SHAPE_SOFT_DOT);
        obs_data_set_int(d, "density", 120);
        obs_data_set_double(d, "size", 60.0);
        obs_data_set_double(d, "size_variation", 0.0);
        obs_data_set_double(d, "opacity", 1.0);
        obs_data_set_double(d, "body_opacity", 1.0);
        obs_data_set_double(d, "emission", 0.0);
        obs_data_set_double(d, "depth_scale", 0.0);
        obs_data_set_double(d, "depth_blur", 0.0);
        obs_data_set_int(d, "color", 0xFF808080);
        obs_source_t *s = obs_source_create("plexus_glow_atmosphere_source", "ColourDots", d, nullptr);
        ImageRGBA im;
        for (int i = 0; i < 60; ++i) {
            os_sleep_ms(16);
            im = render_to_cpu(s, 1920, 1080);
        }
        int best_a = 0, val = 0;
        for (size_t i = 0; i < im.px.size(); i += 4) {
            if (im.px[i + 3] > best_a) {
                best_a = im.px[i + 3];
                val = im.px[i];
            }
        }
        std::printf("[glow_check] Standalone particle: picked 128, got %d at alpha %d\n", val, best_a);
        ok &= check(best_a > 200 && std::abs(val * 255 / best_a - 128) <= 4, "Standalone Atmosphere shows the picked colour");
        obs_source_release(s);
        obs_data_release(d);
    }

    { // Cat stickers: solid, with dark ink, light fur and pink blush
        obs_data_t *d = obs_data_create();
        obs_data_set_int(d, "atmo_mode", GLOW_ATMO_CATS);
        obs_data_set_int(d, "shape", GLOW_SHAPE_CAT_HEAD);
        obs_data_set_int(d, "density", 60);
        obs_data_set_double(d, "size", 60.0);
        obs_data_set_double(d, "opacity", 1.0);
        obs_data_set_double(d, "body_opacity", 1.0);
        obs_data_set_double(d, "emission", 0.0);
        obs_data_set_double(d, "depth_blur", 0.0);
        obs_data_set_int(d, "color", 0xFFEAF6FF);
        obs_source_t *s = obs_source_create("plexus_glow_atmosphere_source", "Cats", d, nullptr);
        ImageRGBA im;
        for (int i = 0; i < 60; ++i) {
            os_sleep_ms(16);
            im = render_to_cpu(s, 1920, 1080);
        }
        int ink = 0, fur = 0, pink = 0;
        for (size_t i = 0; i < im.px.size(); i += 4) {
            if (im.px[i + 3] < 250)
                continue;
            const int r = im.px[i], g = im.px[i + 1], b = im.px[i + 2];
            ink += r < 60 && g < 60 && b < 60;
            fur += r > 225 && g > 215 && b > 200;
            pink += r > 225 && g < 200 && r - g > 50;
        }
        std::printf("[glow_check] Cats: ink %d, fur %d, pink %d px\n", ink, fur, pink);
        ok &= check(ink > 500 && fur > ink && pink > 100 && pink < fur, "Cat Head draws ink, fur and blush");
        obs_source_release(s);
        obs_data_release(d);
    }
    return ok;
}

// HDR / 10-bit canvas: switching the compositor on must not shift the exposure of the scene.
bool run_canvas_check(obs_video_info ovi, enum video_format fmt, enum video_colorspace vcs, const char *msg)
{
    ovi.output_format = fmt;
    ovi.colorspace = vcs;
    if (obs_reset_video(&ovi) != OBS_VIDEO_SUCCESS)
        return check(false, msg);
    auto centre = [](obs_source_t *src) {
        const enum gs_color_space space = obs_source_get_color_space(src, 0, nullptr);
        float out = -1.0f;
        obs_enter_graphics();
        gs_texrender_t *tr = gs_texrender_create(GS_RGBA16F, GS_ZS_NONE);
        if (gs_texrender_begin_with_color_space(tr, 512, 288, space)) {
            const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
            gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
            gs_ortho(0.0f, 512.0f, 0.0f, 288.0f, -100.0f, 100.0f);
            obs_source_video_render(src);
            gs_texrender_end(tr);
        }
        gs_stagesurf_t *st = gs_stagesurface_create(512, 288, GS_RGBA16F);
        gs_stage_texture(st, gs_texrender_get_texture(tr));
        uint8_t *mapped = nullptr;
        uint32_t ls = 0;
        if (gs_stagesurface_map(st, &mapped, &ls)) {
            uint16_t h = 0;
            std::memcpy(&h, mapped + static_cast<size_t>(ls) * 144 + 256 * 8, sizeof(h));
            const int e = (h >> 10) & 31;
            const float m = static_cast<float>(h & 1023);
            out = e ? std::ldexp(1.0f + m / 1024.0f, e - 15) : std::ldexp(m, -24);
            gs_stagesurface_unmap(st);
        }
        gs_stagesurface_destroy(st);
        gs_texrender_destroy(tr);
        obs_leave_graphics();
        return out;
    };
    Stage st;
    st.add(paint_grey<128>);
    (void)st.render();
    const float idle = centre(st.src);
    obs_data_set_double(st.cs, "saturation", 0.05);
    (void)st.render();
    const float active = centre(st.src);
    std::printf("[glow_check] %s: idle=%.3f active=%.3f\n", msg, idle, active);
    return check(idle > 0.05f && std::fabs(idle - active) < 0.01f, msg);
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
        // Frame 1 primes staging surface; Frame 2 reads back primed centroid (previous-frame readback).
        (void)render_to_cpu(sceneSrc, W, H);
        os_sleep_ms(20);
        ImageRGBA reactImg = render_to_cpu(sceneSrc, W, H);
        ok &= check(reactImg.at(256, 144)[3] == 255 && count_diff_pixels(refUnlit, reactImg, 12) > 50,
                    "Reactive Spatial Ambilight + double-buffered Centroid Rim Tracking modify scene lighting");

        // Verify UUID persistence into obs_source_get_settings(comp)
        const char *cardUuid = obs_source_get_uuid(reactCard);
        {
            obs_data_t *liveS = obs_source_get_settings(comp);
            const char *savedUuid = obs_data_get_string(liveS, "reactive_source_uuid");
            ok &= check(cardUuid && *cardUuid && savedUuid && std::strcmp(cardUuid, savedUuid) == 0,
                        "Persistent UUID written back to compositor obs_data_t settings");
            obs_data_release(liveS);
        }

        // Rename source under the hood — UUID reference must keep reactive tracking alive & sync display name!
        obs_source_set_name(reactCard, "CyanGameRenamed");
        os_sleep_ms(25);
        ImageRGBA reactRenamed = render_to_cpu(sceneSrc, W, H);
        ok &= check(reactRenamed.at(256, 144)[3] == 255 && count_diff_pixels(refUnlit, reactRenamed, 12) > 50,
                    "UUID rename survival: Reactive source still drives lighting after rename");
        {
            obs_data_t *liveS = obs_source_get_settings(comp);
            const char *savedName = obs_data_get_string(liveS, "reactive_source");
            ok &= check(savedName && std::strcmp(savedName, "CyanGameRenamed") == 0,
                        "Renamed display name synced back into persistent obs_data_t settings");
            obs_data_release(liveS);
        }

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

        // 5d) Honest 3-point OKLab Snapshot Morph + persistence across unrelated updates
        {
            // Freeze animated god rays on `light` so pixel comparisons test snapshot state strictly
            obs_data_set_double(ltD, "rays_amount", 0.0);
            obs_source_update(light, ltD);
            obs_set_output_source(0, sceneSrc);
            os_sleep_ms(40);

            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFF3030));
            obs_data_set_double(cs, "exposure_ev", 0.35);
            obs_data_set_double(cs, "snapshot_duration", 0.5);
            obs_data_set_int(cs, "trigger_snapshot_cmd", -1); // Save slot A (warm red +0.35 EV)
            obs_source_update(comp, cs);
            os_sleep_ms(40);
            ImageRGBA snapA = render_to_cpu(sceneSrc, W, H);
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);

            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFF3090FF));
            obs_data_set_double(cs, "exposure_ev", -0.35);
            obs_data_set_int(cs, "trigger_snapshot_cmd", -2); // Save slot B (cool blue -0.35 EV)
            obs_source_update(comp, cs);
            os_sleep_ms(40);
            ImageRGBA snapB = render_to_cpu(sceneSrc, W, H);
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);
            const int abDiff = count_diff_pixels(snapA, snapB, 10);
            std::printf("[glow_check] Snapshot A vs B diff=%d\n", abDiff);
            ok &= check(abDiff > 100, "Snapshot A and B are visually distinct");

            // Recall slot A with 0.5s OKLab morph transition
            obs_data_set_int(cs, "trigger_snapshot_cmd", 1);
            obs_source_update(comp, cs);
            os_sleep_ms(220);
            ImageRGBA morphMid = render_to_cpu(sceneSrc, W, H);
            const int midVsB = count_diff_pixels(snapB, morphMid, 10);
            const int midVsA = count_diff_pixels(snapA, morphMid, 10);
            std::printf("[glow_check] Morph mid vs B=%d, mid vs A=%d\n", midVsB, midVsA);
            ok &= check(morphMid.at(256, 144)[3] == 255 && midVsB > 100 && midVsA > 100,
                        "OKLab Snapshot Morph midpoint differs from BOTH start (B) and destination (A)");

            // Wait generously past 0.5s (account for deferred video_tick start)
            os_sleep_ms(750);
            ImageRGBA morphEnd = render_to_cpu(sceneSrc, W, H);
            const int endVsA = count_diff_pixels(snapA, morphEnd, 6);
            std::printf("[glow_check] Morph end vs A diff=%d\n", endVsA);
            ok &= check(endVsA == 0, "Completed OKLab Snapshot Morph matches destination (A)");

            // Change an unrelated property via live settings — recalled look must NOT revert!
            obs_data_t *liveS = obs_source_get_settings(comp);
            obs_data_set_int(liveS, "perf_profile", 2);
            obs_source_update(comp, liveS);
            obs_data_release(liveS);
            os_sleep_ms(40);
            ImageRGBA afterTweak = render_to_cpu(sceneSrc, W, H);
            const int tweakVsA = count_diff_pixels(snapA, afterTweak, 6);
            std::printf("[glow_check] After unrelated tweak vs A diff=%d\n", tweakVsA);
            ok &= check(tweakVsA == 0,
                        "Recalled snapshot persists across unrelated property updates (no revert)");

            obs_set_output_source(0, nullptr);
            obs_data_set_int(cs, "perf_profile", 1);
            obs_data_set_int(cs, "tint_color", argb_to_abgr(0xFFFFFFFF));
            obs_data_set_double(cs, "exposure_ev", 0.0);
            obs_data_set_int(cs, "trigger_snapshot_cmd", 0);
            obs_data_set_double(cs, "snapshot_duration", 0.0);
            obs_source_update(comp, cs);
        }

        // 5e) 8 Coordinated Studio Environments (idempotent reuse) + .plexusglow.json Pack Roundtrip
        {
            auto count_scene_items = [&](obs_scene_t *sc) {
                int c = 0;
                obs_scene_enum_items(
                    sc,
                    [](obs_scene_t *, obs_sceneitem_t *, void *param) {
                        ++(*static_cast<int *>(param));
                        return true;
                    },
                    &c);
                return c;
            };

            obs_data_set_int(cs, "apply_environment_cmd", 1); // Thunderstorm
            obs_source_update(comp, cs);
            os_sleep_ms(20);
            const int itemsAfterEnv1 = count_scene_items(scene);
            ImageRGBA env1 = render_to_cpu(sceneSrc, W, H);
            ok &= check(env1.at(256, 144)[3] == 255, "Studio Environment 1 (Thunderstorm) renders cleanly");

            for (int envId = 2; envId <= 8; ++envId) {
                obs_data_set_int(cs, "apply_environment_cmd", envId);
                obs_source_update(comp, cs);
                os_sleep_ms(15);
                ImageRGBA eImg = render_to_cpu(sceneSrc, W, H);
                char emsg[96];
                std::snprintf(emsg, sizeof(emsg), "Studio Environment %d renders cleanly", envId);
                ok &= check(eImg.at(256, 144)[3] == 255, emsg);
            }
            const int itemsAfterEnvLast = count_scene_items(scene);
            std::printf("[glow_check] Scene items after env1=%d, after env8=%d\n",
                        itemsAfterEnv1, itemsAfterEnvLast);
            ok &= check(itemsAfterEnvLast == itemsAfterEnv1,
                        "Studio Environments reuse [Env Light] & [Env Atmosphere] idempotently");

            // Export .plexusglow.json pack, mutate compositor, import back and verify restore!
            const char *tmp = std::getenv("TEMP");
            std::string packPath = std::string(tmp ? tmp : ".") + "\\plexus_glow_test_pack.plexusglow.json";
            obs_data_t *liveS = obs_source_get_settings(comp);
            obs_data_set_string(liveS, "studio_pack_path", packPath.c_str());
            obs_data_set_int(liveS, "studio_pack_cmd", 1); // export
            obs_source_update(comp, liveS);
            os_sleep_ms(40);
            const int exportedTint = static_cast<int>(obs_data_get_int(liveS, "tint_color"));
            const double exportedExp = obs_data_get_double(liveS, "exposure_ev");

            obs_data_set_int(liveS, "tint_color", argb_to_abgr(0xFF00FF00));
            obs_data_set_double(liveS, "exposure_ev", 2.0);
            obs_source_update(comp, liveS);
            os_sleep_ms(40);

            obs_data_set_int(liveS, "studio_pack_cmd", 2); // import
            obs_source_update(comp, liveS);
            os_sleep_ms(40);
            const int restoredTint = static_cast<int>(obs_data_get_int(liveS, "tint_color"));
            const double restoredExp = obs_data_get_double(liveS, "exposure_ev");
            obs_data_release(liveS);
            std::remove(packPath.c_str());

            ok &= check(restoredTint == exportedTint && std::fabs(restoredExp - exportedExp) < 1e-3,
                        "Studio Pack (.plexusglow.json) export/import roundtrips look & settings");
        }

        // 5f) Plexus Director global proc_handler endpoint (plexus_glow_trigger)
        {
            proc_handler_t *ph = obs_get_proc_handler();
            auto call_trigger = [&](const char *target, const char *action) {
                calldata_t cd{};
                calldata_set_string(&cd, "target", target);
                calldata_set_string(&cd, "action", action);
                proc_handler_call(ph, "plexus_glow_trigger", &cd);
                bool res = calldata_bool(&cd, "success");
                calldata_free(&cd);
                return res;
            };
            ok &= check(call_trigger("SceneComp", "bypass_on"), "proc_handler bypass_on succeeded");
            ok &= check(call_trigger("SceneComp", "bypass_off"), "proc_handler bypass_off succeeded");
            ok &= check(call_trigger("SceneComp", "snapshot_a"), "proc_handler snapshot_a succeeded");
            ok &= check(call_trigger("SceneComp", "burst"), "proc_handler burst succeeded");
        }

        // 6) Atmosphere across all 11 modes + Clipped Source Box + Audio Beat Flare + Custom BMP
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

        for (int am = 0; am < 11; ++am) {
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
        // Remove all scene items (including [Env Light] / [Env Atmosphere] created by Studio Environments)
        {
            std::vector<obs_sceneitem_t *> rem;
            obs_scene_enum_items(
                scene,
                [](obs_scene_t *, obs_sceneitem_t *it, void *param) {
                    obs_sceneitem_addref(it);
                    static_cast<std::vector<obs_sceneitem_t *> *>(param)->push_back(it);
                    return true;
                },
                &rem);
            for (obs_sceneitem_t *it : rem) {
                obs_sceneitem_remove(it);
                obs_sceneitem_release(it);
            }
        }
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

    // 9) Pixel-correctness checks (SDR, then 10-bit SDR and HDR canvases)
    ok &= run_pixel_checks();
    ok &= run_canvas_check(ovi, VIDEO_FORMAT_P010, VIDEO_CS_709, "10-bit SDR canvas keeps exposure");
    ok &= run_canvas_check(ovi, VIDEO_FORMAT_P010, VIDEO_CS_2100_PQ, "HDR (PQ) canvas keeps exposure");

    ok &= check(g_shaderErrors == 0, "Zero HLSL shader compile errors across all 6 effects");
    obs_shutdown();
    ok &= check(g_doubleDestroys == 0, "Zero libobs Double destroy errors (including obs_shutdown)");
    return ok ? 0 : 1;
}
