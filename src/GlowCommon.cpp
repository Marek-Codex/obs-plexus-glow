#include "GlowCommon.hpp"

#include <util/bmem.h>
#include <util/platform.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace plexus::glow {
namespace {

thread_local std::unordered_set<obs_source_t *> g_active_render_set;
thread_local bool g_compositor_capturing_base = false;

struct TreeSearchCtx {
    obs_source_t *needle = nullptr;
    bool found = false;
};

void tree_search_cb(obs_source_t *, obs_source_t *child, void *param)
{
    auto *ctx = static_cast<TreeSearchCtx *>(param);
    if (ctx->found || !child)
        return;
    if (child == ctx->needle) {
        ctx->found = true;
    }
}

bool add_video_cb(void *data, obs_source_t *source)
{
    auto *list = static_cast<obs_property_t *>(data);
    if (!source || (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO) == 0)
        return true;
    const char *id = obs_source_get_unversioned_id(source);
    if (id && (std::strcmp(id, "plexus_glow_light_source") == 0 ||
               std::strcmp(id, "plexus_glow_atmosphere_source") == 0))
        return true;
    const char *name = obs_source_get_name(source);
    if (name && *name)
        obs_property_list_add_string(list, name, name);
    return true;
}

bool add_audio_cb(void *data, obs_source_t *source)
{
    auto *list = static_cast<obs_property_t *>(data);
    if (!source || (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO) == 0)
        return true;
    const char *name = obs_source_get_name(source);
    if (name && *name)
        obs_property_list_add_string(list, name, name);
    return true;
}

void zero_audio_blocks(AudioMeterState *m)
{
    m->block_rms.store(0.0f, std::memory_order_relaxed);
    m->block_peak.store(0.0f, std::memory_order_relaxed);
    m->block_bass.store(0.0f, std::memory_order_relaxed);
    m->block_mid.store(0.0f, std::memory_order_relaxed);
    m->block_treble.store(0.0f, std::memory_order_relaxed);
    m->block_beat.store(0.0f, std::memory_order_relaxed);
}

void audio_capture_cb(void *param, obs_source_t *, const struct audio_data *audio, bool muted)
{
    auto *m = static_cast<AudioMeterState *>(param);
    if (!m)
        return;
    m->last_callback_ns.store(os_gettime_ns(), std::memory_order_relaxed);
    if (muted || !audio || audio->frames == 0 || !audio->data[0]) {
        zero_audio_blocks(m);
        std::lock_guard<std::mutex> lk(m->dsp_mutex);
        if (m->analyzer)
            glow_audio_silence(m->analyzer);
        return;
    }
    const auto *samples = reinterpret_cast<const float *>(audio->data[0]);
    const uint32_t n = audio->frames;
    float sr = 48000.0f;
    struct obs_audio_info oai{};
    if (obs_get_audio_info(&oai) && oai.samples_per_sec >= 8000)
        sr = static_cast<float>(oai.samples_per_sec);

    GlowAudioBands b{};
    {
        std::lock_guard<std::mutex> lk(m->dsp_mutex);
        if (!m->analyzer)
            m->analyzer = glow_audio_create(sr);
        if (m->analyzer) {
            glow_audio_process_f32(m->analyzer, samples, n, sr);
            glow_audio_read_bands(m->analyzer, &b);
        }
    }
    m->block_rms.store(b.rms, std::memory_order_relaxed);
    m->block_peak.store(b.peak, std::memory_order_relaxed);
    m->block_bass.store(b.bass, std::memory_order_relaxed);
    m->block_mid.store(b.mid, std::memory_order_relaxed);
    m->block_treble.store(b.treble, std::memory_order_relaxed);
    m->block_beat.store(b.beat, std::memory_order_relaxed);
}

} // namespace

enum gs_color_format pick_target_format(enum gs_color_space cs)
{
    return (cs == GS_CS_709_EXTENDED || cs == GS_CS_709_SCRGB || cs == GS_CS_SRGB_16F)
               ? GS_RGBA16F
               : GS_RGBA;
}

bool is_srgb_space(enum gs_color_space cs)
{
    return cs == GS_CS_SRGB;
}

gs_texrender_t *ensure_target(gs_texrender_t *&slot, enum gs_color_format fmt)
{
    if (slot && gs_texrender_get_format(slot) != fmt) {
        gs_texrender_destroy(slot);
        slot = nullptr;
    }
    if (!slot)
        slot = gs_texrender_create(fmt, GS_ZS_NONE);
    return slot;
}

void destroy_target(gs_texrender_t *&slot)
{
    if (slot) {
        gs_texrender_destroy(slot);
        slot = nullptr;
    }
}

gs_effect_t *load_effect_checked(const char *rel_path)
{
    char *path = obs_module_file(rel_path);
    if (!path) {
        blog(LOG_ERROR, "[obs-plexus-glow] missing shader file: %s", rel_path);
        return nullptr;
    }
    char *err = nullptr;
    gs_effect_t *fx = gs_effect_create_from_file(path, &err);
    if (!fx) {
        blog(LOG_ERROR, "[obs-plexus-glow] shader compile failed '%s': %s", path,
             err ? err : "unknown error");
    }
    bfree(err);
    bfree(path);
    return fx;
}

bool capture_filter_input(obs_source_t *filter_src, gs_texrender_t *&input_slot,
                          uint32_t w, uint32_t h, enum gs_color_format fmt,
                          enum gs_color_space space)
{
    if (!filter_src || w == 0 || h == 0)
        return false;
    if (!obs_source_process_filter_begin_with_color_space(filter_src, fmt, space, OBS_ALLOW_DIRECT_RENDERING))
        return false;
    gs_texrender_t *dst = ensure_target(input_slot, fmt);
    if (!dst) {
        obs_source_skip_video_filter(filter_src);
        return false;
    }
    gs_texrender_reset(dst);
    if (!gs_texrender_begin_with_color_space(dst, w, h, space)) {
        obs_source_skip_video_filter(filter_src);
        return false;
    }
    const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
    gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
    gs_blend_state_push();
    gs_enable_blending(true);
    gs_blend_op(GS_BLEND_OP_ADD);
    gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
    gs_ortho(0.0f, static_cast<float>(w), 0.0f, static_cast<float>(h), -100.0f, 100.0f);
    obs_source_process_filter_tech_end(filter_src, obs_get_base_effect(OBS_EFFECT_DEFAULT),
                                       w, h, "Draw");
    gs_blend_state_pop();
    gs_texrender_end(dst);
    return true;
}

bool source_tree_contains(obs_source_t *root, obs_source_t *needle)
{
    if (!root || !needle)
        return false;
    if (root == needle)
        return true;
    TreeSearchCtx ctx{needle, false};
    obs_source_enum_active_tree(root, tree_search_cb, &ctx);
    return ctx.found;
}

obs_source_t *resolve_source_by_name_or_uuid(const std::string &name,
                                             const std::string &uuid,
                                             std::string *out_uuid,
                                             std::string *out_name)
{
    obs_source_t *src = nullptr;
    if (!uuid.empty()) {
        src = obs_get_source_by_uuid(uuid.c_str());
        if (src && obs_source_removed(src)) {
            obs_source_release(src);
            src = nullptr;
        }
    }
    if (!src && !name.empty()) {
        src = obs_get_source_by_name(name.c_str());
        if (src && obs_source_removed(src)) {
            obs_source_release(src);
            src = nullptr;
        }
    }
    if (src) {
        if (out_uuid) {
            const char *u = obs_source_get_uuid(src);
            *out_uuid = u ? u : "";
        }
        if (out_name) {
            const char *n = obs_source_get_name(src);
            *out_name = n ? n : "";
        }
    }
    return src;
}

bool render_external_source_safe(obs_source_t *self_source, const std::string &name,
                                 const std::string &uuid,
                                 gs_texrender_t *&slot, uint32_t out_w, uint32_t out_h,
                                 enum gs_color_format fmt, enum gs_color_space space,
                                 gs_texture_t **out_tex,
                                 std::string *out_resolved_uuid,
                                 std::string *out_resolved_name)
{
    if (out_tex)
        *out_tex = nullptr;
    if ((name.empty() && uuid.empty()) || out_w == 0 || out_h == 0)
        return false;

    obs_source_t *ext = resolve_source_by_name_or_uuid(name, uuid, out_resolved_uuid,
                                                       out_resolved_name);
    if (!ext)
        return false;

    obs_source_t *parent = self_source ? obs_filter_get_parent(self_source) : nullptr;
    bool safe = true;
    if (ext == self_source || (parent && ext == parent) ||
        obs_source_removed(ext) ||
        active_render_contains(ext) ||
        source_tree_contains(ext, self_source) ||
        (parent && source_tree_contains(ext, parent))) {
        safe = false;
    }

    const uint32_t sw = obs_source_get_width(ext);
    const uint32_t sh = obs_source_get_height(ext);
    if (!safe || sw == 0 || sh == 0) {
        obs_source_release(ext);
        return false;
    }

    gs_texrender_t *dst = ensure_target(slot, fmt);
    if (!dst) {
        obs_source_release(ext);
        return false;
    }

    bool ok = false;
    gs_texrender_reset(dst);
    if (gs_texrender_begin_with_color_space(dst, out_w, out_h, space)) {
        ActiveRenderGuard guard(ext);
        const vec4 zero = {0.0f, 0.0f, 0.0f, 0.0f};
        gs_clear(GS_CLEAR_COLOR, &zero, 0.0f, 0);
        gs_blend_state_push();
        gs_enable_blending(true);
        gs_blend_op(GS_BLEND_OP_ADD);
        gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
        gs_ortho(0.0f, static_cast<float>(sw), 0.0f, static_cast<float>(sh), -100.0f, 100.0f);
        obs_source_video_render(ext);
        gs_blend_state_pop();
        gs_texrender_end(dst);
        ok = true;
    }
    obs_source_release(ext);
    if (!ok)
        return false;

    gs_texture_t *tex = gs_texrender_get_texture(dst);
    if (!tex)
        return false;
    if (out_tex)
        *out_tex = tex;
    return true;
}

void add_video_source_entries(obs_property_t *list, bool include_blank, const char *blank_label)
{
    if (include_blank)
        obs_property_list_add_string(list, blank_label ? blank_label : "Off", "");
    obs_enum_sources(add_video_cb, list);
}

void add_audio_source_entries(obs_property_t *list, bool include_blank, const char *blank_label)
{
    if (include_blank)
        obs_property_list_add_string(list, blank_label ? blank_label : "Off", "");
    obs_enum_sources(add_audio_cb, list);
}

uint32_t argb_to_obs_abgr(uint32_t argb)
{
    const uint32_t a = (argb >> 24) & 0xFFu;
    const uint32_t r = (argb >> 16) & 0xFFu;
    const uint32_t g = (argb >> 8) & 0xFFu;
    const uint32_t b = argb & 0xFFu;
    return (a << 24) | (b << 16) | (g << 8) | r;
}

void obs_abgr_to_rgb_floats(uint32_t abgr, float out_rgb[3])
{
    out_rgb[0] = static_cast<float>(abgr & 0xFFu) / 255.0f;
    out_rgb[1] = static_cast<float>((abgr >> 8) & 0xFFu) / 255.0f;
    out_rgb[2] = static_cast<float>((abgr >> 16) & 0xFFu) / 255.0f;
}

void obs_abgr_to_vec3(uint32_t abgr, vec3 &out)
{
    vec3_set(&out,
             static_cast<float>(abgr & 0xFFu) / 255.0f,
             static_cast<float>((abgr >> 8) & 0xFFu) / 255.0f,
             static_cast<float>((abgr >> 16) & 0xFFu) / 255.0f);
}

vec4 obs_abgr_to_vec4_with_alpha(uint32_t abgr, float alpha_01)
{
    vec4 v{};
    v.x = static_cast<float>(abgr & 0xFFu) / 255.0f;
    v.y = static_cast<float>((abgr >> 8) & 0xFFu) / 255.0f;
    v.z = static_cast<float>((abgr >> 16) & 0xFFu) / 255.0f;
    v.w = std::clamp(alpha_01, 0.0f, 1.0f);
    return v;
}

bool active_render_contains(obs_source_t *src)
{
    return src && g_active_render_set.find(src) != g_active_render_set.end();
}

void active_render_insert(obs_source_t *src)
{
    if (src)
        g_active_render_set.insert(src);
}

void active_render_erase(obs_source_t *src)
{
    if (src)
        g_active_render_set.erase(src);
}

void set_compositor_capturing_base(bool active)
{
    g_compositor_capturing_base = active;
}

bool is_compositor_capturing_base()
{
    return g_compositor_capturing_base;
}

void AudioMeterState::update_attachment(const std::string &desired_name,
                                        const std::string &desired_uuid,
                                        std::string *out_resolved_uuid,
                                        std::string *out_resolved_name)
{
    // Periodically validate weak ref (handles delete+recreate under same name and renames!).
    if (attached && weak) {
        obs_source_t *cur = obs_weak_source_get_source(weak);
        const bool alive = cur && !obs_source_removed(cur);
        const bool same_target = alive && (
            (!desired_uuid.empty() && desired_uuid == attached_uuid) ||
            (desired_uuid.empty() && desired_name == attached_name));
        if (same_target && (!desired_name.empty() || !desired_uuid.empty())) {
            if (cur) {
                const char *n = obs_source_get_name(cur);
                if (n && *n)
                    attached_name = n;
                if (out_resolved_name)
                    *out_resolved_name = attached_name;
                if (out_resolved_uuid)
                    *out_resolved_uuid = attached_uuid;
                obs_source_release(cur);
            }
            return;
        }
        if (cur)
            obs_source_release(cur);
    }

    detach();
    if (desired_name.empty() && desired_uuid.empty())
        return;

    std::string res_uuid, res_name;
    obs_source_t *src = resolve_source_by_name_or_uuid(desired_name, desired_uuid,
                                                       &res_uuid, &res_name);
    if (!src)
        return;
    attached_uuid = res_uuid;
    attached_name = res_name;
    if (out_resolved_uuid)
        *out_resolved_uuid = res_uuid;
    if (out_resolved_name)
        *out_resolved_name = res_name;

    weak = obs_source_get_weak_source(src);
    last_callback_ns.store(os_gettime_ns(), std::memory_order_relaxed);
    obs_source_add_audio_capture_callback(src, audio_capture_cb, this);
    obs_source_release(src);
    attached = true;
}

void AudioMeterState::tick_smooth(float dt_sec)
{
    const float dt = std::clamp(dt_sec, 0.0f, 0.1f);
    // 120 ms silence timeout when audio callbacks stop arriving (source muted/stopped/disconnected).
    const uint64_t last_ns = last_callback_ns.load(std::memory_order_relaxed);
    const uint64_t now_ns = os_gettime_ns();
    if (attached && last_ns > 0 && (now_ns - last_ns) > 120000000ULL) {
        zero_audio_blocks(this);
        std::lock_guard<std::mutex> lk(dsp_mutex);
        if (analyzer)
            glow_audio_silence(analyzer);
    }

    auto smooth_pair = [&](std::atomic<float> &blk, std::atomic<float> &sm,
                           float tau_up, float tau_dn) {
        const float v = blk.load(std::memory_order_relaxed);
        const float c = sm.load(std::memory_order_relaxed);
        const float tau = (v > c) ? tau_up : tau_dn;
        const float a = 1.0f - std::exp(-dt / tau);
        sm.store(c + (v - c) * a, std::memory_order_relaxed);
    };

    smooth_pair(block_rms, smooth_rms, 0.035f, 0.18f);
    smooth_pair(block_peak, smooth_peak, 0.015f, 0.25f);
    smooth_pair(block_bass, smooth_bass, 0.025f, 0.16f);
    smooth_pair(block_mid, smooth_mid, 0.030f, 0.18f);
    smooth_pair(block_treble, smooth_treble, 0.020f, 0.14f);
    smooth_pair(block_beat, smooth_beat, 0.010f, 0.12f);
}

void AudioMeterState::detach()
{
    if (attached && weak) {
        obs_source_t *src = obs_weak_source_get_source(weak);
        if (src) {
            obs_source_remove_audio_capture_callback(src, audio_capture_cb, this);
            obs_source_release(src);
        }
    }
    if (weak) {
        obs_weak_source_release(weak);
        weak = nullptr;
    }
    attached = false;
    attached_name.clear();
    attached_uuid.clear();
    last_callback_ns.store(0, std::memory_order_relaxed);
    zero_audio_blocks(this);
    smooth_rms.store(0.0f, std::memory_order_relaxed);
    smooth_peak.store(0.0f, std::memory_order_relaxed);
    smooth_bass.store(0.0f, std::memory_order_relaxed);
    smooth_mid.store(0.0f, std::memory_order_relaxed);
    smooth_treble.store(0.0f, std::memory_order_relaxed);
    smooth_beat.store(0.0f, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(dsp_mutex);
    if (analyzer) {
        glow_audio_destroy(analyzer);
        analyzer = nullptr;
    }
}

bool sceneitem_visible_or_hiding(obs_sceneitem_t *item)
{
    if (!item)
        return false;
    if (obs_sceneitem_visible(item))
        return true;
    obs_source_t *hide = obs_sceneitem_get_transition(item, false);
    if (!hide)
        return false;
    obs_source_t *from = obs_transition_get_source(hide, OBS_TRANSITION_SOURCE_A);
    obs_source_t *active = obs_transition_get_active_source(hide);
    const bool hiding = from && from != active;
    obs_source_release(from);
    obs_source_release(active);
    return hiding;
}

std::string subject_setting_key_qualified(obs_scene_t *scene, obs_sceneitem_t *item,
                                          bool is_root_scene)
{
    if (!item)
        return {};
    if (is_root_scene || !scene)
        return "subject_" + std::to_string(obs_sceneitem_get_id(item));
    obs_source_t *ss = obs_scene_get_source(scene);
    const char *id_str = ss ? obs_source_get_uuid(ss) : nullptr;
    if (!id_str || !*id_str)
        id_str = ss ? obs_source_get_name(ss) : "grp";
    std::string tag = id_str ? id_str : "grp";
    for (char &c : tag) {
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_'))
            c = '_';
    }
    return "subject_grp_" + tag + "_" + std::to_string(obs_sceneitem_get_id(item));
}

bool is_glow_light_source(obs_source_t *src)
{
    if (!src)
        return false;
    const char *id = obs_source_get_unversioned_id(src);
    return id && std::strcmp(id, kSceneLightSourceId) == 0;
}

bool is_glow_atmosphere_source(obs_source_t *src)
{
    if (!src)
        return false;
    const char *id = obs_source_get_unversioned_id(src);
    return id && std::strcmp(id, kAtmosphereSourceId) == 0;
}

double glow_animation_seconds()
{
    static const uint64_t epoch = os_gettime_ns();
    return static_cast<double>(os_gettime_ns() - epoch) * 1e-9;
}

float half_to_float(uint16_t h)
{
    const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x03FFu;
    uint32_t bits = 0;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            uint32_t m = mant;
            int e = -14;
            while ((m & 0x0400u) == 0) {
                m <<= 1;
                --e;
            }
            m &= 0x03FFu;
            bits = sign | (static_cast<uint32_t>(e + 127) << 23) | (m << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 112u) << 23) | (mant << 13);
    }
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

} // namespace plexus::glow
