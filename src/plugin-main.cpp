#include "AtmosphereSource.hpp"
#include "GlowCompositorFilter.hpp"
#include "SceneLightSource.hpp"
#include "SourceControlsFilter.hpp"

#include <obs-module.h>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-plexus-glow", "en-US")

EXPORT const char *obs_module_name(void)
{
    return "OBS Plexus Glow";
}

EXPORT const char *obs_module_description(void)
{
    return "HDR-ready OBS Studio 33+ scene compositing, reactive spatial ambilight, 5-style rim lighting, 7 studio light & gobo modes (Spotlight, Wash, Directional, procedural GPU Foliage Canopy, Window Blinds, Cyber Grid, Water Caustics), volumetric god rays, and 3D depth-participating atmosphere particles.";
}

EXPORT const char *obs_module_author(void)
{
    return "Marek (Plexus Forge)";
}

bool obs_module_load(void)
{
    register_plexus_glow_controls_filter();
    register_plexus_glow_light_source();
    register_plexus_glow_atmosphere_source();
    register_plexus_glow_compositor_filter();
    blog(LOG_INFO, "[obs-plexus-glow] Loaded Plexus Glow v1.0.0 (4 entries)");
    return true;
}

void obs_module_unload(void)
{
    plexus::glow::shutdown_canopy_gpu();
}
