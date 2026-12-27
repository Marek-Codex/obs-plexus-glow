//! Deterministic 3D depth-participating particle & rain splash simulation engine
//! with Subject silhouette avoidance, bounce, movement push, and cross-scene link continuity.

use std::collections::HashMap;
use std::sync::{Mutex, OnceLock};

pub const MAX_PARTICLES: usize = 2048;
pub const MAX_SPLASHES: usize = 256;
pub const SUBJECT_GRID_W: usize = 80;
pub const SUBJECT_GRID_H: usize = 45;
pub const REF_W: f32 = 1920.0;
pub const REF_H: f32 = 1080.0;

pub const ATMO_DUST: i32 = 0;
pub const ATMO_FIREFLIES: i32 = 1;
pub const ATMO_RAIN: i32 = 2;
pub const ATMO_SNOW: i32 = 3;
pub const ATMO_EMBERS: i32 = 4;
pub const ATMO_SAKURA: i32 = 5;
pub const ATMO_HEARTS: i32 = 6;
pub const ATMO_STARS: i32 = 7;
pub const ATMO_BOKEH: i32 = 8;
pub const ATMO_CUSTOM: i32 = 9;
pub const ATMO_CATS: i32 = 10;

pub const SHAPE_SOFT_DOT: i32 = 0;
pub const SHAPE_DUST_GRAIN: i32 = 1;
pub const SHAPE_SAKURA_PETAL: i32 = 2;
pub const SHAPE_GLOW_ORB: i32 = 3;
pub const SHAPE_RAIN_STREAK: i32 = 4;
pub const SHAPE_SNOW_CLUMP: i32 = 5;
pub const SHAPE_HEART_SDF: i32 = 6;
pub const SHAPE_STAR_SDF: i32 = 7;
pub const SHAPE_CUSTOM: i32 = 8;
pub const SHAPE_EMBER_CINDER: i32 = 9;
pub const SHAPE_BOKEH_DISC: i32 = 10;
pub const SHAPE_AIR_BUBBLE: i32 = 11;
pub const SHAPE_CAT_HEAD: i32 = 12;

pub const MOTION_PRESET: i32 = -1;
pub const MOTION_FLOAT: i32 = 0;
pub const MOTION_FALL: i32 = 1;
pub const MOTION_FLUTTER: i32 = 2;
pub const MOTION_RISE: i32 = 3;
pub const MOTION_WANDER: i32 = 4;
pub const MOTION_TUMBLE: i32 = 5;

const DEG_TO_RAD: f32 = std::f32::consts::PI / 180.0;

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct ParticleSettings {
    pub mode: i32,
    pub shape: i32,
    pub count: i32,
    pub size: f32,
    pub size_variation: f32,
    pub opacity: f32,
    pub body_opacity: f32,
    pub emission: f32,
    pub color_rgb: [f32; 3],
    pub end_color_rgb: [f32; 3],
    pub cool_to_ash: bool,
    pub cool_glow: bool,
    pub fade_timing: f32,
    pub blink_enabled: bool,
    pub blink_rhythm: f32,
    pub pulse: f32,

    pub area_mode: i32,
    pub area_x0: f32,
    pub area_y0: f32,
    pub area_x1: f32,
    pub area_y1: f32,
    pub area_concentration: f32,
    pub area_feather: f32,
    pub depth_placement: i32,
    pub near_depth: f32,
    pub far_depth: f32,
    pub subject_plane_scale: f32,

    pub motion_style: i32,
    pub time_scale: f32,
    pub fall_speed: f32,
    pub rise_speed: f32,
    pub lift_strength: f32,
    pub drift_speed: f32,
    pub direction_deg: f32,
    pub turbulence: f32,
    pub swirl_size: f32,
    pub wander: f32,

    pub avoid_subject: f32,
    pub subject_bounce: f32,
    pub bounce_end: i32,
    pub subject_knock: f32,
    pub rain_splashes: f32,
    pub splash_size: f32,
    pub impact_width: f32,
    pub splash_variation: f32,

    pub playback_mode: i32,
    pub burst_duration: f32,
    pub seed: u32,
    pub custom_image_count: i32,
}

impl Default for ParticleSettings {
    fn default() -> Self {
        Self {
            mode: ATMO_DUST,
            shape: SHAPE_SOFT_DOT,
            count: 90,
            size: 3.2,
            size_variation: 0.65,
            opacity: 0.85,
            body_opacity: 0.35,
            emission: 0.6,
            color_rgb: [1.0, 0.96, 0.88],
            end_color_rgb: [0.15, 0.14, 0.13],
            cool_to_ash: false,
            cool_glow: false,
            fade_timing: 72.0,
            blink_enabled: false,
            blink_rhythm: 1.0,
            pulse: 0.2,
            area_mode: 0,
            area_x0: 0.0,
            area_y0: 0.0,
            area_x1: REF_W,
            area_y1: REF_H,
            area_concentration: 0.0,
            area_feather: 0.35,
            depth_placement: 0,
            near_depth: 0.45,
            far_depth: 1.15,
            subject_plane_scale: 0.82,
            motion_style: MOTION_PRESET,
            time_scale: 1.0,
            fall_speed: 140.0,
            rise_speed: 95.0,
            lift_strength: 0.45,
            drift_speed: 24.0,
            direction_deg: 20.0,
            turbulence: 0.65,
            swirl_size: 1.2,
            wander: 0.75,
            avoid_subject: 0.0,
            subject_bounce: 0.0,
            bounce_end: 0,
            subject_knock: 0.5,
            rain_splashes: 0.0,
            splash_size: 3.5,
            impact_width: 4.0,
            splash_variation: 0.35,
            playback_mode: 0,
            burst_duration: 2.5,
            seed: 42,
            custom_image_count: 1,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct ParticleVertex {
    pub pos: [f32; 4],      // corner.xy, 0, 0 (16-byte stride for libobs vec3)
    pub motion: [f32; 4],   // cx, cy, vx, vy
    pub identity: [f32; 4], // sx, sy, grain, plane
    pub state: [f32; 4],    // opacity, pulse, tint_or_bank, spin_angle
    pub extra: [f32; 4],    // id, heat, sprite_idx, shape_var
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct SplashVertex {
    pub pos: [f32; 4],        // corner.xy, 0, 0 (16-byte stride for libobs vec3)
    pub origin_age: [f32; 4], // ox, oy, age, strength
    pub normal_vel: [f32; 4], // nx, ny, ivx, ivy
    pub meta: [f32; 4],       // id, plane, size, 0
}

#[derive(Debug, Clone)]
struct ParticleState {
    id: u32,
    sx: f32,
    sy: f32,
    x: f32,
    y: f32,
    vx: f32,
    vy: f32,
    grain: f32,
    plane: f32,
    age: f32,
    life: f32,
    spin: f32,
    spin_vel: f32,
    phase: f32,
    sprite_idx: f32,
    shape_var: f32,
    bounced: bool,
    bounce_age: f32,
    alive: bool,
}

#[derive(Debug, Clone)]
struct RainSplash {
    id: u32,
    ox: f32,
    oy: f32,
    age: f32,
    strength: f32,
    nx: f32,
    ny: f32,
    ivx: f32,
    ivy: f32,
    plane: f32,
    size: f32,
}

#[derive(Debug, Clone)]
pub struct ParticleSystem {
    particles: Vec<ParticleState>,
    splashes: Vec<RainSplash>,
    prev_subject_grid: Vec<f32>,
    has_prev_grid: bool,
    time_sec: f64,
    burst_elapsed: f32,
    burst_active: bool,
    rng_state: u32,
    splash_seq: u32,
    splash_cursor: usize,
}

static LINK_REGISTRY: OnceLock<Mutex<HashMap<String, ParticleSystem>>> = OnceLock::new();

fn registry() -> &'static Mutex<HashMap<String, ParticleSystem>> {
    LINK_REGISTRY.get_or_init(|| Mutex::new(HashMap::new()))
}

#[inline]
fn next_u32(state: &mut u32) -> u32 {
    *state = state.wrapping_add(0x6D2B_79F5);
    let mut t = *state;
    t = (t ^ (t >> 15)).wrapping_mul(t | 1);
    t ^= t.wrapping_add((t ^ (t >> 7)).wrapping_mul(t | 61));
    t ^ (t >> 14)
}

#[inline]
fn rand01(state: &mut u32) -> f32 {
    (next_u32(state) as f32) / 4_294_967_296.0
}

#[inline]
fn sample_grid(grid: &[f32], x: f32, y: f32) -> f32 {
    let gx = ((x / REF_W).clamp(0.0, 0.9999) * (SUBJECT_GRID_W as f32 - 1.0)) as usize;
    let gy = ((y / REF_H).clamp(0.0, 0.9999) * (SUBJECT_GRID_H as f32 - 1.0)) as usize;
    grid[gy * SUBJECT_GRID_W + gx]
}

#[inline]
fn sample_grid_grad(grid: &[f32], x: f32, y: f32) -> (f32, f32) {
    let dx = REF_W / SUBJECT_GRID_W as f32;
    let dy = REF_H / SUBJECT_GRID_H as f32;
    let cxp = sample_grid(grid, x + dx, y);
    let cxm = sample_grid(grid, x - dx, y);
    let cyp = sample_grid(grid, x, y + dy);
    let cym = sample_grid(grid, x, y - dy);
    // Outward normal points from high coverage toward low coverage.
    let nx = cxm - cxp;
    let ny = cym - cyp;
    let len = nx.hypot(ny);
    if len > 1e-4 {
        (nx / len, ny / len)
    } else {
        (0.0, -1.0)
    }
}

fn effective_motion(s: &ParticleSettings) -> i32 {
    if s.motion_style >= 0 {
        return s.motion_style;
    }
    match s.mode {
        ATMO_RAIN => MOTION_FALL,
        ATMO_SNOW => MOTION_FALL,
        ATMO_EMBERS => MOTION_TUMBLE,
        ATMO_SAKURA => MOTION_FLUTTER,
        ATMO_FIREFLIES | ATMO_HEARTS | ATMO_STARS | ATMO_CATS => MOTION_WANDER,
        _ => MOTION_FLOAT,
    }
}

fn resolve_depth_range(s: &ParticleSettings) -> (f32, f32) {
    let subj = s.subject_plane_scale.clamp(0.45, 1.0);
    match s.depth_placement {
        1 => (subj + 0.04, 1.15),                    // Behind Subject
        2 => ((subj - 0.18).max(0.45), subj + 0.18), // Around Subject
        3 => (subj, subj),                           // At Subject Plane
        4 => (0.45, (subj - 0.05).max(0.47)),        // In Front of Subject
        5 => {
            let a = s.near_depth.clamp(0.0, 1.0);
            let b = s.far_depth.clamp(0.0, 1.0);
            let (lo, hi) = (a.min(b), a.max(b));
            (0.45 + lo * 0.70, 0.45 + hi * 0.70)
        }
        _ => (0.45, 1.15), // Full Scene
    }
}

impl ParticleSystem {
    pub fn new(seed: u32) -> Self {
        Self {
            particles: Vec::with_capacity(256),
            splashes: Vec::with_capacity(64),
            prev_subject_grid: Vec::new(),
            has_prev_grid: false,
            time_sec: 0.0,
            burst_elapsed: 0.0,
            burst_active: true,
            rng_state: seed ^ 0xA5A5_1337,
            splash_seq: 1,
            splash_cursor: 0,
        }
    }

    pub fn trigger_burst(&mut self) {
        self.burst_elapsed = 0.0;
        self.burst_active = true;
    }

    pub fn reset(&mut self, s: &ParticleSettings) {
        self.particles.clear();
        self.splashes.clear();
        self.time_sec = 0.0;
        self.burst_elapsed = 0.0;
        self.burst_active = true;
        self.rng_state = s.seed ^ 0xA5A5_1337;
        let target = (s.count.clamp(0, MAX_PARTICLES as i32)) as usize;
        for id in 0..target {
            let p = self.spawn_particle(id as u32, s, None, true);
            self.particles.push(p);
        }
    }

    fn spawn_particle(
        &mut self,
        id: u32,
        s: &ParticleSettings,
        subject_grid: Option<&[f32]>,
        initial_spread: bool,
    ) -> ParticleState {
        let motion = effective_motion(s);
        let (d_lo, d_hi) = resolve_depth_range(s);
        let mut u = rand01(&mut self.rng_state);
        if d_hi - d_lo > 0.3 {
            // Like a real room: a few large ones by the lens, the rest thinning into the distance.
            u = if u < 0.12 {
                u / 0.12 * 0.18
            } else {
                0.18 + 0.82 * ((u - 0.12) / 0.88).powf(0.8)
            };
        }
        let plane = d_lo + (d_hi - d_lo) * u;
        let grain = rand01(&mut self.rng_state);
        let use_box = s.area_mode == 1
            || s.area_mode == 2
            || (s.area_concentration > 0.0 && rand01(&mut self.rng_state) < s.area_concentration);

        let bx0 = s.area_x0.min(s.area_x1);
        let bx1 = s.area_x0.max(s.area_x1);
        let by0 = s.area_y0.min(s.area_y1);
        let by1 = s.area_y0.max(s.area_y1);

        let mut x = 0.0f32;
        let mut y = 0.0f32;
        let tries = if s.avoid_subject > 0.01 && subject_grid.is_some() {
            6
        } else {
            1
        };
        for _ in 0..tries {
            if use_box {
                x = bx0 + (bx1 - bx0) * rand01(&mut self.rng_state);
                y = by0 + (by1 - by0) * rand01(&mut self.rng_state);
            } else {
                x = rand01(&mut self.rng_state) * REF_W;
                y = rand01(&mut self.rng_state) * REF_H;
            }
            if !initial_spread && !use_box {
                if motion == MOTION_FALL || motion == MOTION_FLUTTER {
                    y = -40.0 - rand01(&mut self.rng_state) * 120.0;
                } else if motion == MOTION_RISE || motion == MOTION_TUMBLE {
                    y = REF_H + 30.0 + rand01(&mut self.rng_state) * 80.0;
                }
            }
            if let Some(grid) = subject_grid {
                if s.avoid_subject > 0.01
                    && sample_grid(grid, x, y) > 0.45
                    && rand01(&mut self.rng_state) < s.avoid_subject
                {
                    continue;
                }
            }
            break;
        }

        let dir_rad = s.direction_deg * DEG_TO_RAD;
        let drift_vx = dir_rad.cos() * s.drift_speed;
        let drift_vy = dir_rad.sin() * s.drift_speed;

        // Parallax: things near the lens cross the frame faster than things far away.
        let parallax = (0.82 / plane.max(0.45)).clamp(0.7, 1.8);
        let (vx, vy) = match motion {
            MOTION_FALL => {
                let speed = s.fall_speed.max(10.0) * (0.65 + 0.7 * grain) * parallax;
                let wind = s.drift_speed * (0.6 + 0.4 * rand01(&mut self.rng_state));
                (wind, speed)
            }
            MOTION_FLUTTER => {
                let speed = s.fall_speed.max(10.0) * (0.45 + 0.55 * grain) * parallax;
                (
                    s.drift_speed * 0.5 + (rand01(&mut self.rng_state) - 0.5) * 40.0,
                    speed,
                )
            }
            MOTION_RISE | MOTION_TUMBLE => {
                let speed = s.rise_speed.max(10.0) * (0.6 + 0.8 * grain) * parallax;
                (
                    s.drift_speed * 0.35 + (rand01(&mut self.rng_state) - 0.5) * 35.0,
                    -speed,
                )
            }
            MOTION_WANDER => (
                (rand01(&mut self.rng_state) - 0.5) * (s.drift_speed.max(20.0) * 1.1),
                (rand01(&mut self.rng_state) - 0.5) * (s.drift_speed.max(20.0) * 0.9),
            ),
            _ => (
                drift_vx * (0.5 + 0.8 * rand01(&mut self.rng_state))
                    + (rand01(&mut self.rng_state) - 0.5) * 18.0,
                drift_vy * (0.5 + 0.8 * rand01(&mut self.rng_state))
                    + (rand01(&mut self.rng_state) - 0.5) * 14.0,
            ),
        };

        let mut life = match s.mode {
            ATMO_RAIN => 1.0 + rand01(&mut self.rng_state) * 1.4,
            ATMO_EMBERS => 2.2 + rand01(&mut self.rng_state) * 3.8,
            _ => 4.5 + rand01(&mut self.rng_state) * 7.5,
        };
        let mut age = 0.0;
        if matches!(motion, MOTION_FALL | MOTION_FLUTTER | MOTION_RISE) && !use_box {
            // Live long enough to cross the whole frame, or the far end stays empty.
            let speed = vy.abs().max(8.0);
            life = (REF_H + 320.0) / speed * 1.3;
            if initial_spread {
                age = if vy > 0.0 {
                    y + 160.0
                } else {
                    REF_H + 160.0 - y
                } / speed;
            }
        } else if initial_spread {
            age = rand01(&mut self.rng_state) * life;
        }

        let sprite_count = s.custom_image_count.max(1) as f32;
        ParticleState {
            id,
            sx: x / REF_W,
            sy: y / REF_H,
            x,
            y,
            vx,
            vy,
            grain,
            plane,
            age,
            life,
            spin: rand01(&mut self.rng_state) * std::f32::consts::TAU,
            spin_vel: (rand01(&mut self.rng_state) - 0.5) * 2.2,
            phase: rand01(&mut self.rng_state) * std::f32::consts::TAU,
            sprite_idx: (rand01(&mut self.rng_state) * sprite_count).floor(),
            shape_var: rand01(&mut self.rng_state),
            bounced: false,
            bounce_age: 0.0,
            alive: true,
        }
    }

    pub fn step(&mut self, s: &ParticleSettings, dt_raw: f32, subject_grid: Option<&[f32]>) {
        let dt_wall = dt_raw.clamp(0.0, 0.05);
        let dt = dt_wall * s.time_scale.clamp(0.0, 3.0);
        self.time_sec += dt as f64;

        let target = (s.count.clamp(0, MAX_PARTICLES as i32)) as usize;
        if self.particles.len() > target {
            self.particles.truncate(target);
        }

        let one_shot = s.playback_mode == 1;
        if one_shot && self.burst_active {
            self.burst_elapsed += dt;
            if self.burst_elapsed >= s.burst_duration.max(0.2) {
                self.burst_active = false;
            }
        }
        let can_spawn = !one_shot || self.burst_active;

        while self.particles.len() < target {
            let id = self.particles.len() as u32;
            let mut p = self.spawn_particle(id, s, subject_grid, !one_shot);
            p.alive = can_spawn;
            self.particles.push(p);
        }

        let valid_grid = subject_grid.filter(|g| g.len() == SUBJECT_GRID_W * SUBJECT_GRID_H);
        let motion = effective_motion(s);
        let swirl_freq = 0.0022 / s.swirl_size.max(0.25);
        let t = self.time_sec as f32;
        let subj_plane = s.subject_plane_scale.clamp(0.45, 1.0);
        let bx0 = s.area_x0.min(s.area_x1);
        let bx1 = s.area_x0.max(s.area_x1);
        let by0 = s.area_y0.min(s.area_y1);
        let by1 = s.area_y0.max(s.area_y1);

        let mut pending_splashes: Vec<RainSplash> = Vec::new();
        let mut respawns: Vec<usize> = Vec::new();

        for (idx, p) in self.particles.iter_mut().enumerate() {
            if !p.alive {
                if can_spawn {
                    respawns.push(idx);
                }
                continue;
            }

            p.age += dt;
            if p.bounced {
                p.bounce_age += dt;
                if s.bounce_end == 0 && p.bounce_age > 0.75 {
                    respawns.push(idx);
                    continue;
                }
            }
            if p.age >= p.life {
                respawns.push(idx);
                continue;
            }

            // Turbulence / curl-like drift
            if s.turbulence > 0.001 {
                let fx = (p.y * swirl_freq + t * 0.75 + p.phase).sin()
                    + 0.5 * (p.x * swirl_freq * 1.7 - t * 0.45).cos();
                let fy = (p.x * swirl_freq - t * 0.65 + p.phase).cos()
                    + 0.5 * (p.y * swirl_freq * 1.4 + t * 0.52).sin();
                let amp = s.turbulence * if motion == MOTION_WANDER { 48.0 } else { 26.0 };
                p.vx += fx * amp * dt;
                p.vy += fy * amp * dt;
            }

            // Motion-specific damping / buoyancy / wander
            match motion {
                MOTION_WANDER => {
                    let wx = (t * (0.9 + 0.6 * p.grain) + p.phase * 1.7).sin() * s.wander * 38.0;
                    let wy = (t * (0.7 + 0.5 * p.grain) + p.phase * 2.3).cos() * s.wander * 32.0;
                    p.vx = (p.vx + wx * dt) * (1.0 - 0.85 * dt).max(0.0);
                    p.vy = (p.vy + wy * dt) * (1.0 - 0.85 * dt).max(0.0);
                }
                MOTION_TUMBLE => {
                    p.vy -= s.lift_strength * 45.0 * dt;
                    p.vx *= (1.0 - 0.55 * dt).max(0.0);
                }
                MOTION_FLUTTER => {
                    let sway = (t * (1.6 + p.grain) + p.phase).sin() * 52.0;
                    p.vx = p.vx * (1.0 - 1.4 * dt).max(0.0) + sway * dt;
                }
                MOTION_FALL => {
                    if p.bounced && s.bounce_end == 1 {
                        p.vy += 420.0 * dt;
                    }
                }
                _ => {
                    p.vx *= (1.0 - 0.25 * dt).max(0.0);
                    p.vy *= (1.0 - 0.25 * dt).max(0.0);
                }
            }

            // Subject silhouette push (frame-to-frame motion delta)
            if let Some(grid) = valid_grid {
                let near_subject = s.depth_placement == 3 || (p.plane - subj_plane).abs() < 0.14;
                if near_subject && self.has_prev_grid && s.subject_knock > 0.01 {
                    let cur = sample_grid(grid, p.x, p.y);
                    let prev = sample_grid(&self.prev_subject_grid, p.x, p.y);
                    let delta = cur - prev;
                    if delta > 0.25 {
                        let (nx, ny) = sample_grid_grad(grid, p.x, p.y);
                        p.vx += nx * delta * 360.0 * s.subject_knock;
                        p.vy += ny * delta * 360.0 * s.subject_knock;
                    }
                }

                // Bounce & Rain splashes
                if near_subject {
                    let cov = sample_grid(grid, p.x, p.y);
                    let prev_cov = sample_grid(grid, p.x - p.vx * dt, p.y - p.vy * dt);
                    if cov > 0.45 && prev_cov <= 0.45 {
                        let (nx, ny) = sample_grid_grad(grid, p.x, p.y);
                        if s.mode == ATMO_RAIN && s.rain_splashes > 0.01 && ny < -0.15 {
                            self.splash_seq = self.splash_seq.wrapping_add(1);
                            let var = 1.0
                                + (rand01(&mut self.rng_state) - 0.5)
                                    * 1.4
                                    * s.splash_variation.clamp(0.0, 1.0);
                            pending_splashes.push(RainSplash {
                                id: self.splash_seq,
                                ox: p.x + nx * s.impact_width * 0.5,
                                oy: p.y + ny * s.impact_width * 0.5,
                                age: 0.0,
                                strength: s.rain_splashes,
                                nx,
                                ny,
                                ivx: p.vx,
                                ivy: p.vy,
                                plane: p.plane,
                                size: (s.splash_size.max(0.5) * var).max(0.4),
                            });
                            respawns.push(idx);
                            continue;
                        } else if s.mode != ATMO_RAIN && s.subject_bounce > 0.01 && !p.bounced {
                            let dot = p.vx * nx + p.vy * ny;
                            if dot < 0.0 {
                                let restitution = 0.35 + 0.5 * s.subject_bounce;
                                p.vx = (p.vx - 2.0 * dot * nx) * restitution;
                                p.vy = (p.vy - 2.0 * dot * ny) * restitution;
                                p.bounced = true;
                                p.bounce_age = 0.0;
                            }
                        }
                    }
                }
            }

            p.x += p.vx * dt;
            p.y += p.vy * dt;
            p.spin += p.spin_vel * dt;

            // Clip/wrap bounds
            let pad = 160.0;
            if s.area_mode == 2 {
                if p.x < bx0 - pad || p.x > bx1 + pad || p.y < by0 - pad || p.y > by1 + pad {
                    respawns.push(idx);
                }
            } else if p.x < -pad || p.x > REF_W + pad || p.y < -pad || p.y > REF_H + pad {
                respawns.push(idx);
            }
        }

        for idx in respawns {
            if can_spawn {
                let id = self.particles[idx].id;
                self.particles[idx] = self.spawn_particle(id, s, valid_grid, false);
            } else {
                self.particles[idx].alive = false;
            }
        }

        // Advance active splashes
        for sp in &mut self.splashes {
            sp.age += dt;
        }
        self.splashes.retain(|sp| sp.age < 0.32);

        for sp in pending_splashes {
            if self.splashes.len() < MAX_SPLASHES {
                self.splashes.push(sp);
            } else {
                let slot = self.splash_cursor % MAX_SPLASHES;
                self.splashes[slot] = sp;
                self.splash_cursor = slot + 1;
            }
        }

        if let Some(grid) = valid_grid {
            self.prev_subject_grid.clear();
            self.prev_subject_grid.extend_from_slice(grid);
            self.has_prev_grid = true;
        } else {
            self.has_prev_grid = false;
        }
    }

    pub fn active_count(&self) -> usize {
        self.particles.iter().filter(|p| p.alive).count()
    }

    pub fn splash_count(&self) -> usize {
        self.splashes.len()
    }

    pub fn export_quads(&self, out: &mut [ParticleVertex], s: &ParticleSettings) -> usize {
        let max_quads = out.len() / 4;
        let corners = [[-1.0f32, -1.0], [1.0, -1.0], [1.0, 1.0], [-1.0, 1.0]];
        let fade_frac = (s.fade_timing / 100.0).clamp(0.32, 0.92);
        let t = self.time_sec as f32;
        let mut written = 0usize;

        for p in &self.particles {
            if !p.alive || written >= max_quads {
                continue;
            }
            let norm_age = (p.age / p.life.max(0.01)).clamp(0.0, 1.0);
            let fade_in = (norm_age / 0.12).min(1.0);
            let fade_out = ((1.0 - norm_age) / (1.0 - fade_frac).max(0.08)).min(1.0);
            let mut op = fade_in * fade_out;
            if p.bounced && s.bounce_end == 0 {
                op *= (1.0 - p.bounce_age / 0.75).clamp(0.0, 1.0);
            }
            if s.area_mode == 2 {
                let bx0 = s.area_x0.min(s.area_x1);
                let bx1 = s.area_x0.max(s.area_x1);
                let by0 = s.area_y0.min(s.area_y1);
                let by1 = s.area_y0.max(s.area_y1);
                let fx = (s.area_feather.clamp(0.0, 1.0) * 0.45 * (bx1 - bx0).max(1.0)).max(2.0);
                let fy = (s.area_feather.clamp(0.0, 1.0) * 0.45 * (by1 - by0).max(1.0)).max(2.0);
                let dx = (p.x - bx0).min(bx1 - p.x);
                let dy = (p.y - by0).min(by1 - p.y);
                op *= (dx / fx).clamp(0.0, 1.0) * (dy / fy).clamp(0.0, 1.0);
            }

            let mut pulse = 1.0;
            if s.blink_enabled && s.blink_rhythm > 0.0 {
                let wave = 0.5 + 0.5 * (t * s.blink_rhythm * 2.4 + p.phase).sin();
                pulse = wave * wave;
            } else if s.pulse > 0.0 {
                let wave = 0.5 + 0.5 * (t * 1.8 + p.phase).sin();
                pulse = 1.0 - s.pulse * 0.65 * (1.0 - wave);
            }

            let heat = (1.0 - norm_age / fade_frac).clamp(0.0, 1.0);
            let bank = (t * 1.5 + p.phase).sin();

            let base = written * 4;
            for (ci, c) in corners.iter().enumerate() {
                out[base + ci] = ParticleVertex {
                    pos: [c[0], c[1], 0.0, 0.0],
                    motion: [p.x, p.y, p.vx, p.vy],
                    identity: [p.sx, p.sy, p.grain, p.plane],
                    state: [op, pulse, bank, p.spin],
                    extra: [p.id as f32, heat, p.sprite_idx, p.shape_var],
                };
            }
            written += 1;
        }
        written
    }

    pub fn export_splashes(&self, out: &mut [SplashVertex]) -> usize {
        let max_quads = out.len() / 4;
        let corners = [[-1.0f32, -1.0], [1.0, -1.0], [1.0, 1.0], [-1.0, 1.0]];
        let mut written = 0usize;
        for sp in &self.splashes {
            if written >= max_quads {
                break;
            }
            let base = written * 4;
            for (ci, c) in corners.iter().enumerate() {
                out[base + ci] = SplashVertex {
                    pos: [c[0], c[1], 0.0, 0.0],
                    origin_age: [sp.ox, sp.oy, sp.age, sp.strength],
                    normal_vel: [sp.nx, sp.ny, sp.ivx, sp.ivy],
                    meta: [sp.id as f32, sp.plane, sp.size, 0.0],
                };
            }
            written += 1;
        }
        written
    }

    pub fn save_link(&self, name: &str) {
        if name.is_empty() {
            return;
        }
        if let Ok(mut map) = registry().lock() {
            map.insert(name.to_owned(), self.clone());
        }
    }

    pub fn load_link(&mut self, name: &str) -> bool {
        if name.is_empty() {
            return false;
        }
        if let Ok(map) = registry().lock() {
            if let Some(saved) = map.get(name) {
                self.particles = saved.particles.clone();
                self.splashes = saved.splashes.clone();
                self.time_sec = saved.time_sec;
                self.rng_state = saved.rng_state;
                return true;
            }
        }
        false
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn all_ten_modes_step_and_export_quads() {
        let mut verts = vec![ParticleVertex::default(); MAX_PARTICLES * 4];
        for mode in 0..10 {
            let s = ParticleSettings {
                mode,
                count: 64,
                ..ParticleSettings::default()
            };
            let mut sys = ParticleSystem::new(42 + mode as u32);
            sys.reset(&s);
            for _ in 0..10 {
                sys.step(&s, 1.0 / 60.0, None);
            }
            let quads = sys.export_quads(&mut verts, &s);
            assert!(quads > 0, "mode {mode} exported 0 quads");
            assert_eq!(quads, sys.active_count());
        }
    }

    #[test]
    fn rain_generates_splashes_on_subject_top_edge() {
        let mut grid = vec![0.0f32; SUBJECT_GRID_W * SUBJECT_GRID_H];
        // Opaque subject block in lower half.
        for y in 20..40 {
            for x in 15..65 {
                grid[y * SUBJECT_GRID_W + x] = 1.0;
            }
        }
        let s = ParticleSettings {
            mode: ATMO_RAIN,
            shape: SHAPE_RAIN_STREAK,
            count: 350,
            fall_speed: 650.0,
            rain_splashes: 1.0,
            depth_placement: 3,
            ..ParticleSettings::default()
        };
        let mut sys = ParticleSystem::new(777);
        sys.reset(&s);
        let mut saw_splash = false;
        for _ in 0..90 {
            sys.step(&s, 1.0 / 60.0, Some(&grid));
            if sys.splash_count() > 0 {
                saw_splash = true;
                break;
            }
        }
        assert!(saw_splash, "expected rain splashes on subject contour");
    }

    #[test]
    fn falling_particles_fill_the_whole_frame() {
        for (mode, fall_speed) in [(ATMO_RAIN, 920.0), (ATMO_SNOW, 115.0), (ATMO_SAKURA, 95.0)] {
            let s = ParticleSettings {
                mode,
                fall_speed,
                count: 600,
                ..ParticleSettings::default()
            };
            let mut sys = ParticleSystem::new(5);
            sys.reset(&s);
            for _ in 0..(40 * 30) {
                sys.step(&s, 1.0 / 30.0, None);
            }
            let mut thirds = [0usize; 3];
            for p in sys.particles.iter().filter(|p| p.y >= 0.0 && p.y < REF_H) {
                thirds[(p.y / REF_H * 3.0) as usize] += 1;
            }
            assert!(
                thirds[2] * 10 > thirds[0] * 7,
                "mode {mode} bunches at the top: {thirds:?}"
            );
        }
    }

    #[test]
    fn subject_bounce_deflects_particles() {
        let mut grid = vec![0.0f32; SUBJECT_GRID_W * SUBJECT_GRID_H];
        for y in 22..40 {
            for x in 10..70 {
                grid[y * SUBJECT_GRID_W + x] = 1.0;
            }
        }
        let s = ParticleSettings {
            mode: ATMO_SNOW,
            count: 160,
            fall_speed: 250.0,
            subject_bounce: 0.9,
            depth_placement: 3,
            ..ParticleSettings::default()
        };
        let mut sys = ParticleSystem::new(99);
        sys.reset(&s);
        let mut bounced = false;
        for _ in 0..120 {
            sys.step(&s, 1.0 / 60.0, Some(&grid));
            if sys.particles.iter().any(|p| p.bounced) {
                bounced = true;
                break;
            }
        }
        assert!(bounced, "expected snow particles to bounce on subject");
    }

    #[test]
    fn one_shot_burst_finishes_cleanly() {
        let s = ParticleSettings {
            mode: ATMO_HEARTS,
            playback_mode: 1,
            burst_duration: 0.3,
            count: 40,
            ..ParticleSettings::default()
        };
        let mut sys = ParticleSystem::new(11);
        sys.trigger_burst();
        for _ in 0..40 {
            sys.step(&s, 1.0 / 60.0, None);
        }
        assert!(!sys.burst_active);
    }

    #[test]
    fn link_registry_roundtrips_state() {
        let s = ParticleSettings {
            mode: ATMO_STARS,
            count: 32,
            ..ParticleSettings::default()
        };
        let mut a = ParticleSystem::new(123);
        a.reset(&s);
        a.step(&s, 0.03, None);
        a.save_link("__test_link_glow");

        let mut b = ParticleSystem::new(456);
        assert!(b.load_link("__test_link_glow"));
        assert_eq!(a.active_count(), b.active_count());
    }

    #[test]
    fn clipped_box_feathers_outside_particles() {
        let s = ParticleSettings {
            mode: ATMO_DUST,
            count: 20,
            area_mode: 2,
            area_x0: 400.0,
            area_y0: 200.0,
            area_x1: 800.0,
            area_y1: 600.0,
            area_feather: 0.4,
            ..ParticleSettings::default()
        };
        let mut sys = ParticleSystem::new(321);
        sys.reset(&s);
        // Push particle 0 outside box and particle 1 dead-center inside box.
        sys.particles[0].x = 100.0;
        sys.particles[0].y = 400.0;
        sys.particles[0].age = sys.particles[0].life * 0.5;
        sys.particles[1].x = 600.0;
        sys.particles[1].y = 400.0;
        sys.particles[1].age = sys.particles[1].life * 0.5;
        let mut verts = vec![ParticleVertex::default(); 20 * 4];
        let q = sys.export_quads(&mut verts, &s);
        assert_eq!(q, 20);
        assert_eq!(
            verts[0].state[0], 0.0,
            "outside particle must be faded to 0"
        );
        assert!(verts[4].state[0] > 0.5, "center particle must stay visible");
    }
}
