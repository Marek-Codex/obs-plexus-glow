//! Deterministic procedural Bezier branch & 4-depth-layer foliage canopy mesh generator.
//! Points are emitted with 16-byte stride (`[f32; 4]`) matching libobs `struct vec3`.

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct CanopyParams {
    pub coverage: f32,
    pub curve: f32,
    pub forks: f32,
    pub clumping: f32,
    pub leaf_size: f32,
    pub seed: u32,
}

#[derive(Debug, Clone)]
pub struct CanopyMesh {
    /// 4 floats per vertex `(x, y, 0, 0)` — 16-byte stride for `libobs` `struct vec3`.
    pub points: Vec<[f32; 4]>,
    /// `(local_u, local_v, depth_layer_0_3, is_leaf_flag)`
    pub shape: Vec<[f32; 4]>,
    /// `(stem_pivot_x, stem_pivot_y, flutter_phase, 0)`
    pub motion: Vec<[f32; 4]>,
    /// Triangle indices (`0,1,2, 0,2,3` per quad)
    pub indices: Vec<u32>,
    pub leaf_count: u32,
}

struct Rng {
    state: u32,
}

impl Rng {
    fn new(seed: u32) -> Self {
        Self { state: seed }
    }

    fn next_f64(&mut self) -> f64 {
        self.state = self.state.wrapping_add(0x6D2B_79F5);
        let mut t = self.state;
        t = (t ^ (t >> 15)).wrapping_mul(t | 1);
        t ^= t.wrapping_add((t ^ (t >> 7)).wrapping_mul(t | 61));
        ((t ^ (t >> 14)) as f64) / 4_294_967_296.0
    }
}

#[derive(Clone, Copy)]
struct Pt {
    x: f64,
    y: f64,
}

pub fn canopy_shuffle_seed(seed: u32) -> u32 {
    seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223) & 0x7FFF_FFFF
}

pub fn canopy_preset(preset_id: i32) -> (CanopyParams, f32, f32, f32, f32) {
    match preset_id {
        // (coverage, curve, forks, clumping, leaf_size, seed), softness, depth, scale, rotation
        1 => (
            CanopyParams {
                coverage: 0.65,
                curve: 0.55,
                forks: 0.50,
                clumping: 0.55,
                leaf_size: 1.00,
                seed: 43,
            },
            0.40,
            0.65,
            1.00,
            0.0,
        ),
        2 => (
            CanopyParams {
                coverage: 0.62,
                curve: 0.42,
                forks: 0.76,
                clumping: 0.28,
                leaf_size: 0.70,
                seed: 73,
            },
            0.23,
            0.65,
            0.85,
            0.0,
        ),
        3 => (
            CanopyParams {
                coverage: 0.77,
                curve: 0.64,
                forks: 0.40,
                clumping: 0.70,
                leaf_size: 1.32,
                seed: 109,
            },
            0.40,
            0.75,
            1.15,
            0.0,
        ),
        4 => (
            CanopyParams {
                coverage: 0.40,
                curve: 0.85,
                forks: 0.35,
                clumping: 0.40,
                leaf_size: 0.95,
                seed: 211,
            },
            0.22,
            0.50,
            1.12,
            0.0,
        ),
        5 => (
            CanopyParams {
                coverage: 0.87,
                curve: 0.72,
                forks: 0.70,
                clumping: 0.48,
                leaf_size: 0.92,
                seed: 317,
            },
            0.50,
            1.00,
            0.90,
            0.0,
        ),
        _ => (
            CanopyParams {
                coverage: 0.49,
                curve: 0.72,
                forks: 0.70,
                clumping: 0.77,
                leaf_size: 1.49,
                seed: 1_114_847_375,
            },
            0.42,
            0.60,
            0.90,
            119.0,
        ),
    }
}

struct Builder {
    mesh: CanopyMesh,
    coverage: f64,
    curve: f64,
    forks: f64,
    clumping: f64,
    leaf_size: f64,
    seed: u32,
}

impl Builder {
    fn rng(&self, id: u32) -> Rng {
        Rng::new(
            self.seed
                .wrapping_mul(92_821)
                .wrapping_add(id.wrapping_mul(68_917)),
        )
    }

    #[allow(clippy::too_many_arguments)]
    fn push_vertex(
        &mut self,
        x: f64,
        y: f64,
        u: f64,
        v: f64,
        layer: i32,
        leaf: bool,
        pivot: Pt,
        phase: f64,
    ) {
        self.mesh
            .points
            .push([(x / 1024.0) as f32, (y / 1024.0) as f32, 0.0, 0.0]);
        self.mesh.shape.push([
            u as f32,
            v as f32,
            layer as f32,
            if leaf { 1.0 } else { 0.0 },
        ]);
        self.mesh.motion.push([
            (pivot.x / 1024.0) as f32,
            (pivot.y / 1024.0) as f32,
            phase as f32,
            0.0,
        ]);
    }

    fn push_quad(&mut self, p: [Pt; 4], layer: i32, leaf: bool, pivot: Pt, phase: f64) {
        // Hard safety cap so extreme settings can never stall GPU uploads.
        if self.mesh.points.len() > 60_000 {
            return;
        }
        let mut minx = p[0].x;
        let mut maxx = p[0].x;
        let mut miny = p[0].y;
        let mut maxy = p[0].y;
        for pt in p {
            minx = minx.min(pt.x);
            maxx = maxx.max(pt.x);
            miny = miny.min(pt.y);
            maxy = maxy.max(pt.y);
        }
        if maxx < -256.0 || maxy < -256.0 || minx > 1280.0 || miny > 1280.0 {
            return;
        }
        let base = self.mesh.points.len() as u32;
        let uvs = [[-1.0, -1.0], [1.0, -1.0], [1.0, 1.0], [-1.0, 1.0]];
        for i in 0..4 {
            self.push_vertex(
                p[i].x, p[i].y, uvs[i][0], uvs[i][1], layer, leaf, pivot, phase,
            );
        }
        for idx in [0u32, 1, 2, 0, 2, 3] {
            self.mesh.indices.push(base + idx);
        }
        if leaf {
            self.mesh.leaf_count += 1;
        }
    }

    fn stem(&mut self, a: Pt, b: Pt, wa: f64, wb: f64, layer: i32) {
        let len = (b.x - a.x).hypot(b.y - a.y);
        if len < 0.5 {
            return;
        }
        let nx = -(b.y - a.y) / len * 0.5;
        let ny = (b.x - a.x) / len * 0.5;
        self.push_quad(
            [
                Pt {
                    x: a.x + nx * wa,
                    y: a.y + ny * wa,
                },
                Pt {
                    x: b.x + nx * wb,
                    y: b.y + ny * wb,
                },
                Pt {
                    x: b.x - nx * wb,
                    y: b.y - ny * wb,
                },
                Pt {
                    x: a.x - nx * wa,
                    y: a.y - ny * wa,
                },
            ],
            layer,
            false,
            a,
            0.0,
        );
    }

    fn leaf(&mut self, p: Pt, angle: f64, length: f64, width_ratio: f64, layer: i32, phase: f64) {
        if length < 2.0 {
            return;
        }
        let (sa, ca) = angle.sin_cos();
        let w = length * width_ratio * 0.5;
        let at = |lx: f64, ly: f64| Pt {
            x: p.x + lx * ca - ly * sa,
            y: p.y + lx * sa + ly * ca,
        };
        self.push_quad(
            [at(0.0, -w), at(length, -w), at(length, w), at(0.0, w)],
            layer,
            true,
            p,
            phase,
        );
    }

    #[allow(clippy::too_many_arguments)]
    fn branch(
        &mut self,
        x: f64,
        y: f64,
        angle: f64,
        length: f64,
        width: f64,
        order: i32,
        id: u32,
        layer: i32,
    ) {
        if length < 10.0 || order > 3 || self.mesh.points.len() > 56_000 {
            return;
        }
        let mut r = self.rng(id);
        let bend = (r.next_f64() - 0.5) * self.curve * 1.65;
        let cx = x + angle.cos() * length * 0.52;
        let cy = y + angle.sin() * length * 0.52;
        let ex = x + (angle + bend).cos() * length;
        let ey = y + (angle + bend).sin() * length;
        let pt_at = |t: f64| {
            let s = 1.0 - t;
            Pt {
                x: s * s * x + 2.0 * s * t * cx + t * t * ex,
                y: s * s * y + 2.0 * s * t * cy + t * t * ey,
            }
        };

        let segs = if order == 0 { 5 } else { 3 };
        let mut prev = pt_at(0.0);
        for s in 1..=segs {
            let t = s as f64 / segs as f64;
            let cur = pt_at(t);
            let wa = width * (1.0 - (s - 1) as f64 / segs as f64 * 0.48);
            let wb = width * (1.0 - t * 0.48);
            self.stem(prev, cur, wa, wb, layer);
            prev = cur;
        }

        // Spawn leaf clusters along secondary/terminal twigs.
        if order >= 1 {
            let leaf_clusters = (2.0 + self.coverage * 5.0 + self.clumping * 3.0) as usize;
            for i in 0..leaf_clusters {
                let frac = 0.2 + 0.8 * (i as f64 + r.next_f64() * 0.4) / leaf_clusters as f64;
                let base = pt_at(frac.min(1.0));
                let spread = (1.0 - self.clumping * 0.55) * 34.0 + 10.0;
                let count = 2 + (r.next_f64() * (2.0 + self.coverage * 3.0)) as usize;
                for _ in 0..count {
                    let ox = (r.next_f64() - 0.5) * spread * 2.0;
                    let oy = (r.next_f64() - 0.5) * spread * 2.0;
                    let la = angle + bend * frac + (r.next_f64() - 0.5) * 2.6;
                    let l_len = (24.0 + r.next_f64() * 28.0)
                        * self.leaf_size
                        * (0.65 + 0.35 * self.coverage);
                    let l_wid = 0.42 + r.next_f64() * 0.26;
                    let phase = r.next_f64() * std::f64::consts::TAU;
                    self.leaf(
                        Pt {
                            x: base.x + ox,
                            y: base.y + oy,
                        },
                        la,
                        l_len,
                        l_wid,
                        layer,
                        phase,
                    );
                }
            }
        }

        // Fork child branches.
        let child_count = 1
            + if r.next_f64() < self.forks { 1 } else { 0 }
            + if order < 2 && r.next_f64() < self.forks * 0.55 {
                1
            } else {
                0
            };
        for c in 0..child_count {
            let t = 0.42 + 0.56 * r.next_f64();
            let start = pt_at(t);
            let side = if c % 2 == 0 { 1.0 } else { -1.0 };
            let child_angle = angle + bend * t + side * (0.38 + r.next_f64() * 0.58);
            let child_len = length * (0.56 + r.next_f64() * 0.24);
            let child_w = width * 0.62;
            let child_id = id.wrapping_mul(31).wrapping_add(c as u32 + 17);
            self.branch(
                start.x,
                start.y,
                child_angle,
                child_len,
                child_w,
                order + 1,
                child_id,
                layer,
            );
        }
    }
}

pub fn generate_canopy(params: &CanopyParams) -> CanopyMesh {
    let cov = params.coverage.clamp(0.0, 1.0) as f64;
    let mut b = Builder {
        mesh: CanopyMesh {
            points: Vec::with_capacity(4096),
            shape: Vec::with_capacity(4096),
            motion: Vec::with_capacity(4096),
            indices: Vec::with_capacity(6144),
            leaf_count: 0,
        },
        coverage: cov,
        curve: params.curve.clamp(0.0, 1.0) as f64,
        forks: params.forks.clamp(0.0, 1.0) as f64,
        clumping: params.clumping.clamp(0.0, 1.0) as f64,
        leaf_size: params.leaf_size.clamp(0.5, 1.5) as f64,
        seed: params.seed,
    };

    if cov <= 0.005 {
        return b.mesh;
    }

    // 4 depth layers anchored along left/top canopy rim so shadows sweep organically across scene.
    let trunks_per_layer = if cov > 0.6 { 3 } else { 2 };
    for layer in 0..4 {
        let mut r = b.rng(1000 + layer as u32 * 97);
        for t in 0..trunks_per_layer {
            let sx = -40.0 + r.next_f64() * 140.0;
            let sy =
                40.0 + (t as f64 / trunks_per_layer as f64) * 900.0 + (r.next_f64() - 0.5) * 140.0;
            let angle = -0.35 + r.next_f64() * 0.7;
            let length = 360.0 + r.next_f64() * 260.0 * (0.7 + 0.3 * cov);
            let width = 10.0 + r.next_f64() * 8.0;
            let id = (layer as u32 + 1) * 503 + (t as u32 + 1) * 71;
            b.branch(sx, sy, angle, length, width, 0, id, layer);
        }
    }

    b.mesh
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn canopy_is_deterministic_for_same_seed() {
        let (p, ..) = canopy_preset(0);
        let m1 = generate_canopy(&p);
        let m2 = generate_canopy(&p);
        assert_eq!(m1.points.len(), m2.points.len());
        assert_eq!(m1.indices.len(), m2.indices.len());
        assert!(m1.leaf_count > 100);
        assert_eq!(m1.indices.len() * 2, m1.points.len() * 3);
    }

    #[test]
    fn all_six_canopy_presets_generate_valid_meshes() {
        for id in 0..6 {
            let (p, ..) = canopy_preset(id);
            let m = generate_canopy(&p);
            assert!(!m.points.is_empty(), "preset {id} empty");
            assert_eq!(m.points.len(), m.shape.len());
            assert_eq!(m.points.len(), m.motion.len());
            for &idx in &m.indices {
                assert!((idx as usize) < m.points.len());
            }
        }
    }

    #[test]
    fn zero_coverage_produces_empty_mesh() {
        let m = generate_canopy(&CanopyParams {
            coverage: 0.0,
            curve: 0.5,
            forks: 0.5,
            clumping: 0.5,
            leaf_size: 1.0,
            seed: 42,
        });
        assert!(m.points.is_empty());
        assert!(m.indices.is_empty());
    }
}
