//! Perceptual color math (IEC 61966-2-1 sRGB, OKLab, gamut fitting),
//! rational tone curves, and asymmetric temporal reactive smoothing.

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct LinearRgb {
    pub r: f32,
    pub g: f32,
    pub b: f32,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Oklab {
    pub l: f32,
    pub a: f32,
    pub b: f32,
}

#[inline]
pub fn srgb_decode_ch(v: f32) -> f32 {
    let x = v.max(0.0);
    if x <= 0.04045 {
        x / 12.92
    } else {
        ((x + 0.055) / 1.055).powf(2.4)
    }
}

#[inline]
pub fn srgb_encode_ch(v: f32) -> f32 {
    let x = v.clamp(0.0, 1.0);
    if x <= 0.003_130_8 {
        x * 12.92
    } else {
        1.055 * x.powf(1.0 / 2.4) - 0.055
    }
}

#[inline]
pub fn srgb_to_linear(rgb: [f32; 3]) -> LinearRgb {
    LinearRgb {
        r: srgb_decode_ch(rgb[0]),
        g: srgb_decode_ch(rgb[1]),
        b: srgb_decode_ch(rgb[2]),
    }
}

#[inline]
pub fn linear_to_srgb(c: LinearRgb) -> [f32; 3] {
    [
        srgb_encode_ch(c.r),
        srgb_encode_ch(c.g),
        srgb_encode_ch(c.b),
    ]
}

#[inline]
pub fn linear_to_oklab(c: LinearRgb) -> Oklab {
    // Matrices by Björn Ottosson (public domain)
    let l = (0.412_221_46 * c.r + 0.536_332_55 * c.g + 0.051_445_995 * c.b).cbrt();
    let m = (0.211_903_5 * c.r + 0.680_699_5 * c.g + 0.107_396_96 * c.b).cbrt();
    let s = (0.088_302_46 * c.r + 0.281_718_85 * c.g + 0.629_978_7 * c.b).cbrt();
    Oklab {
        l: 0.210_454_26 * l + 0.793_617_8 * m - 0.004_072_047 * s,
        a: 1.977_998_5 * l - 2.428_592_2 * m + 0.450_593_7 * s,
        b: 0.025_904_037 * l + 0.782_771_77 * m - 0.808_675_77 * s,
    }
}

#[inline]
pub fn oklab_to_linear(c: Oklab) -> LinearRgb {
    let l_ = c.l + 0.396_337_78 * c.a + 0.215_803_76 * c.b;
    let m_ = c.l - 0.105_561_346 * c.a - 0.063_854_17 * c.b;
    let s_ = c.l - 0.089_484_18 * c.a - 1.291_485_5 * c.b;
    let l = l_ * l_ * l_;
    let m = m_ * m_ * m_;
    let s = s_ * s_ * s_;
    LinearRgb {
        r: 4.076_741_7 * l - 3.307_711_6 * m + 0.230_969_94 * s,
        g: -1.268_438 * l + 2.609_757_4 * m - 0.341_319_38 * s,
        b: -0.004_196_086_3 * l - 0.703_418_6 * m + 1.707_614_7 * s,
    }
}

#[inline]
fn in_srgb_gamut(c: LinearRgb) -> bool {
    c.r.min(c.g).min(c.b) >= -1e-6 && c.r.max(c.g).max(c.b) <= 1.0 + 1e-6
}

/// Preserves perceptual lightness and hue while reducing chroma to fit [0, 1] linear sRGB.
pub fn fit_oklab_gamut(c: Oklab) -> LinearRgb {
    let direct = oklab_to_linear(c);
    if in_srgb_gamut(direct) {
        return LinearRgb {
            r: direct.r.clamp(0.0, 1.0),
            g: direct.g.clamp(0.0, 1.0),
            b: direct.b.clamp(0.0, 1.0),
        };
    }
    let mut lo = 0.0f32;
    let mut hi = 1.0f32;
    for _ in 0..12 {
        let mid = 0.5 * (lo + hi);
        let test = oklab_to_linear(Oklab {
            l: c.l,
            a: c.a * mid,
            b: c.b * mid,
        });
        if in_srgb_gamut(test) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    let fitted = oklab_to_linear(Oklab {
        l: c.l,
        a: c.a * lo,
        b: c.b * lo,
    });
    LinearRgb {
        r: fitted.r.clamp(0.0, 1.0),
        g: fitted.g.clamp(0.0, 1.0),
        b: fitted.b.clamp(0.0, 1.0),
    }
}

pub fn oklab_lerp_rgba(a: [f32; 4], b: [f32; 4], t: f32) -> [f32; 4] {
    let t = t.clamp(0.0, 1.0);
    if t <= 0.0 {
        return a;
    }
    if t >= 1.0 {
        return b;
    }
    let la = linear_to_oklab(srgb_to_linear([a[0], a[1], a[2]]));
    let lb = linear_to_oklab(srgb_to_linear([b[0], b[1], b[2]]));
    let mixed = fit_oklab_gamut(Oklab {
        l: la.l + (lb.l - la.l) * t,
        a: la.a + (lb.a - la.a) * t,
        b: la.b + (lb.b - la.b) * t,
    });
    let srgb = linear_to_srgb(mixed);
    [srgb[0], srgb[1], srgb[2], a[3] + (b[3] - a[3]) * t]
}

/// Converts correlated color temperature (2000K..12000K) plus green/magenta tint (-1..1)
/// into peak-normalized sRGB [0, 1] using Tanner Helland's Planckian locus approximation.
pub fn kelvin_to_srgb(kelvin: f32, tint_gm: f32) -> [f32; 3] {
    let k = if kelvin.is_finite() {
        kelvin.clamp(2_000.0, 12_000.0)
    } else {
        5_600.0
    };
    let t = k / 100.0;

    let r = if t <= 66.0 {
        255.0
    } else {
        329.698_73 * (t - 60.0).powf(-0.133_204_76)
    };
    let g = if t <= 66.0 {
        99.470_8 * t.ln() - 161.119_57
    } else {
        288.122_16 * (t - 60.0).powf(-0.075_514_85)
    };
    let b = if t >= 66.0 {
        255.0
    } else if t <= 19.0 {
        0.0
    } else {
        138.517_73 * (t - 10.0).ln() - 305.044_8
    };

    let tint = tint_gm.clamp(-1.0, 1.0);
    // Negative tint shifts green, positive shifts magenta (reduces green / boosts R&B).
    let g_scale = 1.0 - tint * 0.22;
    let rb_scale = 1.0 + tint.max(0.0) * 0.14;
    let mut out = [
        (r / 255.0).clamp(0.0, 1.0) * rb_scale,
        (g / 255.0).clamp(0.0, 1.0) * g_scale,
        (b / 255.0).clamp(0.0, 1.0) * rb_scale,
    ];
    let peak = out[0].max(out[1]).max(out[2]).max(1e-4);
    if peak > 1.0 {
        out[0] /= peak;
        out[1] /= peak;
        out[2] /= peak;
    }
    [
        out[0].clamp(0.0, 1.0),
        out[1].clamp(0.0, 1.0),
        out[2].clamp(0.0, 1.0),
    ]
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct ToneInput {
    pub global_exposure_ev: f32,
    pub subject_exposure_ev: f32,
    pub background_exposure_ev: f32,
    pub brightness: f32,
    pub contrast: f32,
    pub saturation: f32,
    pub vibrance: f32,
    pub tint_r: f32,
    pub tint_g: f32,
    pub tint_b: f32,
    pub has_subject: bool,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct ToneUniforms {
    pub brightness_curve: [f32; 4],
    pub contrast_curve: [f32; 4],
    pub darken_response: [f32; 2],
    pub tint_low: [f32; 3],
    pub tint_rise: [f32; 3],
    pub global_gain: f32,
    pub subject_gain: f32,
    pub background_gain: f32,
    pub saturation_gain: f32,
    pub vibrance: f32,
    pub brightness: f32,
    pub contrast: f32,
    pub is_white_tint: bool,
    pub is_neutral: bool,
}

pub fn build_tone_uniforms(input: &ToneInput) -> ToneUniforms {
    let global_ev = if input.global_exposure_ev.is_finite() {
        input.global_exposure_ev.clamp(-3.0, 3.0)
    } else {
        0.0
    };
    let subj_ev = if input.subject_exposure_ev.is_finite() && input.has_subject {
        input.subject_exposure_ev.clamp(-3.0, 3.0)
    } else {
        0.0
    };
    let bg_ev = if input.background_exposure_ev.is_finite() && input.has_subject {
        input.background_exposure_ev.clamp(-3.0, 3.0)
    } else {
        0.0
    };

    let b = input.brightness.clamp(-1.0, 1.0);
    let c = input.contrast.clamp(-1.0, 1.0);
    let sat = (1.0 + input.saturation.clamp(-1.0, 1.0)).clamp(0.0, 2.0);
    let vib = input.vibrance.clamp(-1.0, 1.0);

    let tr = input.tint_r.clamp(0.0, 1.0);
    let tg = input.tint_g.clamp(0.0, 1.0);
    let tb = input.tint_b.clamp(0.0, 1.0);
    let is_white_tint = tr >= 0.999 && tg >= 0.999 && tb >= 0.999;

    // Smooth monotonic rational delta curve:
    // brightness > 0 lifts midtones gently while pinning 0 -> 0 and 1 -> 1.
    let b_pos = b.max(0.0);
    let b_amt = 0.58 * b_pos;
    // delta(x) = b_amt * x * (1 - x) * (1 - 0.18 * x) = b_amt * (x - 1.18 x^2 + 0.18 x^3)
    let brightness_curve = [0.0, b_amt, -1.18 * b_amt, 0.18 * b_amt];

    // Negative brightness scales smoothly with slight toe lift preservation.
    let b_neg = (-b).max(0.0);
    let darken_response = [-0.14 * b_neg, 0.08 * b_neg];

    // Rational S-curve contrast: zero at x = 0, 0.5, 1.
    // delta(x) = k * x * (1 - x) * (x - 0.5) = k * (-0.5 x + 1.5 x^2 - x^3)
    let k = if c >= 0.0 { 0.85 * c } else { 0.72 * c };
    let contrast_curve = [0.0, -0.5 * k, 1.5 * k, -k];

    // Tint attenuation in linear space (white = exact 1.0 identity).
    let tint_low = [srgb_decode_ch(tr), srgb_decode_ch(tg), srgb_decode_ch(tb)];
    let tint_rise = [
        0.5 * tint_low[0] + 0.5 * (1.0 - tint_low[0]).min(0.18),
        0.5 * tint_low[1] + 0.5 * (1.0 - tint_low[1]).min(0.18),
        0.5 * tint_low[2] + 0.5 * (1.0 - tint_low[2]).min(0.18),
    ];

    let is_neutral = global_ev.abs() < 1e-4
        && subj_ev.abs() < 1e-4
        && bg_ev.abs() < 1e-4
        && b.abs() < 1e-4
        && c.abs() < 1e-4
        && (sat - 1.0).abs() < 1e-4
        && vib.abs() < 1e-4
        && is_white_tint;

    ToneUniforms {
        brightness_curve,
        contrast_curve,
        darken_response,
        tint_low,
        tint_rise,
        global_gain: global_ev.exp2(),
        subject_gain: subj_ev.exp2(),
        background_gain: bg_ev.exp2(),
        saturation_gain: sat,
        vibrance: vib,
        brightness: b,
        contrast: c,
        is_white_tint,
        is_neutral,
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct ReactiveParams {
    pub dt_sec: f32,
    pub smoothing_0_100: f32,
    pub audio_rms: f32,
    pub audio_peak: f32,
    pub audio_bass: f32,
    pub audio_mid: f32,
    pub audio_treble: f32,
    pub audio_beat: f32,
    pub audio_gain: f32,
    pub band_mode: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct ReactiveTiming {
    pub attack_alpha: f32,
    pub release_alpha: f32,
    pub exposure_up_alpha: f32,
    pub exposure_down_alpha: f32,
    pub audio_boost: f32,
    pub rim_audio_boost: f32,
    pub ambilight_audio_boost: f32,
    pub atmo_audio_boost: f32,
    pub audio_flash: f32,
}

pub fn compute_reactive_timing(params: &ReactiveParams) -> ReactiveTiming {
    let dt = params.dt_sec.clamp(0.0, 0.1);
    let s = (params.smoothing_0_100 / 100.0).clamp(0.0, 1.0);

    let (attack_alpha, release_alpha, exp_up, exp_down) = if s <= 1e-4 {
        (1.0, 1.0, 1.0, 1.0)
    } else {
        // Asymmetric smoothing: flashes react quickly, fade-downs settle smoothly.
        let scale = (s * s * 1.45 + s * 0.35).max(0.02);
        let tau_attack = 0.025 * scale + 0.008;
        let tau_release = 0.14 * scale + 0.02;
        let tau_exp_up = 0.25 * scale.sqrt();
        let tau_exp_down = 0.60 * scale.sqrt();
        (
            1.0 - (-dt / tau_attack).exp(),
            1.0 - (-dt / tau_release).exp(),
            1.0 - (-dt / tau_exp_up).exp(),
            1.0 - (-dt / tau_exp_down).exp(),
        )
    };

    let gain = params.audio_gain.clamp(0.0, 4.0);
    let rms = (params.audio_rms.max(0.0) * gain).min(2.5);
    let bass = (params.audio_bass.max(0.0) * gain * 1.6).min(2.5);
    let mid = (params.audio_mid.max(0.0) * gain * 1.6).min(2.5);
    let treble = (params.audio_treble.max(0.0) * gain * 2.0).min(2.5);
    let peak = (params.audio_peak.max(0.0) * gain).min(3.0);
    let beat = params.audio_beat.clamp(0.0, 1.0) * (gain > 0.001) as i32 as f32;

    let (audio_boost, rim_audio_boost, ambilight_audio_boost, atmo_audio_boost) =
        match params.band_mode {
            1 => {
                let b = 1.0 + bass * 1.25;
                (b, b, b, b)
            }
            2 => {
                let b = 1.0 + mid * 1.25;
                (b, b, b, b)
            }
            3 => {
                let b = 1.0 + treble * 1.25;
                (b, b, b, b)
            }
            4 => (
                // Multi-Band Studio Split: Bass -> Glow/Light, Mid -> Ambilight, Treble -> Rim & Particles
                1.0 + bass * 1.30,
                1.0 + treble * 1.35,
                1.0 + mid * 1.20,
                1.0 + treble * 1.40,
            ),
            _ => {
                let b = 1.0 + rms * 1.25;
                (b, b, b, b)
            }
        };

    let peak_flash = ((peak - 0.18).max(0.0) * 1.6).clamp(0.0, 1.0);
    let audio_flash = peak_flash.max(beat * gain.min(1.5) * 0.85).clamp(0.0, 1.0);

    ReactiveTiming {
        attack_alpha: attack_alpha.clamp(0.0, 1.0),
        release_alpha: release_alpha.clamp(0.0, 1.0),
        exposure_up_alpha: exp_up.clamp(0.0, 1.0),
        exposure_down_alpha: exp_down.clamp(0.0, 1.0),
        audio_boost,
        rim_audio_boost,
        ambilight_audio_boost,
        atmo_audio_boost,
        audio_flash,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn srgb_roundtrip_is_accurate() {
        for i in 0..=100 {
            let v = i as f32 / 100.0;
            let back = srgb_encode_ch(srgb_decode_ch(v));
            assert!((v - back).abs() < 1e-4, "v={v}, back={back}");
        }
    }

    #[test]
    fn oklab_roundtrip_preserves_colors() {
        let samples = [
            [1.0, 0.0, 0.0],
            [0.0, 1.0, 0.0],
            [0.0, 0.0, 1.0],
            [0.235, 0.627, 1.0], // Plexus cyan #3CA0FF
            [0.5, 0.5, 0.5],
        ];
        for s in samples {
            let lin = srgb_to_linear(s);
            let lab = linear_to_oklab(lin);
            let back = linear_to_srgb(oklab_to_linear(lab));
            for ch in 0..3 {
                assert!((s[ch] - back[ch]).abs() < 1e-3, "s={s:?} back={back:?}");
            }
        }
    }

    #[test]
    fn gamut_fit_clamps_out_of_gamut_chroma() {
        let wild = Oklab {
            l: 0.7,
            a: 0.8,
            b: -0.7,
        };
        let fitted = fit_oklab_gamut(wild);
        assert!(fitted.r >= 0.0 && fitted.r <= 1.0);
        assert!(fitted.g >= 0.0 && fitted.g <= 1.0);
        assert!(fitted.b >= 0.0 && fitted.b <= 1.0);
    }

    #[test]
    fn oklab_lerp_midpoint_stays_vivid() {
        let mid = oklab_lerp_rgba([1.0, 0.0, 0.0, 1.0], [0.0, 0.6, 1.0, 1.0], 0.5);
        assert!(mid[3] == 1.0);
        let luma = 0.2126 * mid[0] + 0.7152 * mid[1] + 0.0722 * mid[2];
        assert!(luma > 0.35 && mid.iter().take(3).any(|&c| c > 0.5));
    }

    #[test]
    fn tone_model_is_neutral_at_defaults() {
        let u = build_tone_uniforms(&ToneInput {
            global_exposure_ev: 0.0,
            subject_exposure_ev: 0.0,
            background_exposure_ev: 0.0,
            brightness: 0.0,
            contrast: 0.0,
            saturation: 0.0,
            vibrance: 0.0,
            tint_r: 1.0,
            tint_g: 1.0,
            tint_b: 1.0,
            has_subject: true,
        });
        assert!(u.is_neutral);
        assert!(u.is_white_tint);
        assert_eq!(u.global_gain, 1.0);
        assert_eq!(u.saturation_gain, 1.0);
    }

    #[test]
    fn tone_model_brightness_curve_is_monotonic_and_pinned() {
        let u = build_tone_uniforms(&ToneInput {
            global_exposure_ev: 0.0,
            subject_exposure_ev: 0.0,
            background_exposure_ev: 0.0,
            brightness: 0.8,
            contrast: 0.0,
            saturation: 0.0,
            vibrance: 0.0,
            tint_r: 1.0,
            tint_g: 1.0,
            tint_b: 1.0,
            has_subject: false,
        });
        let eval = |x: f32| -> f32 {
            let c = u.brightness_curve;
            let d = ((c[3] * x + c[2]) * x + c[1]) * x + c[0];
            (x + d / (1.0 + 0.5 * x * (1.0 - x))).clamp(0.0, 1.0)
        };
        assert!((eval(0.0)).abs() < 1e-5);
        assert!((eval(1.0) - 1.0).abs() < 1e-5);
        assert!(eval(0.5) > 0.5);
        let mut prev = 0.0;
        for i in 1..=50 {
            let cur = eval(i as f32 / 50.0);
            assert!(cur >= prev);
            prev = cur;
        }
    }

    #[test]
    fn reactive_timing_attack_faster_than_release() {
        let t = compute_reactive_timing(&ReactiveParams {
            dt_sec: 1.0 / 60.0,
            smoothing_0_100: 50.0,
            audio_rms: 0.4,
            audio_peak: 0.8,
            audio_bass: 0.5,
            audio_mid: 0.2,
            audio_treble: 0.1,
            audio_beat: 0.6,
            audio_gain: 1.0,
            band_mode: 4,
        });
        assert!(t.attack_alpha > t.release_alpha);
        assert!(t.exposure_up_alpha > t.exposure_down_alpha);
        assert!(t.audio_boost > t.rim_audio_boost);
        assert!(t.ambilight_audio_boost > 1.0);
        assert!(t.audio_flash > 0.0);
    }

    #[test]
    fn kelvin_2700_is_warm_and_9000_is_cool() {
        let warm = kelvin_to_srgb(2_700.0, 0.0);
        let cool = kelvin_to_srgb(9_000.0, 0.0);
        assert!(warm[0] > warm[2], "warm={warm:?}");
        assert!(cool[2] > cool[0], "cool={cool:?}");
    }
}
