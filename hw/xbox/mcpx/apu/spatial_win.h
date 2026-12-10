/*
 * Windows Spatial Audio 6-Channel Static Bed C99 API for Xemu Symphony
 * Copyright (c) 2026 Will Bonnett (Synkronicity)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef HW_XBOX_MCPX_APU_SPATIAL_WIN_H
#define HW_XBOX_MCPX_APU_SPATIAL_WIN_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    XEMU_SPATIAL_OFF = 0,
    XEMU_SPATIAL_ACTIVE = 1,
    XEMU_SPATIAL_UNAVAILABLE = 2,
} XemuSpatialStatus;

bool xemu_spatial_open(uint32_t preferred_rate);
void xemu_spatial_close(void);
bool xemu_spatial_is_active(void);
bool xemu_spatial_is_invalidated(void);
int xemu_spatial_status(void);
uint32_t xemu_spatial_sample_rate(void);
uint32_t xemu_spatial_period_frames(void);
void xemu_spatial_push_6ch_f32(const float *wave_6ch, uint32_t frames,
                               float volume);
int xemu_spatial_queued_bytes_s16_equiv(void);

#ifdef __cplusplus
}
#endif

#endif /* HW_XBOX_MCPX_APU_SPATIAL_WIN_H */
