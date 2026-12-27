#pragma once

#include "CompositorTypes.hpp"

namespace plexus::glow::comp {

// Applies one of 8 coordinated Studio Environments (1..8):
//   1 = Thunderstorm
//   2 = Campfire
//   3 = Underwater
//   4 = Haunted
//   5 = Outer Space
//   6 = Cyberpunk Alley
//   7 = Winter Cabin
//   8 = Concert Stage
// Updates the compositor look (synced into obs_data_t) and idempotently
// creates or reuses "<SceneName> [Env Light]" and "<SceneName> [Env Atmosphere]".
constexpr int kStudioEnvironmentCount = 8;
const char *studio_environment_name(int env_id);
bool apply_studio_environment(CompData *d, int env_id);

// Exports / imports a portable .plexusglow.json Studio Pack containing compositor
// look/profile/director settings, all 4 snapshots, and normalized scene lights + atmospheres.
bool export_studio_pack(CompData *d, const char *path);
bool import_studio_pack(CompData *d, const char *path);

} // namespace plexus::glow::comp
