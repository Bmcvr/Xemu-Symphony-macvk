/*
 * libapucap C99 Bridge for Xemu Symphony MCPX APU Capture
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

#ifndef HW_XBOX_MCPX_APU_APUCAP_C_H
#define HW_XBOX_MCPX_APU_APUCAP_C_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void xemu_apucap_configure_source(uint32_t rate, uint32_t channels,
                                  const char *layout);
void xemu_apucap_configure_device(uint32_t rate, uint32_t channels,
                                  const char *layout);
void xemu_apucap_configure_device_fmt(uint32_t rate, uint32_t channels,
                                      uint32_t bits, const char *layout);
bool xemu_apucap_active(void);
void xemu_apucap_push_source_f32(const float *interleaved, uint32_t frames);
void xemu_apucap_push_device_f32(const float *interleaved, uint32_t frames);
void xemu_apucap_push_device_s16(const int16_t *interleaved, uint32_t frames);
void xemu_apucap_event(const char *kind, int32_t value, int32_t detail);
void xemu_apucap_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* HW_XBOX_MCPX_APU_APUCAP_C_H */
