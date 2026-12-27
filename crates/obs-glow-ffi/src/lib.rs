//! Thin extern "C" staticlib bridge exposing `glow-core` to C++17 libobs.

#![allow(clippy::missing_safety_doc)]

use std::ffi::{c_char, CStr};

use glow_core::audio::{AudioAnalyzer, AudioBands};
use glow_core::canopy::{
    canopy_preset, canopy_shuffle_seed, generate_canopy, CanopyMesh, CanopyParams,
};
use glow_core::color::{
    build_tone_uniforms, compute_reactive_timing, kelvin_to_srgb, oklab_lerp_rgba, ReactiveParams,
    ReactiveTiming, ToneInput, ToneUniforms,
};
use glow_core::lighting::{
    build_rim_uniforms, build_spotlight_uniforms, lightning_strike, plan_kawase, KawasePlan,
    LightningStrike, RimInput, RimUniforms, SpotlightInput, SpotlightUniforms,
};
use glow_core::particles::{ParticleSettings, ParticleSystem, ParticleVertex, SplashVertex};
use glow_core::presets::{
    atmosphere_mode, compositor_preset, light_preset, AtmosphereModeOut, CompositorPresetOut,
    LightPresetOut,
};

#[no_mangle]
pub unsafe extern "C" fn glow_build_tone_uniforms(input: *const ToneInput, out: *mut ToneUniforms) {
    if input.is_null() || out.is_null() {
        return;
    }
    *out = build_tone_uniforms(&*input);
}

#[no_mangle]
pub unsafe extern "C" fn glow_lightning_strike(
    time_sec: f64,
    speed: f32,
    phase: f32,
    out: *mut LightningStrike,
) {
    if !out.is_null() {
        *out = lightning_strike(time_sec, speed, phase);
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_oklab_lerp_rgba(a: *const f32, b: *const f32, t: f32, out: *mut f32) {
    if a.is_null() || b.is_null() || out.is_null() {
        return;
    }
    let sa = std::slice::from_raw_parts(a, 4);
    let sb = std::slice::from_raw_parts(b, 4);
    let res = oklab_lerp_rgba(
        [sa[0], sa[1], sa[2], sa[3]],
        [sb[0], sb[1], sb[2], sb[3]],
        t,
    );
    std::ptr::copy_nonoverlapping(res.as_ptr(), out, 4);
}

#[no_mangle]
pub unsafe extern "C" fn glow_kelvin_to_srgb(kelvin: f32, tint_gm: f32, out_rgb: *mut f32) {
    if out_rgb.is_null() {
        return;
    }
    let res = kelvin_to_srgb(kelvin, tint_gm);
    std::ptr::copy_nonoverlapping(res.as_ptr(), out_rgb, 3);
}

#[no_mangle]
pub extern "C" fn glow_audio_create(sample_rate: f32) -> *mut AudioAnalyzer {
    Box::into_raw(Box::new(AudioAnalyzer::new(sample_rate)))
}

#[no_mangle]
pub unsafe extern "C" fn glow_audio_destroy(a: *mut AudioAnalyzer) {
    if !a.is_null() {
        drop(Box::from_raw(a));
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_audio_process_f32(
    a: *mut AudioAnalyzer,
    samples: *const f32,
    count: usize,
    sample_rate: f32,
) {
    if a.is_null() || samples.is_null() || count == 0 {
        return;
    }
    let slice = std::slice::from_raw_parts(samples, count);
    (*a).process_f32(slice, sample_rate);
}

#[no_mangle]
pub unsafe extern "C" fn glow_audio_silence(a: *mut AudioAnalyzer) {
    if !a.is_null() {
        (*a).silence();
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_audio_read_bands(a: *const AudioAnalyzer, out: *mut AudioBands) {
    if a.is_null() || out.is_null() {
        return;
    }
    *out = (*a).bands();
}

#[no_mangle]
pub unsafe extern "C" fn glow_compute_reactive_timing(
    params: *const ReactiveParams,
    out: *mut ReactiveTiming,
) {
    if params.is_null() || out.is_null() {
        return;
    }
    *out = compute_reactive_timing(&*params);
}

#[no_mangle]
pub unsafe extern "C" fn glow_build_spotlight_uniforms(
    input: *const SpotlightInput,
    out: *mut SpotlightUniforms,
) {
    if input.is_null() || out.is_null() {
        return;
    }
    *out = build_spotlight_uniforms(&*input);
}

#[no_mangle]
pub unsafe extern "C" fn glow_build_rim_uniforms(input: *const RimInput, out: *mut RimUniforms) {
    if input.is_null() || out.is_null() {
        return;
    }
    *out = build_rim_uniforms(&*input);
}

#[no_mangle]
pub unsafe extern "C" fn glow_plan_kawase(
    base_w: u32,
    base_h: u32,
    spread_radius: f32,
    out: *mut KawasePlan,
) {
    if out.is_null() {
        return;
    }
    *out = plan_kawase(base_w, base_h, spread_radius);
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_preset(
    preset_id: i32,
    out: *mut CanopyParams,
    softness_out: *mut f32,
    depth_out: *mut f32,
    scale_out: *mut f32,
    rotation_out: *mut f32,
) {
    let (p, soft, dep, sc, rot) = canopy_preset(preset_id);
    if !out.is_null() {
        *out = p;
    }
    if !softness_out.is_null() {
        *softness_out = soft;
    }
    if !depth_out.is_null() {
        *depth_out = dep;
    }
    if !scale_out.is_null() {
        *scale_out = sc;
    }
    if !rotation_out.is_null() {
        *rotation_out = rot;
    }
}

#[no_mangle]
pub extern "C" fn glow_canopy_shuffle_seed(seed: u32) -> u32 {
    canopy_shuffle_seed(seed)
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_generate(params: *const CanopyParams) -> *mut CanopyMesh {
    if params.is_null() {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(generate_canopy(&*params)))
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_vertex_count(mesh: *const CanopyMesh) -> usize {
    if mesh.is_null() {
        0
    } else {
        (*mesh).points.len()
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_index_count(mesh: *const CanopyMesh) -> usize {
    if mesh.is_null() {
        0
    } else {
        (*mesh).indices.len()
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_points_ptr(mesh: *const CanopyMesh) -> *const f32 {
    if mesh.is_null() || (*mesh).points.is_empty() {
        std::ptr::null()
    } else {
        (*mesh).points.as_ptr() as *const f32
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_shape_ptr(mesh: *const CanopyMesh) -> *const f32 {
    if mesh.is_null() || (*mesh).shape.is_empty() {
        std::ptr::null()
    } else {
        (*mesh).shape.as_ptr() as *const f32
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_motion_ptr(mesh: *const CanopyMesh) -> *const f32 {
    if mesh.is_null() || (*mesh).motion.is_empty() {
        std::ptr::null()
    } else {
        (*mesh).motion.as_ptr() as *const f32
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_indices_ptr(mesh: *const CanopyMesh) -> *const u32 {
    if mesh.is_null() || (*mesh).indices.is_empty() {
        std::ptr::null()
    } else {
        (*mesh).indices.as_ptr()
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_canopy_free(mesh: *mut CanopyMesh) {
    if !mesh.is_null() {
        drop(Box::from_raw(mesh));
    }
}

#[no_mangle]
pub extern "C" fn glow_particles_create(seed: u32) -> *mut ParticleSystem {
    Box::into_raw(Box::new(ParticleSystem::new(seed)))
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_destroy(sys: *mut ParticleSystem) {
    if !sys.is_null() {
        drop(Box::from_raw(sys));
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_trigger_burst(sys: *mut ParticleSystem) {
    if !sys.is_null() {
        (*sys).trigger_burst();
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_reset(
    sys: *mut ParticleSystem,
    s: *const ParticleSettings,
) {
    if sys.is_null() || s.is_null() {
        return;
    }
    (*sys).reset(&*s);
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_step(
    sys: *mut ParticleSystem,
    s: *const ParticleSettings,
    dt_sec: f32,
    subject_grid_80x45: *const f32,
    has_subject_grid: bool,
) {
    if sys.is_null() || s.is_null() {
        return;
    }
    let grid = if has_subject_grid && !subject_grid_80x45.is_null() {
        Some(std::slice::from_raw_parts(
            subject_grid_80x45,
            glow_core::particles::SUBJECT_GRID_W * glow_core::particles::SUBJECT_GRID_H,
        ))
    } else {
        None
    };
    (*sys).step(&*s, dt_sec, grid);
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_active_count(sys: *const ParticleSystem) -> usize {
    if sys.is_null() {
        0
    } else {
        (*sys).active_count()
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_splash_count(sys: *const ParticleSystem) -> usize {
    if sys.is_null() {
        0
    } else {
        (*sys).splash_count()
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_export_quads(
    sys: *const ParticleSystem,
    s: *const ParticleSettings,
    out_verts: *mut ParticleVertex,
    max_verts: usize,
) -> usize {
    if sys.is_null() || s.is_null() || out_verts.is_null() || max_verts < 4 {
        return 0;
    }
    let slice = std::slice::from_raw_parts_mut(out_verts, max_verts);
    (*sys).export_quads(slice, &*s)
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_export_splashes(
    sys: *const ParticleSystem,
    out_verts: *mut SplashVertex,
    max_verts: usize,
) -> usize {
    if sys.is_null() || out_verts.is_null() || max_verts < 4 {
        return 0;
    }
    let slice = std::slice::from_raw_parts_mut(out_verts, max_verts);
    (*sys).export_splashes(slice)
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_save_link(
    sys: *const ParticleSystem,
    link_name: *const c_char,
) {
    if sys.is_null() || link_name.is_null() {
        return;
    }
    if let Ok(name) = CStr::from_ptr(link_name).to_str() {
        (*sys).save_link(name);
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_particles_load_link(
    sys: *mut ParticleSystem,
    link_name: *const c_char,
) -> bool {
    if sys.is_null() || link_name.is_null() {
        return false;
    }
    if let Ok(name) = CStr::from_ptr(link_name).to_str() {
        (*sys).load_link(name)
    } else {
        false
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_apply_compositor_preset(
    preset_id: i32,
    out: *mut CompositorPresetOut,
) -> bool {
    if out.is_null() {
        return false;
    }
    if let Some(p) = compositor_preset(preset_id) {
        *out = p;
        true
    } else {
        false
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_apply_light_preset(preset_id: i32, out: *mut LightPresetOut) -> bool {
    if out.is_null() {
        return false;
    }
    if let Some(p) = light_preset(preset_id) {
        *out = p;
        true
    } else {
        false
    }
}

#[no_mangle]
pub unsafe extern "C" fn glow_apply_atmosphere_mode(
    mode_id: i32,
    out: *mut AtmosphereModeOut,
) -> bool {
    if out.is_null() {
        return false;
    }
    if let Some(p) = atmosphere_mode(mode_id) {
        *out = p;
        true
    } else {
        false
    }
}
