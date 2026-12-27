//! 3D spotlight cone, gobo, linked drop shadow, directional rim axes,
//! and Dual-Kawase HDR light-field pyramid planning.

use crate::color::srgb_decode_ch;

pub const LIGHT_SPOTLIGHT: i32 = 0;
pub const LIGHT_WASH: i32 = 1;
pub const LIGHT_DIRECTIONAL: i32 = 2;
pub const LIGHT_CANOPY: i32 = 3;
pub const LIGHT_BLINDS: i32 = 4;
pub const LIGHT_CYBER_GRID: i32 = 5;
pub const LIGHT_CAUSTICS: i32 = 6;
pub const LIGHT_CUSTOM_GOBO: i32 = 7;

pub const LIGHT_BEHAVIOR_NONE: i32 = 0;
pub const LIGHT_BEHAVIOR_CANDLE: i32 = 1;
pub const LIGHT_BEHAVIOR_FAULTY_NEON: i32 = 2;
pub const LIGHT_BEHAVIOR_LIGHTNING: i32 = 3;
pub const LIGHT_BEHAVIOR_POLICE: i32 = 4;
pub const LIGHT_BEHAVIOR_BREATHING: i32 = 5;
pub const LIGHT_BEHAVIOR_TELEVISION: i32 = 6;
pub const LIGHT_BEHAVIOR_LIGHTHOUSE: i32 = 7;
pub const LIGHT_BEHAVIOR_TRAFFIC: i32 = 8;
pub const LIGHT_BEHAVIOR_AQUARIUM: i32 = 9;

const DEG_TO_RAD: f32 = std::f32::consts::PI / 180.0;

#[inline]
pub fn subject_plane_scale(depth: f32) -> f32 {
    1.0 - 0.45 * depth.clamp(0.0, 1.0)
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct SpotlightInput {
    pub light_mode: i32,
    pub canvas_w: f32,
    pub canvas_h: f32,
    pub center_x_uv: f32,
    pub center_y_uv: f32,
    pub radius_norm: f32,
    pub direction_deg: f32,
    pub tilt_deg: f32,
    pub softness: f32,
    pub falloff: f32,
    pub brightness_ev: f32,
    pub darkness: f32,
    pub opacity: f32,
    pub surface_lighting: bool,
    pub wash_intensity: f32,
    pub wash_blend: i32,
    pub coverage_full: f32,
    pub light_color: [f32; 3],
    pub edge_color: [f32; 3],
    pub leaf_shadow_color: [f32; 3],
    pub leaf_tint: [f32; 3],
    pub subject_depth: f32,
    pub shadow_amount: f32,
    pub shadow_follow: bool,
    pub shadow_scale: f32,
    pub shadow_distance: f32,
    pub shadow_angle_deg: f32,
    pub shadow_softness: f32,
    pub gobo_scale: f32,
    pub gobo_amount: f32,
    pub slat_count: f32,
    pub slat_open: f32,
    pub slat_fan: f32,
    pub caustic_speed: f32,
    pub rays_amount: f32,
    pub rays_width: f32,
    pub rays_detail: f32,
    pub rays_speed: f32,
    pub rays_drift: f32,
    pub rays_opposing: f32,
    pub rays_fading: f32,
    pub behavior_mode: i32,
    pub behavior_speed: f32,
    pub behavior_amount: f32,
    pub behavior_phase: f32,
    pub time_sec: f64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct SpotlightUniforms {
    pub light_mode: i32,
    pub gobo_mode: i32,
    pub subject_plane_scale: f32,
    pub emitter_uv: [f32; 2],
    pub position_uv: [f32; 2],
    pub axis: [f32; 3],
    pub height: f32,
    pub light_travel: [f32; 2],
    pub size: f32,
    pub softness: f32,
    pub falloff: f32,
    pub brightness_ev: f32,
    pub darkness: f32,
    pub light_energy: f32,
    pub surface_opacity: f32,
    pub light_opacity: f32,
    pub wash_intensity: f32,
    pub wash_blend: i32,
    pub coverage_full: f32,
    pub light_color_lin: [f32; 3],
    pub edge_color_lin: [f32; 3],
    pub leaf_shadow_color_lin: [f32; 3],
    pub leaf_tint_lin: [f32; 3],
    pub shadow_amount: f32,
    pub shadow_follow: f32,
    pub shadow_scale: f32,
    pub shadow_offset: [f32; 2],
    pub shadow_softness: f32,
    pub shadow_blur_sigma: f32,
    pub gobo_scale: f32,
    pub gobo_amount: f32,
    pub slat_count: f32,
    pub slat_open: f32,
    pub slat_fan: f32,
    pub caustic_time: f32,
    pub rays_amount: f32,
    pub rays_width: f32,
    pub rays_detail: f32,
    pub rays_time: f32,
    pub rays_drift: f32,
    pub rays_opposing: f32,
    pub rays_fading: f32,
}

/// One moment of a thunderstorm. The Lightning light behavior and the drawn bolts share it, so a
/// bolt always appears exactly when the room flashes.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct LightningStrike {
    /// Flash brightness, 0..1.
    pub pulse: f32,
    /// Bolt visibility, 0..1: follows the flash, then lingers briefly as it cools.
    pub channel: f32,
    /// Changes with every strike; picks the bolt's shape.
    pub seed: f32,
    /// Random 0..1 per strike; compare with a frequency to decide if this one shows a bolt.
    pub roll: f32,
}

pub fn lightning_strike(time_sec: f64, speed: f32, phase: f32) -> LightningStrike {
    let hash = |x: f32| -> f32 { (x * 12.9898).sin().mul_add(43_758.547, 0.0).fract().abs() };
    let speed = speed.clamp(0.05, 5.0);
    // Two strokes per bucket: 1.1 buckets/s is the most that stays within 3 flashes/s.
    // Faster speeds make more buckets strike instead of striking more often.
    let clock = time_sec * (1.1 * speed).min(1.1) as f64 + (phase * 0.1) as f64;
    let bucket_d = clock.floor();
    let local = (clock - bucket_d) as f32;
    let bucket = (bucket_d.rem_euclid(4096.0)) as f32;
    let storm = hash(bucket * 3.17 + phase);
    let mut out = LightningStrike {
        seed: bucket,
        roll: hash(bucket * 7.31 + phase + 0.5),
        ..LightningStrike::default()
    };
    if storm > 0.45 / speed.max(1.0) {
        if local < 0.28 {
            let f1 = (1.0 - (local / 0.09).min(1.0)).powi(2);
            let f2 = if local > 0.13 {
                (1.0 - ((local - 0.13) / 0.12).min(1.0)).powi(2) * 0.75
            } else {
                0.0
            };
            out.pulse = (f1 + f2).clamp(0.0, 1.0);
        }
        let cooling = 0.45 * (1.0 - (local / 0.5).min(1.0)).powi(2);
        out.channel = out.pulse.max(cooling);
    }
    out
}

pub fn build_spotlight_uniforms(input: &SpotlightInput) -> SpotlightUniforms {
    let mode = input.light_mode.clamp(0, 7);
    let gobo_mode = match mode {
        LIGHT_CANOPY => 1,
        LIGHT_BLINDS => 2,
        LIGHT_CYBER_GRID => 3,
        LIGHT_CAUSTICS => 4,
        LIGHT_CUSTOM_GOBO => 5,
        _ => 0,
    };

    let aspect = (input.canvas_w / input.canvas_h.max(1.0)).max(0.01);
    let plane = subject_plane_scale(input.subject_depth);
    let size = input.radius_norm.max(0.01);
    let tilt = input.tilt_deg.clamp(0.0, 80.0) * DEG_TO_RAD;

    // Procedural animated light behaviors (applied before cone/ray geometry).
    let mut cx = input.center_x_uv;
    let mut cy = input.center_y_uv;
    let mut dir_deg = input.direction_deg;
    let mut opacity = input.opacity.clamp(0.0, 1.0);
    let mut brightness_ev = input.brightness_ev.clamp(0.0, 2.5);
    let mut wash_int = input.wash_intensity.clamp(0.0, 1.0);
    let mut light_color = input.light_color;
    let mut edge_color = input.edge_color;
    let b_amt = input.behavior_amount.clamp(0.0, 1.0);
    if input.behavior_mode > 0 && b_amt > 0.001 {
        let t = (input.time_sec * input.behavior_speed.clamp(0.05, 5.0) as f64) as f32
            + input.behavior_phase * 0.1;
        let tau = std::f32::consts::TAU;
        let speed = input.behavior_speed.clamp(0.05, 5.0);
        // Photosensitivity guard: flashing behaviors run on rate-capped clocks so they never
        // exceed 3 flashes per second (WCAG 2.3.1), whatever the speed slider says.
        let capped_clock = |rate_hz: f32, max_hz: f32| -> f64 {
            input.time_sec * (rate_hz * speed).min(max_hz) as f64
                + (input.behavior_phase * 0.1) as f64
        };
        let hash = |x: f32| -> f32 { (x * 12.9898).sin().mul_add(43_758.547, 0.0).fract().abs() };
        let lerp_c = |a: [f32; 3], b: [f32; 3], w: f32| -> [f32; 3] {
            let k = w.clamp(0.0, 1.0);
            [
                a[0] + (b[0] - a[0]) * k,
                a[1] + (b[1] - a[1]) * k,
                a[2] + (b[2] - a[2]) * k,
            ]
        };
        match input.behavior_mode {
            LIGHT_BEHAVIOR_CANDLE => {
                let t = capped_clock(1.0, 1.0) as f32;
                let flick = 0.55 * (t * 7.3).sin()
                    + 0.30 * (t * 17.9 + 1.1).sin()
                    + 0.15 * (t * 29.3 + 2.4).sin();
                let mul = (1.0 + flick * 0.24 * b_amt).max(0.2);
                brightness_ev = (brightness_ev + mul.log2()).clamp(0.0, 2.5);
                wash_int = (wash_int * mul).clamp(0.0, 1.0);
                cx += (t * 3.1).sin() * 0.008 * b_amt;
                cy += (t * 4.7 + 0.7).cos() * 0.006 * b_amt;
                light_color = lerp_c(light_color, [1.0, 0.58, 0.22], 0.35 * b_amt);
            }
            LIGHT_BEHAVIOR_FAULTY_NEON => {
                // At most one dropout per slot, always at the slot start, so dips stay spaced.
                let clock = capped_clock(2.2, 2.8);
                let slot = clock.floor();
                let local = (clock - slot) as f32;
                let drop = hash((slot % 4096.0) as f32 + input.behavior_phase);
                let buzz = 0.98 + 0.02 * (t * 48.0).sin();
                let gain = if drop < 0.30 && local < 0.18 + drop {
                    0.12
                } else if (0.30..0.50).contains(&drop) && local < 0.22 {
                    0.55
                } else {
                    buzz
                };
                opacity *= 1.0 + (gain - 1.0) * b_amt;
            }
            LIGHT_BEHAVIOR_LIGHTNING => {
                let pulse =
                    lightning_strike(input.time_sec, input.behavior_speed, input.behavior_phase)
                        .pulse;
                opacity *= 1.0 - b_amt + b_amt * (0.08 + pulse * 0.92);
                brightness_ev = (brightness_ev + pulse * 0.9 * b_amt).clamp(0.0, 2.5);
                light_color = lerp_c(light_color, [0.80, 0.90, 1.0], pulse * 0.65 * b_amt);
            }
            LIGHT_BEHAVIOR_POLICE => {
                // Red/blue beacon sweep: two soft pulses per cycle, capped at 1.4 cycles/s.
                let clock = capped_clock(1.1, 1.4);
                let cyc = (clock - clock.floor()) as f32;
                let is_red = cyc < 0.5;
                let sub = (cyc * 2.0).fract();
                let beacon = (sub * std::f32::consts::PI).sin().max(0.0).sqrt();
                let target_col = if is_red {
                    [1.0, 0.10, 0.14]
                } else {
                    [0.12, 0.42, 1.0]
                };
                light_color = lerp_c(light_color, target_col, b_amt);
                edge_color = lerp_c(edge_color, target_col, b_amt);
                opacity *= 1.0 - b_amt * 0.8 * (1.0 - beacon);
                cx += (if is_red { -0.06 } else { 0.06 }) * b_amt;
            }
            LIGHT_BEHAVIOR_BREATHING => {
                let w = 0.5 + 0.5 * (t * 1.4).sin();
                let gain = 0.35 + 0.65 * w;
                opacity *= 1.0 + (gain - 1.0) * b_amt;
                wash_int *= 1.0 + (gain - 1.0) * b_amt;
            }
            LIGHT_BEHAVIOR_TELEVISION => {
                let clock = capped_clock(2.2, 4.0);
                let cut_d = clock.floor();
                let blend = (clock - cut_d) as f32;
                let cut = (cut_d % 4096.0) as f32;
                let next_cut = cut + 1.0;
                let palette = [
                    [0.45, 0.72, 1.0],
                    [1.0, 0.65, 0.42],
                    [0.65, 0.95, 0.85],
                    [0.92, 0.45, 0.85],
                ];
                let c0 = palette[(hash(cut) * 3.99) as usize];
                let c1 = palette[(hash(next_cut) * 3.99) as usize];
                let tv_col = lerp_c(c0, c1, blend);
                let lv = 0.55 + 0.45 * hash(cut * 1.7 + 0.3);
                light_color = lerp_c(light_color, tv_col, 0.85 * b_amt);
                opacity *= 1.0 + (lv - 1.0) * 0.55 * b_amt;
            }
            LIGHT_BEHAVIOR_LIGHTHOUSE => {
                dir_deg += t * 48.0 * b_amt + input.behavior_phase * 25.0;
            }
            LIGHT_BEHAVIOR_TRAFFIC => {
                let pass = (t * 0.32).fract();
                cx = -0.25 + pass * 1.50;
                let fade = (pass * std::f32::consts::PI).sin().max(0.0);
                opacity *= 1.0 - b_amt + b_amt * fade;
                if (t * 0.32).floor() as i32 % 2 != 0 {
                    light_color = lerp_c(light_color, [1.0, 0.25, 0.16], 0.55 * b_amt);
                } else {
                    light_color = lerp_c(light_color, [1.0, 0.93, 0.78], 0.55 * b_amt);
                }
            }
            LIGHT_BEHAVIOR_AQUARIUM => {
                let w1 = 0.5 + 0.5 * (t * 0.85).sin();
                let w2 = (t * 0.53 + 1.2).sin();
                light_color = lerp_c(
                    light_color,
                    lerp_c([0.16, 0.78, 1.0], [0.22, 1.0, 0.72], w1),
                    0.75 * b_amt,
                );
                cx += w2 * 0.04 * b_amt;
                cy += (t * 0.41 * tau * 0.25).cos() * 0.025 * b_amt;
                opacity *= 1.0 + (0.78 + 0.22 * w1 - 1.0) * b_amt;
            }
            _ => {}
        }
    }

    let dir = dir_deg * DEG_TO_RAD;

    let is_spot = mode == LIGHT_SPOTLIGHT;
    let shift = if is_spot {
        2.0 * size * tilt.tan()
    } else {
        4.0
    };
    let emitter_uv = [cx + dir.sin() * shift / aspect, cy - dir.cos() * shift];
    let axis = [-tilt.sin() * dir.sin(), tilt.sin() * dir.cos(), -tilt.cos()];
    let light_travel = [-dir.sin(), dir.cos()];

    let surface_opacity = if input.surface_lighting { opacity } else { 0.0 };
    let light_energy = if mode == LIGHT_WASH {
        wash_int * wash_int
    } else {
        (brightness_ev.exp2() - 1.0).max(0.0)
    };

    let sh_ang = input.shadow_angle_deg * DEG_TO_RAD;
    let sh_dist = input.shadow_distance.clamp(0.0, 0.3);
    let sh_soft = input.shadow_softness.clamp(0.0, 1.0);
    let shadow_follow = if input.shadow_follow { 1.0 } else { 0.0 };
    let shadow_h = input.canvas_h.clamp(1.0, 270.0);
    let sigma = (0.05 * sh_soft * (1.0 / plane - 1.0) * shadow_h).max(0.5);

    let decode_rgb = |c: [f32; 3]| -> [f32; 3] {
        [
            srgb_decode_ch(c[0]),
            srgb_decode_ch(c[1]),
            srgb_decode_ch(c[2]),
        ]
    };

    SpotlightUniforms {
        light_mode: mode,
        gobo_mode,
        subject_plane_scale: plane,
        emitter_uv,
        position_uv: [cx, cy],
        axis,
        height: 2.0 * size,
        light_travel,
        size,
        softness: input.softness.clamp(0.01, 1.0),
        falloff: input.falloff.clamp(0.0, 1.0),
        brightness_ev,
        darkness: input.darkness.clamp(0.0, 8.0),
        light_energy,
        surface_opacity,
        light_opacity: opacity,
        wash_intensity: if mode == LIGHT_WASH {
            wash_int * wash_int
        } else {
            0.0
        },
        wash_blend: input.wash_blend.clamp(0, 2),
        coverage_full: input.coverage_full.clamp(0.0, 1.0),
        light_color_lin: decode_rgb(light_color),
        edge_color_lin: decode_rgb(edge_color),
        leaf_shadow_color_lin: decode_rgb(input.leaf_shadow_color),
        leaf_tint_lin: decode_rgb(input.leaf_tint),
        shadow_amount: input.shadow_amount.clamp(0.0, 1.0),
        shadow_follow,
        shadow_scale: input.shadow_scale.clamp(0.5, 2.0),
        shadow_offset: [sh_ang.sin() * sh_dist, -sh_ang.cos() * sh_dist],
        shadow_softness: sh_soft,
        shadow_blur_sigma: sigma,
        gobo_scale: input.gobo_scale.clamp(0.25, 4.0),
        gobo_amount: input.gobo_amount.clamp(0.0, 1.0),
        slat_count: input.slat_count.clamp(2.0, 28.0),
        slat_open: input.slat_open.clamp(0.05, 0.95),
        slat_fan: input.slat_fan.clamp(0.0, 1.0),
        caustic_time: (input.time_sec * input.caustic_speed.clamp(0.0, 4.0) as f64) as f32,
        rays_amount: if mode == LIGHT_WASH {
            0.0
        } else {
            input.rays_amount.clamp(0.0, 1.0)
        },
        rays_width: input.rays_width.clamp(0.05, 1.0),
        rays_detail: input.rays_detail.clamp(0.0, 1.0),
        rays_time: (input.time_sec * input.rays_speed.clamp(0.0, 2.0) as f64) as f32,
        rays_drift: input.rays_drift.clamp(0.0, 1.0),
        rays_opposing: input.rays_opposing.clamp(0.0, 1.0),
        rays_fading: input.rays_fading.clamp(0.0, 1.0),
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RimInput {
    pub manual_angle_deg: f32,
    pub linked_angle_deg: f32,
    pub has_link: bool,
    pub link_weight: f32,
    pub rim_size: f32,
    pub canvas_w: f32,
    pub canvas_h: f32,
    pub rim_style: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RimUniforms {
    pub effective_angle_deg: f32,
    pub axis_single: [f32; 2],
    pub axis_left: [f32; 2],
    pub axis_right: [f32; 2],
    pub reach_x: f32,
    pub reach_y: f32,
}

fn wrap_deg_signed(mut deg: f32) -> f32 {
    while deg > 180.0 {
        deg -= 360.0;
    }
    while deg < -180.0 {
        deg += 360.0;
    }
    deg
}

pub fn build_rim_uniforms(input: &RimInput) -> RimUniforms {
    let eff = if input.has_link {
        let delta = wrap_deg_signed(input.linked_angle_deg - input.manual_angle_deg);
        input.manual_angle_deg + delta * input.link_weight.clamp(0.0, 1.0)
    } else {
        input.manual_angle_deg
    };

    let size = input.rim_size.clamp(0.0, 1.0);
    let aspect = (input.canvas_w / input.canvas_h.max(1.0)).max(0.1);
    let rad = eff * DEG_TO_RAD;
    let left_rad = (eff - 90.0) * DEG_TO_RAD;
    let right_rad = (eff + 90.0) * DEG_TO_RAD;

    // 0 deg points straight up (-Y in UV space).
    let make_axis = |r: f32| -> [f32; 2] { [r.sin() * size / aspect, -r.cos() * size] };
    let reach_y = 0.055 * size;
    let reach_x = reach_y / aspect;

    RimUniforms {
        effective_angle_deg: eff,
        axis_single: make_axis(rad),
        axis_left: make_axis(left_rad),
        axis_right: make_axis(right_rad),
        reach_x,
        reach_y,
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct KawasePlan {
    pub levels: i32,
    pub widths: [u32; 4],
    pub heights: [u32; 4],
    pub weights: [f32; 4],
    pub spread_offset: f32,
}

pub fn plan_kawase(base_w: u32, base_h: u32, spread_radius: f32) -> KawasePlan {
    let r = spread_radius.clamp(0.25, 6.0);
    let levels: usize = if r < 1.25 {
        2
    } else if r < 3.0 {
        3
    } else {
        4
    };

    let mut widths = [1u32; 4];
    let mut heights = [1u32; 4];
    let mut w = (base_w / 2).max(1);
    let mut h = (base_h / 2).max(1);
    for i in 0..4 {
        widths[i] = w;
        heights[i] = h;
        w = (w / 2).max(1);
        h = (h / 2).max(1);
    }

    let mut raw = [0.0f32; 4];
    let mut sum = 0.0f32;
    for (i, slot) in raw.iter_mut().enumerate().take(levels) {
        // Wider spread shifts light into the coarser (wider) levels; total energy stays 1.
        let weight = (0.55 + 0.2 * r).powi(i as i32);
        *slot = weight;
        sum += weight;
    }
    let mut weights = [0.0f32; 4];
    if sum > 1e-6 {
        for i in 0..levels {
            weights[i] = raw[i] / sum;
        }
    }

    KawasePlan {
        levels: levels as i32,
        widths,
        heights,
        weights,
        spread_offset: (0.75 + r * 0.35).clamp(0.75, 2.8),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn subject_plane_scale_bounds() {
        assert!((subject_plane_scale(0.0) - 1.0).abs() < 1e-6);
        assert!((subject_plane_scale(1.0) - 0.55).abs() < 1e-6);
        assert!((subject_plane_scale(2.0) - 0.55).abs() < 1e-6);
    }

    #[test]
    fn spotlight_axis_unit_length() {
        let u = build_spotlight_uniforms(&SpotlightInput {
            light_mode: LIGHT_SPOTLIGHT,
            canvas_w: 1920.0,
            canvas_h: 1080.0,
            center_x_uv: 0.5,
            center_y_uv: 0.35,
            radius_norm: 0.55,
            direction_deg: 42.0,
            tilt_deg: 35.0,
            softness: 0.35,
            falloff: 0.5,
            brightness_ev: 0.6,
            darkness: 1.5,
            opacity: 1.0,
            surface_lighting: true,
            wash_intensity: 0.4,
            wash_blend: 1,
            coverage_full: 0.0,
            light_color: [1.0, 0.95, 0.85],
            edge_color: [1.0, 0.4, 0.2],
            leaf_shadow_color: [0.5, 0.6, 0.8],
            leaf_tint: [0.5, 0.75, 0.5],
            subject_depth: 0.4,
            shadow_amount: 0.6,
            shadow_follow: true,
            shadow_scale: 1.0,
            shadow_distance: 0.04,
            shadow_angle_deg: 135.0,
            shadow_softness: 0.3,
            gobo_scale: 1.0,
            gobo_amount: 0.8,
            slat_count: 10.0,
            slat_open: 0.45,
            slat_fan: 0.2,
            caustic_speed: 1.0,
            rays_amount: 0.5,
            rays_width: 0.35,
            rays_detail: 0.8,
            rays_speed: 0.2,
            rays_drift: 0.3,
            rays_opposing: 0.5,
            rays_fading: 0.3,
            behavior_mode: 0,
            behavior_speed: 1.0,
            behavior_amount: 1.0,
            behavior_phase: 0.0,
            time_sec: 1.25,
        });
        let len = (u.axis[0] * u.axis[0] + u.axis[1] * u.axis[1] + u.axis[2] * u.axis[2]).sqrt();
        assert!((len - 1.0).abs() < 1e-4, "axis len={len}");
        assert!(u.shadow_blur_sigma >= 0.5);
        assert_eq!(u.gobo_mode, 0);
    }

    #[test]
    fn gobo_modes_map_correctly() {
        let mut inp = SpotlightInput {
            light_mode: LIGHT_BLINDS,
            canvas_w: 1280.0,
            canvas_h: 720.0,
            center_x_uv: 0.5,
            center_y_uv: 0.5,
            radius_norm: 0.5,
            direction_deg: 0.0,
            tilt_deg: 0.0,
            softness: 0.3,
            falloff: 0.0,
            brightness_ev: 0.5,
            darkness: 1.0,
            opacity: 1.0,
            surface_lighting: true,
            wash_intensity: 0.5,
            wash_blend: 1,
            coverage_full: 1.0,
            light_color: [1.0, 1.0, 1.0],
            edge_color: [1.0, 1.0, 1.0],
            leaf_shadow_color: [0.4, 0.5, 0.7],
            leaf_tint: [0.5, 0.7, 0.5],
            subject_depth: 0.3,
            shadow_amount: 0.0,
            shadow_follow: true,
            shadow_scale: 1.0,
            shadow_distance: 0.03,
            shadow_angle_deg: 135.0,
            shadow_softness: 0.2,
            gobo_scale: 1.0,
            gobo_amount: 1.0,
            slat_count: 10.0,
            slat_open: 0.5,
            slat_fan: 0.0,
            caustic_speed: 1.0,
            rays_amount: 0.5,
            rays_width: 0.35,
            rays_detail: 0.8,
            rays_speed: 0.2,
            rays_drift: 0.3,
            rays_opposing: 0.5,
            rays_fading: 0.3,
            behavior_mode: 0,
            behavior_speed: 1.0,
            behavior_amount: 1.0,
            behavior_phase: 0.0,
            time_sec: 0.0,
        };
        assert_eq!(build_spotlight_uniforms(&inp).gobo_mode, 2);
        inp.light_mode = LIGHT_CYBER_GRID;
        assert_eq!(build_spotlight_uniforms(&inp).gobo_mode, 3);
        inp.light_mode = LIGHT_CAUSTICS;
        assert_eq!(build_spotlight_uniforms(&inp).gobo_mode, 4);
        inp.light_mode = LIGHT_CANOPY;
        let cu = build_spotlight_uniforms(&inp);
        assert_eq!(cu.gobo_mode, 1);
        assert_eq!(cu.rays_amount, 0.5);
        inp.light_mode = LIGHT_CUSTOM_GOBO;
        let gu = build_spotlight_uniforms(&inp);
        assert_eq!(gu.gobo_mode, 5);
        assert_eq!(gu.rays_amount, 0.5);
        inp.light_mode = LIGHT_WASH;
        assert_eq!(build_spotlight_uniforms(&inp).rays_amount, 0.0);
    }

    #[test]
    fn rim_axes_wrap_shortest_arc() {
        let u = build_rim_uniforms(&RimInput {
            manual_angle_deg: 170.0,
            linked_angle_deg: -170.0,
            has_link: true,
            link_weight: 0.5,
            rim_size: 0.8,
            canvas_w: 1920.0,
            canvas_h: 1080.0,
            rim_style: 0,
        });
        assert!((u.effective_angle_deg - 180.0).abs() < 1e-4);
    }

    #[test]
    fn kawase_weights_sum_to_one() {
        for spread in [0.25f32, 1.0, 2.2, 4.5, 6.0] {
            let p = plan_kawase(1920, 1080, spread);
            let sum: f32 = p.weights.iter().sum();
            assert!((sum - 1.0).abs() < 1e-4, "spread={spread} sum={sum}");
            assert!(p.levels >= 2 && p.levels <= 4);
        }
    }

    #[test]
    fn all_nine_light_behaviors_produce_finite_modulated_uniforms() {
        for bm in 0..=9 {
            let u = build_spotlight_uniforms(&SpotlightInput {
                light_mode: LIGHT_SPOTLIGHT,
                canvas_w: 1920.0,
                canvas_h: 1080.0,
                center_x_uv: 0.5,
                center_y_uv: 0.35,
                radius_norm: 0.55,
                direction_deg: 20.0,
                tilt_deg: 30.0,
                softness: 0.35,
                falloff: 0.25,
                brightness_ev: 0.6,
                darkness: 1.5,
                opacity: 1.0,
                surface_lighting: true,
                wash_intensity: 0.4,
                wash_blend: 1,
                coverage_full: 0.0,
                light_color: [1.0, 0.95, 0.85],
                edge_color: [1.0, 0.4, 0.2],
                leaf_shadow_color: [0.5, 0.6, 0.8],
                leaf_tint: [0.5, 0.75, 0.5],
                subject_depth: 0.4,
                shadow_amount: 0.0,
                shadow_follow: true,
                shadow_scale: 1.0,
                shadow_distance: 0.04,
                shadow_angle_deg: 135.0,
                shadow_softness: 0.3,
                gobo_scale: 1.0,
                gobo_amount: 0.8,
                slat_count: 10.0,
                slat_open: 0.45,
                slat_fan: 0.2,
                caustic_speed: 1.0,
                rays_amount: 0.5,
                rays_width: 0.35,
                rays_detail: 0.8,
                rays_speed: 0.2,
                rays_drift: 0.3,
                rays_opposing: 0.5,
                rays_fading: 0.3,
                behavior_mode: bm,
                behavior_speed: 1.2,
                behavior_amount: 1.0,
                behavior_phase: 0.5,
                time_sec: 1.75,
            });
            assert!(u.position_uv[0].is_finite() && u.position_uv[1].is_finite());
            assert!(u.light_opacity.is_finite() && u.brightness_ev.is_finite());
            assert!(u.light_color_lin.iter().all(|c| c.is_finite()));
        }
    }

    /// Counts flashes (pairs of opposing luminance swings of at least 10% of peak) and returns
    /// the most that fall inside any one-second window.
    fn max_flashes_per_second(lum: &[f32], fps: usize) -> usize {
        let peak = lum.iter().cloned().fold(1e-6f32, f32::max);
        let mut swings: Vec<usize> = Vec::new();
        let (mut lo, mut hi, mut dir) = (lum[0], lum[0], 0i32);
        for (i, &v) in lum.iter().enumerate() {
            lo = lo.min(v);
            hi = hi.max(v);
            if dir <= 0 && v - lo >= 0.1 * peak {
                dir = 1;
                hi = v;
                swings.push(i);
            } else if dir >= 0 && hi - v >= 0.1 * peak {
                dir = -1;
                lo = v;
                swings.push(i);
            }
            if dir > 0 {
                lo = hi;
            } else if dir < 0 {
                hi = lo;
            }
        }
        // Two opposing swings make one flash.
        let mut worst = 0;
        for (k, &start) in swings.iter().enumerate() {
            let n = swings[k..].iter().take_while(|&&j| j < start + fps).count();
            worst = worst.max(n / 2);
        }
        worst
    }

    #[test]
    fn no_light_behavior_exceeds_three_flashes_per_second() {
        const FPS: usize = 240;
        // The counter itself must flag a 19 Hz strobe.
        let strobe: Vec<f32> = (0..FPS * 2)
            .map(|i| {
                if (i as f32 / FPS as f32 * 19.0).fract() < 0.5 {
                    1.0
                } else {
                    0.2
                }
            })
            .collect();
        assert!(max_flashes_per_second(&strobe, FPS) >= 18);

        for mode in 1..=9 {
            for speed in [0.5f32, 1.0, 1.5, 2.5, 5.0] {
                let lum: Vec<f32> = (0..FPS * 60)
                    .map(|i| {
                        let u = build_spotlight_uniforms(&SpotlightInput {
                            behavior_mode: mode,
                            behavior_speed: speed,
                            behavior_amount: 1.0,
                            brightness_ev: 1.0,
                            time_sec: i as f64 / FPS as f64,
                            ..test_input()
                        });
                        let c = u.light_color_lin;
                        (0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2])
                            * u.light_opacity
                            * u.brightness_ev.exp2()
                    })
                    .collect();
                let n = max_flashes_per_second(&lum, FPS);
                assert!(n <= 3, "behavior {mode} at speed {speed}: {n} flashes/s");
            }
        }
    }

    #[test]
    fn lightning_bolts_stay_flash_safe_and_in_step_with_the_light() {
        const FPS: usize = 240;
        for speed in [0.5f32, 1.0, 2.5, 5.0] {
            let strikes: Vec<LightningStrike> = (0..FPS * 60)
                .map(|i| lightning_strike(i as f64 / FPS as f64, speed, 0.0))
                .collect();
            let lum: Vec<f32> = strikes.iter().map(|s| s.pulse + s.channel).collect();
            assert!(lum.iter().any(|&v| v > 1.0), "speed {speed} never strikes");
            let n = max_flashes_per_second(&lum, FPS);
            assert!(n <= 3, "bolts at speed {speed}: {n} flashes/s");
            assert!(strikes.iter().all(|s| s.channel >= s.pulse));
        }
    }

    fn test_input() -> SpotlightInput {
        SpotlightInput {
            light_mode: LIGHT_SPOTLIGHT,
            canvas_w: 1920.0,
            canvas_h: 1080.0,
            center_x_uv: 0.5,
            center_y_uv: 0.35,
            radius_norm: 0.55,
            direction_deg: 20.0,
            tilt_deg: 30.0,
            softness: 0.35,
            falloff: 0.25,
            brightness_ev: 0.6,
            darkness: 1.5,
            opacity: 1.0,
            surface_lighting: true,
            wash_intensity: 0.4,
            wash_blend: 1,
            coverage_full: 0.0,
            light_color: [1.0, 0.95, 0.85],
            edge_color: [1.0, 0.4, 0.2],
            leaf_shadow_color: [0.5, 0.6, 0.8],
            leaf_tint: [0.5, 0.75, 0.5],
            subject_depth: 0.4,
            shadow_amount: 0.0,
            shadow_follow: true,
            shadow_scale: 1.0,
            shadow_distance: 0.04,
            shadow_angle_deg: 135.0,
            shadow_softness: 0.3,
            gobo_scale: 1.0,
            gobo_amount: 0.8,
            slat_count: 10.0,
            slat_open: 0.45,
            slat_fan: 0.2,
            caustic_speed: 1.0,
            rays_amount: 0.5,
            rays_width: 0.35,
            rays_detail: 0.8,
            rays_speed: 0.2,
            rays_drift: 0.3,
            rays_opposing: 0.5,
            rays_fading: 0.3,
            behavior_mode: 0,
            behavior_speed: 1.0,
            behavior_amount: 1.0,
            behavior_phase: 0.0,
            time_sec: 0.0,
        }
    }
}
