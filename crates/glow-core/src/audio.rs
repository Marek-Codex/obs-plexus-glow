//! Zero-dependency 3-band Butterworth audio crossover & beat onset detector.
//!
//! Splits mono PCM f32 frames into Bass (< 180 Hz), Mid (180..2200 Hz), and
//! Treble (> 2200 Hz) using paired 2nd-order lowpass/highpass biquads plus a
//! fast onset detector with a 90 ms refractory window.

use std::f32::consts::PI;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct AudioBands {
    pub rms: f32,
    pub peak: f32,
    pub bass: f32,
    pub mid: f32,
    pub treble: f32,
    pub beat: f32,
}

#[derive(Debug, Clone, Copy, Default)]
struct Biquad {
    b0: f32,
    b1: f32,
    b2: f32,
    a1: f32,
    a2: f32,
    z1: f32,
    z2: f32,
}

impl Biquad {
    fn lowpass(freq_hz: f32, sample_rate: f32, q: f32) -> Self {
        let sr = sample_rate.max(8_000.0);
        let f = freq_hz.clamp(20.0, sr * 0.45);
        let w0 = 2.0 * PI * f / sr;
        let cos_w0 = w0.cos();
        let alpha = w0.sin() / (2.0 * q.max(0.1));
        let a0 = 1.0 + alpha;
        Self {
            b0: ((1.0 - cos_w0) * 0.5) / a0,
            b1: (1.0 - cos_w0) / a0,
            b2: ((1.0 - cos_w0) * 0.5) / a0,
            a1: (-2.0 * cos_w0) / a0,
            a2: (1.0 - alpha) / a0,
            z1: 0.0,
            z2: 0.0,
        }
    }

    fn highpass(freq_hz: f32, sample_rate: f32, q: f32) -> Self {
        let sr = sample_rate.max(8_000.0);
        let f = freq_hz.clamp(20.0, sr * 0.45);
        let w0 = 2.0 * PI * f / sr;
        let cos_w0 = w0.cos();
        let alpha = w0.sin() / (2.0 * q.max(0.1));
        let a0 = 1.0 + alpha;
        Self {
            b0: ((1.0 + cos_w0) * 0.5) / a0,
            b1: -(1.0 + cos_w0) / a0,
            b2: ((1.0 + cos_w0) * 0.5) / a0,
            a1: (-2.0 * cos_w0) / a0,
            a2: (1.0 - alpha) / a0,
            z1: 0.0,
            z2: 0.0,
        }
    }

    #[inline]
    fn process(&mut self, x: f32) -> f32 {
        let y = self.b0 * x + self.z1;
        self.z1 = self.b1 * x - self.a1 * y + self.z2;
        self.z2 = self.b2 * x - self.a2 * y;
        y
    }

    fn reset(&mut self) {
        self.z1 = 0.0;
        self.z2 = 0.0;
    }
}

#[derive(Debug, Clone)]
pub struct AudioAnalyzer {
    lp: Biquad,
    hp: Biquad,
    last_sr: f32,
    flux_avg: f32,
    beat_env: f32,
    refractory_sec: f32,
    bands: AudioBands,
}

impl Default for AudioAnalyzer {
    fn default() -> Self {
        Self::new(48_000.0)
    }
}

impl AudioAnalyzer {
    pub fn new(sample_rate: f32) -> Self {
        let sr = sample_rate.max(8_000.0);
        let q = std::f32::consts::FRAC_1_SQRT_2; // Butterworth Q = 0.7071
        Self {
            lp: Biquad::lowpass(180.0, sr, q),
            hp: Biquad::highpass(2_200.0, sr, q),
            last_sr: sr,
            flux_avg: 0.0,
            beat_env: 0.0,
            refractory_sec: 0.0,
            bands: AudioBands::default(),
        }
    }

    pub fn process_f32(&mut self, samples: &[f32], sample_rate: f32) {
        if samples.is_empty() {
            return;
        }
        let sr = sample_rate.max(8_000.0);
        if (sr - self.last_sr).abs() > 1.0 {
            let q = std::f32::consts::FRAC_1_SQRT_2;
            self.lp = Biquad::lowpass(180.0, sr, q);
            self.hp = Biquad::highpass(2_200.0, sr, q);
            self.last_sr = sr;
        }

        let mut sum_sq = 0.0f64;
        let mut bass_sq = 0.0f64;
        let mut mid_sq = 0.0f64;
        let mut treble_sq = 0.0f64;
        let mut peak = 0.0f32;

        for &raw in samples {
            let x = if raw.is_finite() {
                raw.clamp(-4.0, 4.0)
            } else {
                0.0
            };
            let abs_x = x.abs();
            if abs_x > peak {
                peak = abs_x;
            }
            let low = self.lp.process(x);
            let high = self.hp.process(x);
            let mid = x - low - high;

            let xf = x as f64;
            let lf = low as f64;
            let mf = mid as f64;
            let hf = high as f64;
            sum_sq += xf * xf;
            bass_sq += lf * lf;
            mid_sq += mf * mf;
            treble_sq += hf * hf;
        }

        let n = samples.len() as f64;
        let rms = (sum_sq / n).sqrt() as f32;
        let bass = (bass_sq / n).sqrt() as f32;
        let mid = (mid_sq / n).sqrt() as f32;
        let treble = (treble_sq / n).sqrt() as f32;

        let block_sec = (samples.len() as f32 / sr).clamp(0.0, 0.25);
        self.refractory_sec = (self.refractory_sec - block_sec).max(0.0);

        let energy = bass * 1.4 + rms * 0.5;
        let alpha = (block_sec / 0.22).clamp(0.02, 0.6);
        let prev_avg = self.flux_avg;
        self.flux_avg += (energy - self.flux_avg) * alpha;

        let decay = (-block_sec / 0.11).exp();
        self.beat_env *= decay;

        if energy > 0.06 && energy > prev_avg * 1.55 + 0.03 && self.refractory_sec <= 0.0 {
            let strength = ((energy - prev_avg) * 3.0).clamp(0.35, 1.0);
            if strength > self.beat_env {
                self.beat_env = strength;
            }
            self.refractory_sec = 0.09; // 90 ms refractory window
        }

        self.bands = AudioBands {
            rms,
            peak,
            bass,
            mid,
            treble,
            beat: self.beat_env.clamp(0.0, 1.0),
        };
    }

    pub fn silence(&mut self) {
        self.lp.reset();
        self.hp.reset();
        self.flux_avg = 0.0;
        self.beat_env = 0.0;
        self.refractory_sec = 0.0;
        self.bands = AudioBands::default();
    }

    pub fn bands(&self) -> AudioBands {
        self.bands
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn synth_sine(freq: f32, sr: f32, n: usize, amp: f32) -> Vec<f32> {
        (0..n)
            .map(|i| (2.0 * PI * freq * i as f32 / sr).sin() * amp)
            .collect()
    }

    #[test]
    fn low_sine_excites_bass_more_than_treble() {
        let mut a = AudioAnalyzer::new(48_000.0);
        let s = synth_sine(60.0, 48_000.0, 4096, 0.5);
        a.process_f32(&s, 48_000.0);
        let b = a.bands();
        assert!(b.bass > b.treble * 4.0, "bands={b:?}");
    }

    #[test]
    fn high_sine_excites_treble_more_than_bass() {
        let mut a = AudioAnalyzer::new(48_000.0);
        let s = synth_sine(6_000.0, 48_000.0, 4096, 0.5);
        a.process_f32(&s, 48_000.0);
        let b = a.bands();
        assert!(b.treble > b.bass * 4.0, "bands={b:?}");
    }

    #[test]
    fn step_transient_triggers_beat_envelope() {
        let mut a = AudioAnalyzer::new(48_000.0);
        let quiet = vec![0.005f32; 512];
        for _ in 0..8 {
            a.process_f32(&quiet, 48_000.0);
        }
        let kick = synth_sine(80.0, 48_000.0, 1024, 0.9);
        a.process_f32(&kick, 48_000.0);
        let b = a.bands();
        assert!(b.beat > 0.3, "expected beat transient, got {b:?}");
        a.silence();
        assert_eq!(a.bands().beat, 0.0);
        assert_eq!(a.bands().rms, 0.0);
    }
}
