/*
 * Xemu Symphony - MCPX APU High-Level Emulation (HLE) Freeverb Reverb Engine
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

#ifndef HW_XBOX_MCPX_APU_DSP_HLE_FREEVERB_H
#define HW_XBOX_MCPX_APU_DSP_HLE_FREEVERB_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <math.h>
#include <string.h>

#define FREEVERB_NUM_COMBS       8
#define FREEVERB_NUM_ALLPASSES   4
#define FREEVERB_STEREO_SPREAD   25
#define FREEVERB_MAX_COMB_LEN    2048
#define FREEVERB_MAX_AP_LEN      768
#define FREEVERB_FIXED_GAIN      0.015f
#define FREEVERB_SCALE_WET       3.0f

#define FREEVERB_ER_BUF_SIZE     1024
#define FREEVERB_ER_BUF_MASK     (FREEVERB_ER_BUF_SIZE - 1)

/* Delay lengths calibrated for native 48,000 Hz APU subframes */
static const int hle_freeverb_comb_lengths_L[FREEVERB_NUM_COMBS] = {
    1215, 1293, 1390, 1476, 1548, 1623, 1695, 1760
};

static const int hle_freeverb_allpass_lengths_L[FREEVERB_NUM_ALLPASSES] = {
    605, 480, 371, 245
};

static inline float hle_fv_undenormalize(float v)
{
    return (fabsf(v) < 1.0e-15f) ? 0.0f : v;
}

static inline float hle_fv_soft_limit_c1(float x)
{
    const float threshold = 0.92f;
    const float headroom = 0.08f;
    float ax = fabsf(x);
    if (!isfinite(ax)) {
        return 0.0f;
    }
    if (ax <= threshold) {
        return x;
    }
    float over = ax - threshold;
    float shaped = threshold + headroom * (over / (over + headroom));
    return copysignf(shaped, x);
}

typedef struct {
    float buf[FREEVERB_MAX_COMB_LEN];
    int len;
    int pos;
    float filterstore;
} HleCombFilter;

typedef struct {
    float buf[FREEVERB_MAX_AP_LEN];
    int len;
    int pos;
} HleAllpassFilter;

typedef struct {
    HleCombFilter combs_L[FREEVERB_NUM_COMBS];
    HleCombFilter combs_R[FREEVERB_NUM_COMBS];
    HleAllpassFilter allpasses_L[FREEVERB_NUM_ALLPASSES];
    HleAllpassFilter allpasses_R[FREEVERB_NUM_ALLPASSES];

    float roomsize;
    float damp;
    float wet;
    float dry;
    float width;
    float scaled_wet;

    float feedback;
    float damp1;
    float damp2;
    float wet1;
    float wet2;

    float er_buf_L[FREEVERB_ER_BUF_SIZE];
    float er_buf_R[FREEVERB_ER_BUF_SIZE];
    int er_pos;

    /* Live automatic analysis and parameter smoothing state */
    float i3dl2_env;
    float dry_rms_env;
    float wet_in_env;
    float hf_ratio_env;
    float smooth_room;
    float smooth_damp;
    float smooth_wet;
    float prev_rev_mono;

    bool initialized;
} HleFreeverbState;

static inline void hle_freeverb_reset(HleFreeverbState *fv)
{
    memset(fv->er_buf_L, 0, sizeof(fv->er_buf_L));
    memset(fv->er_buf_R, 0, sizeof(fv->er_buf_R));
    fv->er_pos = 0;

    for (int i = 0; i < FREEVERB_NUM_COMBS; i++) {
        memset(fv->combs_L[i].buf, 0, sizeof(fv->combs_L[i].buf));
        fv->combs_L[i].pos = 0;
        fv->combs_L[i].filterstore = 0.0f;

        memset(fv->combs_R[i].buf, 0, sizeof(fv->combs_R[i].buf));
        fv->combs_R[i].pos = 0;
        fv->combs_R[i].filterstore = 0.0f;
    }

    for (int i = 0; i < FREEVERB_NUM_ALLPASSES; i++) {
        memset(fv->allpasses_L[i].buf, 0, sizeof(fv->allpasses_L[i].buf));
        fv->allpasses_L[i].pos = 0;

        memset(fv->allpasses_R[i].buf, 0, sizeof(fv->allpasses_R[i].buf));
        fv->allpasses_R[i].pos = 0;
    }

    fv->i3dl2_env = 0.0f;
    fv->dry_rms_env = 0.0f;
    fv->wet_in_env = 0.0f;
    fv->hf_ratio_env = 0.0f;
    fv->smooth_room = 0.54f;
    fv->smooth_damp = 0.45f;
    fv->smooth_wet = 0.24f;
    fv->prev_rev_mono = 0.0f;
}

static inline void hle_freeverb_set_params(HleFreeverbState *fv, float roomsize,
                                           float damp, float wet, float width)
{
    fv->roomsize = roomsize;
    fv->damp = damp;
    fv->wet = wet;
    fv->width = width;

    /* Scale wet gain */
    float scaled_wet = wet * FREEVERB_SCALE_WET;
    fv->scaled_wet = scaled_wet;

    /* Scale roomsize to feedback [0.70f, 0.98f] */
    float fb = (roomsize * 0.28f) + 0.70f;
    if (fb < 0.70f) {
        fb = 0.70f;
    } else if (fb > 0.98f) {
        fb = 0.98f;
    }
    fv->feedback = fb;

    /* Scale damping */
    fv->damp1 = damp * 0.40f;
    fv->damp2 = 1.0f - fv->damp1;

    /* Stereo width matrix */
    fv->wet1 = scaled_wet * (width * 0.5f + 0.5f);
    fv->wet2 = scaled_wet * ((1.0f - width) * 0.5f);
}

static inline void hle_freeverb_init(HleFreeverbState *fv)
{
    memset(fv, 0, sizeof(*fv));

    for (int i = 0; i < FREEVERB_NUM_COMBS; i++) {
        fv->combs_L[i].len = hle_freeverb_comb_lengths_L[i];
        fv->combs_R[i].len = hle_freeverb_comb_lengths_L[i] + FREEVERB_STEREO_SPREAD;
    }

    for (int i = 0; i < FREEVERB_NUM_ALLPASSES; i++) {
        fv->allpasses_L[i].len = hle_freeverb_allpass_lengths_L[i];
        fv->allpasses_R[i].len = hle_freeverb_allpass_lengths_L[i] + FREEVERB_STEREO_SPREAD;
    }

    hle_freeverb_reset(fv);
    hle_freeverb_set_params(fv, 0.54f, 0.45f, 0.24f, 1.0f);
    fv->initialized = true;
}

static inline float hle_comb_step(HleCombFilter *c, float input, float feedback,
                                  float damp1, float damp2)
{
    float output = c->buf[c->pos];
    output = hle_fv_undenormalize(output);

    c->filterstore = hle_fv_undenormalize((output * damp2) + (c->filterstore * damp1));
    c->buf[c->pos] = hle_fv_undenormalize(input + (c->filterstore * feedback));

    if (++c->pos >= c->len) {
        c->pos = 0;
    }

    return output;
}

static inline float hle_allpass_step(HleAllpassFilter *a, float input)
{
    float bufout = a->buf[a->pos];
    bufout = hle_fv_undenormalize(bufout);

    float output = -input + bufout;
    a->buf[a->pos] = hle_fv_undenormalize(input + (bufout * 0.5f));

    if (++a->pos >= a->len) {
        a->pos = 0;
    }

    return output;
}

static inline void hle_freeverb_process_subframe(
    HleFreeverbState *fv,
    const float mixbins[32][32],
    const uint8_t hrtf_submix[4],
    bool auto_mode,
    float wet_fl[32], float wet_fr[32],
    float wet_rl[32], float wet_rr[32])
{
    if (!fv->initialized) {
        hle_freeverb_init(fv);
    }

    /* Exclude main dry speakers (0..5), Sensaura XTLK (6..9), primary I3DL2
     * send (10), unused sentinel (31), and active 3D HRTF submix bins.
     */
    uint32_t skip_mask = (1u << 10) | (1u << 31);
    for (int b = 0; b < 10; b++) {
        skip_mask |= (1u << b);
    }
    for (int k = 0; k < 4; k++) {
        skip_mask |= (1u << (hrtf_submix[k] & 0x1Fu));
    }

    float i3dl2_abs_sum = 0.0f;
    float dry_sq_sum = 0.0f;
    float aux_l_arr[32] = { 0 };
    float aux_r_arr[32] = { 0 };

    for (int i = 0; i < 32; i++) {
        i3dl2_abs_sum += fabsf(mixbins[10][i]);

        for (int ch = 0; ch < 6; ch++) {
            float d = mixbins[ch][i];
            dry_sq_sum += d * d;
        }

        float fx_l = 0.0f;
        float fx_r = 0.0f;
        for (int b = 11; b <= 30; b++) {
            if (skip_mask & (1u << b)) {
                continue;
            }
            if ((b & 1) == 0) {
                fx_l += mixbins[b][i];
            } else {
                fx_r += mixbins[b][i];
            }
        }
        aux_l_arr[i] = fx_l;
        aux_r_arr[i] = fx_r;
    }

    /* I3DL2 Priority Gate: fast attack (~5 ms), slow ~1.7 s hold decay */
    float i3dl2_lvl = i3dl2_abs_sum * (1.0f / 32.0f);
    float i3dl2_alpha = (i3dl2_lvl > fv->i3dl2_env) ? 0.12f : 0.0004f;
    fv->i3dl2_env = hle_fv_undenormalize(
        fv->i3dl2_env + i3dl2_alpha * (i3dl2_lvl - fv->i3dl2_env));

    float aux_gate = 1.0f - fminf(fv->i3dl2_env * 2500.0f, 1.0f);
    float aux_scale = 0.18f * aux_gate;

    float rev_l[32];
    float rev_r[32];
    float wet_in_sq_sum = 0.0f;
    float wet_abs_sum = 0.0f;
    float diff_abs_sum = 0.0f;

    for (int i = 0; i < 32; i++) {
        float al = aux_l_arr[i];
        float ar = aux_r_arr[i];
        if (ar == 0.0f && al != 0.0f) {
            ar = al;
        } else if (al == 0.0f && ar != 0.0f) {
            al = ar;
        }

        /* Primary DirectSound I3DL2 room send + gated non-HRTF aux sends */
        float rl = mixbins[10][i] + (aux_scale * al);
        float rr = mixbins[10][i] + (aux_scale * ar);
        rev_l[i] = rl;
        rev_r[i] = rr;

        wet_in_sq_sum += 0.5f * (rl * rl + rr * rr);
        float rev_mono = 0.5f * (rl + rr);
        wet_abs_sum += fabsf(rev_mono);
        diff_abs_sum += fabsf(rev_mono - fv->prev_rev_mono);
        fv->prev_rev_mono = hle_fv_undenormalize(rev_mono);
    }

    if (auto_mode) {
        /* Stereo-normalized RMS of dry mixbins[0..5] vs. reverb send bus */
        float dry_rms = sqrtf(dry_sq_sum * (1.0f / (32.0f * 2.0f)));
        float wet_in_rms = sqrtf(wet_in_sq_sum * (1.0f / 32.0f));

        float dry_alpha = (dry_rms > fv->dry_rms_env) ? 0.08f : 0.004f;
        fv->dry_rms_env = hle_fv_undenormalize(
            fv->dry_rms_env + dry_alpha * (dry_rms - fv->dry_rms_env));

        float wet_alpha = (wet_in_rms > fv->wet_in_env) ? 0.08f : 0.004f;
        fv->wet_in_env = hle_fv_undenormalize(
            fv->wet_in_env + wet_alpha * (wet_in_rms - fv->wet_in_env));

        float diff_mean = diff_abs_sum * (1.0f / 32.0f);
        float wet_in_lvl = wet_abs_sum * (1.0f / 32.0f);
        if (wet_in_lvl > 1.0e-5f) {
            float hf_inst = diff_mean / (wet_in_lvl + 1.0e-4f);
            if (hf_inst < 0.0f) {
                hf_inst = 0.0f;
            } else if (hf_inst > 1.2f) {
                hf_inst = 1.2f;
            }
            fv->hf_ratio_env = hle_fv_undenormalize(
                fv->hf_ratio_env + 0.05f * (hf_inst - fv->hf_ratio_env));
        }

        /* Adaptive wet-to-dry leveler: prevents wash on hot I3DL2 sends */
        const float base_wet = 0.24f;
        float target_wet = base_wet;
        if (fv->dry_rms_env > 0.005f &&
            fv->wet_in_env > 0.35f * fv->dry_rms_env) {
            float ratio =
                (0.35f * fv->dry_rms_env) / (fv->wet_in_env + 1.0e-5f);
            target_wet = fmaxf(0.08f, base_wet * ratio);
        }
        if (fv->i3dl2_env <= 1.0e-4f) {
            target_wet = fminf(target_wet, 0.18f);
        }

        /* Spectral damping and room shaping from brightness ratio */
        float bright = fminf(fmaxf(fv->hf_ratio_env / 1.2f, 0.0f), 1.0f);
        float target_damp = 0.38f + bright * (0.58f - 0.38f);
        float target_room = 0.62f - bright * (0.62f - 0.48f);

        fv->smooth_room = hle_fv_undenormalize(
            fv->smooth_room + 0.005f * (target_room - fv->smooth_room));
        fv->smooth_damp = hle_fv_undenormalize(
            fv->smooth_damp + 0.005f * (target_damp - fv->smooth_damp));
        fv->smooth_wet = hle_fv_undenormalize(
            fv->smooth_wet + 0.005f * (target_wet - fv->smooth_wet));

        hle_freeverb_set_params(fv, fv->smooth_room, fv->smooth_damp,
                                fv->smooth_wet, 1.0f);
    }

    for (int i = 0; i < 32; i++) {
        float rev_in_l = rev_l[i];
        float rev_in_r = rev_r[i];

        /* Write to 4-tap I3DL2 Early Reflections delay line */
        fv->er_buf_L[fv->er_pos] = hle_fv_undenormalize(rev_in_l * 0.20f);
        fv->er_buf_R[fv->er_pos] = hle_fv_undenormalize(rev_in_r * 0.20f);

        /* 4-Tap I3DL2 Early Reflections (calibrated for 48 kHz):
         * Tap 0: 3.5 ms = 168 samples, gain 0.42f (ipsilateral)
         * Tap 1: 7.8 ms = 374 samples, gain 0.30f (contralateral cross-reflection)
         * Tap 2: 12.4 ms = 595 samples, gain 0.24f (ipsilateral)
         * Tap 3: 18.5 ms = 888 samples, gain 0.18f (rear surround emphasis)
         */
        int tap0_idx = (fv->er_pos - 168) & FREEVERB_ER_BUF_MASK;
        int tap1_idx = (fv->er_pos - 374) & FREEVERB_ER_BUF_MASK;
        int tap2_idx = (fv->er_pos - 595) & FREEVERB_ER_BUF_MASK;
        int tap3_idx = (fv->er_pos - 888) & FREEVERB_ER_BUF_MASK;

        fv->er_pos = (fv->er_pos + 1) & FREEVERB_ER_BUF_MASK;

        float er_l = (fv->er_buf_L[tap0_idx] * 0.42f) +
                     (fv->er_buf_R[tap1_idx] * 0.30f) +
                     (fv->er_buf_L[tap2_idx] * 0.24f);

        float er_r = (fv->er_buf_R[tap0_idx] * 0.42f) +
                     (fv->er_buf_L[tap1_idx] * 0.30f) +
                     (fv->er_buf_R[tap2_idx] * 0.24f);

        float er_rear_l = (fv->er_buf_L[tap3_idx] * 0.18f) + (fv->er_buf_R[tap1_idx] * 0.12f);
        float er_rear_r = (fv->er_buf_R[tap3_idx] * 0.18f) + (fv->er_buf_L[tap1_idx] * 0.12f);

        /* Late reverberation (Schroeder-Moorer parallel combs + series all-passes) */
        float in_l = rev_in_l * FREEVERB_FIXED_GAIN;
        float in_r = rev_in_r * FREEVERB_FIXED_GAIN;

        /* Accumulate 8 parallel comb filters per channel */
        float out_l = 0.0f;
        float out_r = 0.0f;

        for (int k = 0; k < FREEVERB_NUM_COMBS; k++) {
            out_l += hle_comb_step(&fv->combs_L[k], in_l, fv->feedback,
                                   fv->damp1, fv->damp2);
            out_r += hle_comb_step(&fv->combs_R[k], in_r, fv->feedback,
                                   fv->damp1, fv->damp2);
        }

        /* Feed through 4 series all-pass filters per channel */
        for (int k = 0; k < FREEVERB_NUM_ALLPASSES; k++) {
            out_l = hle_allpass_step(&fv->allpasses_L[k], out_l);
            out_r = hle_allpass_step(&fv->allpasses_R[k], out_r);
        }

        /* Blend early reflections (scaled by wet) and late reverb tail with C1 limiting */
        wet_fl[i] = hle_fv_soft_limit_c1((out_l * fv->wet1) + (out_r * fv->wet2) + (er_l * fv->wet));
        wet_fr[i] = hle_fv_soft_limit_c1((out_r * fv->wet1) + (out_l * fv->wet2) + (er_r * fv->wet));

        /* Decorrelated rear surround reverb with rear early reflections */
        wet_rl[i] = hle_fv_soft_limit_c1((out_l * fv->scaled_wet) * 0.7071f + (er_rear_l * fv->wet));
        wet_rr[i] = hle_fv_soft_limit_c1((out_r * fv->scaled_wet) * 0.7071f + (er_rear_r * fv->wet));
    }
}

#endif /* HW_XBOX_MCPX_APU_DSP_HLE_FREEVERB_H */

