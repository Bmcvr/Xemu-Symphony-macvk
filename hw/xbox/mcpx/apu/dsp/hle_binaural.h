/*
 * Xemu Symphony - MCPX APU 5.1-to-2.0 Binaural HRTF & Pure Stereo Downmixer
 *
 * Copyright (c) 2026 Will Bonnett
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#ifndef HW_XBOX_MCPX_APU_DSP_HLE_BINAURAL_H
#define HW_XBOX_MCPX_APU_DSP_HLE_BINAURAL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include <string.h>

#define BINAURAL_MAX_DELAY    64
#define BINAURAL_DELAY_MASK   (BINAURAL_MAX_DELAY - 1)

/* Woodworth ITD & head-shadow constants (calibrated for 48 kHz) */
#define BINAURAL_ITD_FRONT    9
#define BINAURAL_ITD_REAR     17
#define BINAURAL_ALPHA_FRONT  0.45f
#define BINAURAL_ALPHA_REAR   0.35f
#define BINAURAL_G_FC         0.70710678f
#define BINAURAL_G_LFE        0.316f
#define BINAURAL_G_MASTER     0.70f

/* Rear pinna notch biquad filter coefficients (48 kHz, 3.2 kHz peaking notch, Q = 2.0, -6.0 dB) */
#define BINAURAL_PINNA_B0     0.93735242f
#define BINAURAL_PINNA_B1    -1.59762039f
#define BINAURAL_PINNA_B2     0.81146082f
#define BINAURAL_PINNA_A1    -1.59762039f
#define BINAURAL_PINNA_A2     0.74881324f

/* Front presence high-shelf biquad filter coefficients (48 kHz, 4.8 kHz, S = 1.0, +3.0 dB) */
#define BINAURAL_PRES_B0      1.31170738f
#define BINAURAL_PRES_B1     -1.58269608f
#define BINAURAL_PRES_B2      0.57957699f
#define BINAURAL_PRES_A1     -1.07539957f
#define BINAURAL_PRES_A2      0.38398904f

/* LFE 2nd-order Butterworth LPF coefficients (48 kHz, 90 Hz, double precision) */
#define BINAURAL_LFE_B0       3.441078149246677e-5
#define BINAURAL_LFE_B1       6.882156298493354e-5
#define BINAURAL_LFE_B2       3.441078149246677e-5
#define BINAURAL_LFE_A1      -1.9833395641471204
#define BINAURAL_LFE_A2       0.9834772072731144

static inline float hle_binaural_undenormalize(float v)
{
    return (fabsf(v) < 1.0e-15f) ? 0.0f : v;
}

static inline float hle_binaural_soft_limit_c1(float x)
{
    float ax = fabsf(x);
    if (!isfinite(ax)) {
        return 0.0f;
    }
    if (ax <= 0.92f) {
        return x;
    }
    float over = ax - 0.92f;
    return copysignf(0.92f + 0.08f * (over / (over + 0.08f)), x);
}

static inline int16_t hle_float_to_s16_clamp(float v)
{
    if (v >= 1.0f) {
        return 32767;
    } else if (v <= -1.0f) {
        return -32768;
    }
    return (int16_t)lrintf(v * 32767.0f);
}

typedef struct {
    float buf[BINAURAL_MAX_DELAY];
    int write_pos;
} BinauralDelayLine;

typedef struct {
    float state;
} BinauralOnePole;

typedef struct {
    float s1;
    float s2;
} BinauralBiquad;

typedef struct {
    double s1;
    double s2;
} BinauralLfeBiquad;

typedef struct {
    BinauralDelayLine delay_fl;
    BinauralDelayLine delay_fr;
    BinauralDelayLine delay_rl;
    BinauralDelayLine delay_rr;

    BinauralOnePole shadow_fl_r;
    BinauralOnePole shadow_fr_l;
    BinauralOnePole shadow_rl_r;
    BinauralOnePole shadow_rr_l;
    BinauralOnePole lfe_lpf;

    BinauralBiquad presence_fl;
    BinauralBiquad presence_fr;
    BinauralLfeBiquad lfe_biquad;

    BinauralBiquad rl_pinna;
    BinauralBiquad rr_pinna;

    BinauralBiquad ltrt_ap_rl;
    BinauralBiquad ltrt_ap_rr;

    bool initialized;
} HleBinauralState;

static inline void binaural_delay_write(BinauralDelayLine *d, float sample)
{
    d->buf[d->write_pos] = hle_binaural_undenormalize(sample);
    d->write_pos = (d->write_pos + 1) & BINAURAL_DELAY_MASK;
}

static inline float binaural_delay_read(const BinauralDelayLine *d, int delay_samples)
{
    int read_pos = (d->write_pos - 1 - delay_samples) & BINAURAL_DELAY_MASK;
    return d->buf[read_pos];
}

static inline float binaural_onepole_step(BinauralOnePole *p, float in, float alpha)
{
    p->state += alpha * (in - p->state);
    p->state = hle_binaural_undenormalize(p->state);
    return p->state;
}

static inline float pinna_biquad_step(BinauralBiquad *bq, float in)
{
    float out = (in * BINAURAL_PINNA_B0) + bq->s1;
    bq->s1 = (in * BINAURAL_PINNA_B1) - (BINAURAL_PINNA_A1 * out) + bq->s2;
    bq->s2 = (in * BINAURAL_PINNA_B2) - (BINAURAL_PINNA_A2 * out);
    bq->s1 = hle_binaural_undenormalize(bq->s1);
    bq->s2 = hle_binaural_undenormalize(bq->s2);
    return out;
}

static inline float presence_biquad_step(BinauralBiquad *bq, float in)
{
    float out = (in * BINAURAL_PRES_B0) + bq->s1;
    bq->s1 = (in * BINAURAL_PRES_B1) - (BINAURAL_PRES_A1 * out) + bq->s2;
    bq->s2 = (in * BINAURAL_PRES_B2) - (BINAURAL_PRES_A2 * out);
    bq->s1 = hle_binaural_undenormalize(bq->s1);
    bq->s2 = hle_binaural_undenormalize(bq->s2);
    return out;
}

static inline float lfe_biquad_step(BinauralLfeBiquad *bq, float in_f)
{
    double in = isfinite(in_f) ? (double)in_f : 0.0;
    double out = (in * BINAURAL_LFE_B0) + bq->s1;
    double next_s1 = (in * BINAURAL_LFE_B1) - (BINAURAL_LFE_A1 * out) + bq->s2;
    double next_s2 = (in * BINAURAL_LFE_B2) - (BINAURAL_LFE_A2 * out);
    bq->s1 = (fabs(next_s1) < 1.0e-15) ? 0.0 : next_s1;
    bq->s2 = (fabs(next_s2) < 1.0e-15) ? 0.0 : next_s2;
    if (!isfinite(out)) {
        bq->s1 = 0.0;
        bq->s2 = 0.0;
        return 0.0f;
    }
    return (float)out;
}

static inline float ltrt_allpass_step(BinauralBiquad *ap, float in)
{
    // 2nd-order all-pass filter at 1 kHz (48 kHz sample rate, 90-degree phase shift)
    const float b0 =  0.8309f;
    const float b1 = -1.8152f;
    const float b2 =  1.0000f;
    const float a1 = -1.8152f;
    const float a2 =  0.8309f;

    float out = (in * b0) + ap->s1;
    ap->s1 = (in * b1) - (a1 * out) + ap->s2;
    ap->s2 = (in * b2) - (a2 * out);
    ap->s1 = hle_binaural_undenormalize(ap->s1);
    ap->s2 = hle_binaural_undenormalize(ap->s2);
    return out;
}

static inline void hle_binaural_reset(HleBinauralState *b)
{
    memset(b->delay_fl.buf, 0, sizeof(b->delay_fl.buf));
    b->delay_fl.write_pos = 0;

    memset(b->delay_fr.buf, 0, sizeof(b->delay_fr.buf));
    b->delay_fr.write_pos = 0;

    memset(b->delay_rl.buf, 0, sizeof(b->delay_rl.buf));
    b->delay_rl.write_pos = 0;

    memset(b->delay_rr.buf, 0, sizeof(b->delay_rr.buf));
    b->delay_rr.write_pos = 0;

    b->shadow_fl_r.state = 0.0f;
    b->shadow_fr_l.state = 0.0f;
    b->shadow_rl_r.state = 0.0f;
    b->shadow_rr_l.state = 0.0f;
    b->lfe_lpf.state = 0.0f;

    b->presence_fl.s1 = 0.0f;
    b->presence_fl.s2 = 0.0f;
    b->presence_fr.s1 = 0.0f;
    b->presence_fr.s2 = 0.0f;
    b->lfe_biquad.s1 = 0.0;
    b->lfe_biquad.s2 = 0.0;

    b->rl_pinna.s1 = 0.0f;
    b->rl_pinna.s2 = 0.0f;
    b->rr_pinna.s1 = 0.0f;
    b->rr_pinna.s2 = 0.0f;

    b->ltrt_ap_rl.s1 = 0.0f;
    b->ltrt_ap_rl.s2 = 0.0f;
    b->ltrt_ap_rr.s1 = 0.0f;
    b->ltrt_ap_rr.s2 = 0.0f;
}

static inline void hle_binaural_init(HleBinauralState *b)
{
    memset(b, 0, sizeof(*b));
    hle_binaural_reset(b);
    b->initialized = true;
}

static inline void hle_binaural_downmix_subframe(HleBinauralState *b,
                                                 const float in_6ch[32][6],
                                                 int16_t out_stereo[32][2])
{
    if (!b->initialized) {
        hle_binaural_init(b);
    }

    for (int i = 0; i < 32; i++) {
        float fl  = in_6ch[i][0];
        float fr  = in_6ch[i][1];
        float fc  = in_6ch[i][2];
        float lfe = in_6ch[i][3];
        float rl  = in_6ch[i][4];
        float rr  = in_6ch[i][5];

        /* 1. Front Center (FC, 0°): Equal Left and Right (-3.01 dB) */
        float fc_out = fc * BINAURAL_G_FC;

        /* 2. Front Left (FL, -30°) and Front Right (FR, +30°) */
        binaural_delay_write(&b->delay_fl, fl);
        binaural_delay_write(&b->delay_fr, fr);

        /* Ipsilateral (FL -> L, FR -> R): Presence high-shelf, gain 0.85f */
        float fl_ipsi = presence_biquad_step(&b->presence_fl, fl) * 0.85f;
        float fr_ipsi = presence_biquad_step(&b->presence_fr, fr) * 0.85f;

        /* Contralateral (FL -> R, FR -> L): ITD 9 samples (~187.5 us), head-shadow alpha 0.45f, gain 0.50f */
        float fl_del = binaural_delay_read(&b->delay_fl, BINAURAL_ITD_FRONT);
        float fr_del = binaural_delay_read(&b->delay_fr, BINAURAL_ITD_FRONT);
        float fl_contra = binaural_onepole_step(&b->shadow_fl_r, fl_del, BINAURAL_ALPHA_FRONT) * 0.50f;
        float fr_contra = binaural_onepole_step(&b->shadow_fr_l, fr_del, BINAURAL_ALPHA_FRONT) * 0.50f;

        /* 3. Rear Left (RL, -110°) and Rear Right (RR, +110°) */
        /* Pre-filter through 3.2 kHz pinna notch biquad for anatomical rear cues */
        float rl_notch = pinna_biquad_step(&b->rl_pinna, rl);
        float rr_notch = pinna_biquad_step(&b->rr_pinna, rr);

        binaural_delay_write(&b->delay_rl, rl_notch);
        binaural_delay_write(&b->delay_rr, rr_notch);

        /* Ipsilateral (RL -> L, RR -> R): Delay 2 samples, gain 0.72f */
        float rl_ipsi = binaural_delay_read(&b->delay_rl, 2) * 0.72f;
        float rr_ipsi = binaural_delay_read(&b->delay_rr, 2) * 0.72f;

        /* Contralateral (RL -> R, RR -> L): ITD 17 samples (~354 us), head-shadow alpha 0.35f, gain 0.36f */
        float rl_del = binaural_delay_read(&b->delay_rl, BINAURAL_ITD_REAR);
        float rr_del = binaural_delay_read(&b->delay_rr, BINAURAL_ITD_REAR);
        float rl_contra = binaural_onepole_step(&b->shadow_rl_r, rl_del, BINAURAL_ALPHA_REAR) * 0.36f;
        float rr_contra = binaural_onepole_step(&b->shadow_rr_l, rr_del, BINAURAL_ALPHA_REAR) * 0.36f;

        /* 4. LFE (Subwoofer): 2nd-order 90 Hz Butterworth LPF (double precision), gain 0.316f */
        float lfe_out = lfe_biquad_step(&b->lfe_biquad, lfe) * BINAURAL_G_LFE;

        /* 5. Master Stereo Summation + C1 Soft Limiter */
        float out_l = hle_binaural_soft_limit_c1(
            (fl_ipsi + fr_contra + fc_out + rl_ipsi + rr_contra + lfe_out) * BINAURAL_G_MASTER);
        float out_r = hle_binaural_soft_limit_c1(
            (fr_ipsi + fl_contra + fc_out + rr_ipsi + rl_contra + lfe_out) * BINAURAL_G_MASTER);

        out_stereo[i][0] = hle_float_to_s16_clamp(out_l);
        out_stereo[i][1] = hle_float_to_s16_clamp(out_r);
    }
}

static inline void hle_prologic_ltrt_downmix_subframe(HleBinauralState *b,
                                                      const float in_6ch[32][6],
                                                      int16_t out_stereo[32][2])
{
    if (!b->initialized) {
        hle_binaural_init(b);
    }

    for (int i = 0; i < 32; i++) {
        float fl  = in_6ch[i][0];
        float fr  = in_6ch[i][1];
        float fc  = in_6ch[i][2];
        float lfe = in_6ch[i][3];
        float rl  = in_6ch[i][4];
        float rr  = in_6ch[i][5];

        /* Center and low-passed LFE summed in-phase at 0.7071f (-3 dB) */
        float lfe_filtered = binaural_onepole_step(&b->lfe_lpf, lfe, 0.0155f);
        float mono_center = (fc + lfe_filtered) * 0.7071f;

        /* Surround channels passed through 90-degree all-pass filter */
        float surr_l = ltrt_allpass_step(&b->ltrt_ap_rl, rl);
        float surr_r = ltrt_allpass_step(&b->ltrt_ap_rr, rr);
        float surr = (surr_l + surr_r) * 0.7071f;

        /* Dolby Surround Pro Logic: Lt = FL + 0.7071*C - 0.7071*Surround
         *                          Rt = FR + 0.7071*C + 0.7071*Surround
         */
        float lt = (fl + mono_center - surr) * 0.70710678f;
        float rt = (fr + mono_center + surr) * 0.70710678f;

        out_stereo[i][0] = hle_float_to_s16_clamp(lt);
        out_stereo[i][1] = hle_float_to_s16_clamp(rt);
    }
}

static inline void hle_stereo_pure_downmix_subframe(const float in_6ch[32][6],
                                                    int16_t out_stereo[32][2])
{
    for (int i = 0; i < 32; i++) {
        float fl = in_6ch[i][0];
        float fr = in_6ch[i][1];
        float fc = in_6ch[i][2] * 0.7071f;
        float rl = in_6ch[i][4] * 0.7071f;
        float rr = in_6ch[i][5] * 0.7071f;

        float l = fl + fc + rl;
        float r = fr + fc + rr;

        out_stereo[i][0] = hle_float_to_s16_clamp(l);
        out_stereo[i][1] = hle_float_to_s16_clamp(r);
    }
}

static inline void hle_bs775_stereo_downmix_subframe(const float in_6ch[32][6],
                                                    int16_t out_stereo[32][2])
{
    const float k = 0.70710678f; /* -3.01 dB (1 / sqrt(2)) per ITU-R BS.775-3 */

    for (int i = 0; i < 32; i++) {
        float fl = in_6ch[i][0];
        float fr = in_6ch[i][1];
        float fc = in_6ch[i][2];
        /* LFE (in_6ch[i][3]) intentionally omitted per ITU-R BS.775-3 */
        float rl = in_6ch[i][4];
        float rr = in_6ch[i][5];

        float l = hle_binaural_soft_limit_c1(fl + fc * k + rl * k);
        float r = hle_binaural_soft_limit_c1(fr + fc * k + rr * k);

        out_stereo[i][0] = hle_float_to_s16_clamp(l);
        out_stereo[i][1] = hle_float_to_s16_clamp(r);
    }
}

#endif /* HW_XBOX_MCPX_APU_DSP_HLE_BINAURAL_H */

