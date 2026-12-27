#include "SourceControlsFilter.hpp"
#include "GlowCommon.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace {

using namespace plexus::glow;

constexpr const char *kSourceId = "plexus_glow_controls_filter";
constexpr const char *kMode = "treatment_mode"; // 0=Exclude, 1=Exclude+Tweaks, 2=Customize
constexpr const char *kAllowSpill = "allow_spill";
constexpr const char *kSpillAmount = "spill_amount";
constexpr const char *kSendScreen = "send_screen";
constexpr const char *kRecvScreen = "recv_screen";
constexpr const char *kRecvLight = "recv_light";
constexpr const char *kRecvRays = "recv_rays";
constexpr const char *kAdjColor = "adj_color";
constexpr const char *kExposureEv = "exposure_ev";
constexpr const char *kSaturation = "saturation";
constexpr const char *kTint = "tint_color";
constexpr const char *kAdjMatch = "adj_match";
constexpr const char *kMatchAmount = "match_amount";
constexpr const char *kAdjReactive = "adj_reactive";
constexpr const char *kReactiveAmount = "reactive_amount";

std::atomic<uint32_t> g_instance_count{0};

struct ControlsData {
    obs_source_t *source = nullptr;
};

void *ctrl_create(obs_data_t *, obs_source_t *source)
{
    g_instance_count.fetch_add(1, std::memory_order_relaxed);
    return new ControlsData{source};
}

void ctrl_destroy(void *data)
{
    g_instance_count.fetch_sub(1, std::memory_order_relaxed);
    delete static_cast<ControlsData *>(data);
}

void ctrl_defaults(obs_data_t *s)
{
    obs_data_set_default_int(s, kMode, 0);
    obs_data_set_default_bool(s, kAllowSpill, false);
    obs_data_set_default_double(s, kSpillAmount, 0.5);
    obs_data_set_default_double(s, kSendScreen, 1.0);
    obs_data_set_default_double(s, kRecvScreen, 1.0);
    obs_data_set_default_double(s, kRecvLight, 1.0);
    obs_data_set_default_double(s, kRecvRays, 1.0);
    obs_data_set_default_bool(s, kAdjColor, false);
    obs_data_set_default_double(s, kExposureEv, 0.0);
    obs_data_set_default_double(s, kSaturation, 0.0);
    obs_data_set_default_int(s, kTint, argb_to_obs_abgr(0xFFFFFFFF));
    obs_data_set_default_bool(s, kAdjMatch, false);
    obs_data_set_default_double(s, kMatchAmount, 0.5);
    obs_data_set_default_bool(s, kAdjReactive, false);
    obs_data_set_default_double(s, kReactiveAmount, 1.0);
}

bool ctrl_mode_changed(obs_properties_t *p, obs_property_t *, obs_data_t *s)
{
    const int mode = static_cast<int>(obs_data_get_int(s, kMode));
    const bool excl = (mode == 0);
    const bool excl_tweaks = (mode == 1);
    const bool custom = (mode == 2);

    auto show = [&](const char *k, bool vis) {
        if (obs_property_t *pr = obs_properties_get(p, k))
            obs_property_set_visible(pr, vis);
    };

    show(kAllowSpill, excl);
    show(kSpillAmount, excl && obs_data_get_bool(s, kAllowSpill));
    show("grp_participation", custom);
    show("grp_tweaks", excl_tweaks || custom);

    const bool c_on = obs_data_get_bool(s, kAdjColor);
    show(kExposureEv, c_on);
    show(kSaturation, c_on);
    show(kTint, c_on);
    show(kMatchAmount, obs_data_get_bool(s, kAdjMatch));
    show(kReactiveAmount, obs_data_get_bool(s, kAdjReactive));
    return true;
}

obs_properties_t *ctrl_properties(void *data)
{
    obs_properties_t *p = obs_properties_create();
    obs_property_t *mode = obs_properties_add_list(p, kMode, "Mode",
                                                   OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(mode, "Exclude from Scene Glow (HUD / Chat / Alerts)", 0);
    obs_property_list_add_int(mode, "Exclude + Color / Reactive Tweaks", 1);
    obs_property_list_add_int(mode, "Customize Participation", 2);
    obs_property_set_modified_callback(mode, ctrl_mode_changed);

    obs_property_t *spill = obs_properties_add_bool(p, kAllowSpill, "Allow Glow Spill");
    obs_property_set_modified_callback(spill, ctrl_mode_changed);
    obs_properties_add_float_slider(p, kSpillAmount, "Glow Spill Amount", 0.0, 1.0, 0.01);

    obs_properties_t *part = obs_properties_create();
    obs_properties_add_float_slider(part, kSendScreen, "Send to Screen Effects", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(part, kRecvScreen, "Receive Screen Effects", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(part, kRecvLight, "Receive Scene Light", 0.0, 1.0, 0.01);
    obs_properties_add_float_slider(part, kRecvRays, "Receive God Rays", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_participation", "Participation", OBS_GROUP_NORMAL, part);

    obs_properties_t *tw = obs_properties_create();
    obs_property_t *ac = obs_properties_add_bool(tw, kAdjColor, "Adjust Source Color");
    obs_property_set_modified_callback(ac, ctrl_mode_changed);
    obs_property_t *ev = obs_properties_add_float_slider(tw, kExposureEv, "Exposure", -3.0, 3.0, 0.05);
    obs_property_float_set_suffix(ev, " EV");
    obs_properties_add_float_slider(tw, kSaturation, "Saturation", -1.0, 1.0, 0.01);
    obs_properties_add_color(tw, kTint, "Tint");
    obs_property_t *am = obs_properties_add_bool(tw, kAdjMatch, "Custom Color Match");
    obs_property_set_modified_callback(am, ctrl_mode_changed);
    obs_properties_add_float_slider(tw, kMatchAmount, "Color Match Amount", 0.0, 1.0, 0.01);
    obs_property_t *ar = obs_properties_add_bool(tw, kAdjReactive, "Custom Reactive Light");
    obs_property_set_modified_callback(ar, ctrl_mode_changed);
    obs_properties_add_float_slider(tw, kReactiveAmount, "Reactive Light Amount", 0.0, 1.0, 0.01);
    obs_properties_add_group(p, "grp_tweaks", "Source Tweaks", OBS_GROUP_NORMAL, tw);

    obs_data_t *s = data ? obs_source_get_settings(static_cast<ControlsData *>(data)->source)
                         : obs_data_create();
    if (!data)
        ctrl_defaults(s);
    ctrl_mode_changed(p, nullptr, s);
    obs_data_release(s);
    return p;
}

void ctrl_render(void *data, gs_effect_t *)
{
    obs_source_skip_video_filter(static_cast<ControlsData *>(data)->source);
}

struct ReadCtx {
    SourcePolicy policy{};
};

void read_filter_cb(obs_source_t *, obs_source_t *filter, void *param)
{
    if (!obs_source_enabled(filter))
        return;
    const char *id = obs_source_get_unversioned_id(filter);
    if (!id || std::strcmp(id, kSourceId) != 0)
        return;
    auto *ctx = static_cast<ReadCtx *>(param);
    obs_data_t *s = obs_source_get_settings(filter);
    const int mode = static_cast<int>(obs_data_get_int(s, kMode));

    if (mode == 0 || mode == 1) {
        const float spill = (mode == 0 && obs_data_get_bool(s, kAllowSpill))
                                ? static_cast<float>(std::clamp(obs_data_get_double(s, kSpillAmount), 0.0, 1.0))
                                : 0.0f;
        ctx->policy.receive_spill = (ctx->policy.receive_spill < 0.0f)
                                        ? spill
                                        : std::min(ctx->policy.receive_spill, spill);
        ctx->policy.produce_screen = 0.0f;
        ctx->policy.receive_screen = 0.0f;
        ctx->policy.receive_light = 0.0f;
        ctx->policy.receive_rays = 0.0f;
    } else {
        ctx->policy.produce_screen = std::min(
            ctx->policy.produce_screen,
            static_cast<float>(std::clamp(obs_data_get_double(s, kSendScreen), 0.0, 1.0)));
        ctx->policy.receive_screen = std::min(
            ctx->policy.receive_screen,
            static_cast<float>(std::clamp(obs_data_get_double(s, kRecvScreen), 0.0, 1.0)));
        ctx->policy.receive_light = std::min(
            ctx->policy.receive_light,
            static_cast<float>(std::clamp(obs_data_get_double(s, kRecvLight), 0.0, 1.0)));
        ctx->policy.receive_rays = std::min(
            ctx->policy.receive_rays,
            static_cast<float>(std::clamp(obs_data_get_double(s, kRecvRays), 0.0, 1.0)));
    }

    if (mode == 1 || mode == 2) {
        if (obs_data_get_bool(s, kAdjColor)) {
            ctx->policy.exposure_gain = std::exp2(static_cast<float>(
                std::clamp(obs_data_get_double(s, kExposureEv), -3.0, 3.0)));
            ctx->policy.saturation_gain = static_cast<float>(
                std::clamp(1.0 + obs_data_get_double(s, kSaturation), 0.0, 2.0));
            obs_abgr_to_vec3(static_cast<uint32_t>(obs_data_get_int(s, kTint)), ctx->policy.tint);
        }
        if (obs_data_get_bool(s, kAdjMatch)) {
            ctx->policy.color_match_override = static_cast<float>(
                std::clamp(obs_data_get_double(s, kMatchAmount), 0.0, 1.0));
        }
        if (obs_data_get_bool(s, kAdjReactive)) {
            ctx->policy.reactive_override = static_cast<float>(
                std::clamp(obs_data_get_double(s, kReactiveAmount), 0.0, 1.0));
        }
    }
    obs_data_release(s);
}

} // namespace

namespace plexus::glow {

bool any_controls_instances()
{
    return g_instance_count.load(std::memory_order_relaxed) > 0;
}

SourcePolicy query_source_policy(obs_source_t *source)
{
    if (!source || !any_controls_instances())
        return SourcePolicy{};
    ReadCtx ctx;
    obs_source_enum_filters(source, read_filter_cb, &ctx);
    return ctx.policy;
}

SourcePolicy compose_policy(const SourcePolicy &parent, const SourcePolicy &child)
{
    SourcePolicy out = child;
    if (parent.protection() != SourceProtection::None) {
        out.receive_spill = parent.receive_spill;
        out.produce_screen = 0.0f;
        out.receive_screen = 0.0f;
        out.receive_light = 0.0f;
        out.receive_rays = 0.0f;
    } else if (child.protection() == SourceProtection::None) {
        out.produce_screen = std::min(out.produce_screen, parent.produce_screen);
        out.receive_screen = std::min(out.receive_screen, parent.receive_screen);
        out.receive_light = std::min(out.receive_light, parent.receive_light);
        out.receive_rays = std::min(out.receive_rays, parent.receive_rays);
    }
    if (out.color_match_override < 0.0f)
        out.color_match_override = parent.color_match_override;
    if (out.reactive_override < 0.0f)
        out.reactive_override = parent.reactive_override;
    return out;
}

} // namespace plexus::glow

void register_plexus_glow_controls_filter()
{
    static obs_source_info info{};
    info.id = kSourceId;
    info.type = OBS_SOURCE_TYPE_FILTER;
    info.output_flags = OBS_SOURCE_VIDEO;
    info.get_name = [](void *) { return obs_module_text("Controls.Name"); };
    info.create = ctrl_create;
    info.destroy = ctrl_destroy;
    info.get_defaults = ctrl_defaults;
    info.get_properties = ctrl_properties;
    info.video_render = ctrl_render;
    obs_register_source(&info);
}
