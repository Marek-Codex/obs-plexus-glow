#pragma once

#include <obs-module.h>
#include <graphics/vec3.h>

namespace plexus::glow {

enum class SourceProtection {
    None = 0,
    Protected = 1,
    Spill = 2,
};

struct SourcePolicy {
    // receive_spill: -1 = normal participating, 0 = fully excluded, >0 = excluded w/ glow spill.
    float receive_spill = -1.0f;
    float produce_screen = 1.0f;
    float receive_screen = 1.0f;
    float receive_light = 1.0f;
    float receive_rays = 1.0f;

    float exposure_gain = 1.0f;
    float saturation_gain = 1.0f;
    vec3 tint = {1.0f, 1.0f, 1.0f};
    float color_match_override = -1.0f;
    float reactive_override = -1.0f;

    SourceProtection protection() const
    {
        if (receive_spill < 0.0f)
            return SourceProtection::None;
        return receive_spill == 0.0f ? SourceProtection::Protected : SourceProtection::Spill;
    }

    bool has_color_tweaks() const
    {
        return exposure_gain != 1.0f || saturation_gain != 1.0f ||
               tint.x != 1.0f || tint.y != 1.0f || tint.z != 1.0f;
    }
};

SourcePolicy query_source_policy(obs_source_t *source);
SourcePolicy compose_policy(const SourcePolicy &parent, const SourcePolicy &child);
bool any_controls_instances();

} // namespace plexus::glow

void register_plexus_glow_controls_filter();
