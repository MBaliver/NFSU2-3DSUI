/*
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */
#include "vp6compat.h"

#include "h264chroma.h"

#define BIT_DEPTH 8
#define MC2_STATIC
#include "h264chroma_template.inc"
#undef MC2_STATIC
#undef BIT_DEPTH

#define BIT_DEPTH 16
#define MC2_STATIC static
#include "h264chroma_template.inc"
#undef MC2_STATIC
#undef BIT_DEPTH

#define SET_CHROMA(depth)                                                      \
    c->put_h264_chroma_pixels_tab[0] = put_h264_chroma_mc8_ ## depth ## _c;    \
    c->put_h264_chroma_pixels_tab[1] = put_h264_chroma_mc4_ ## depth ## _c;    \
    c->put_h264_chroma_pixels_tab[2] = ff_put_h264_chroma_mc2_ ## depth ## _c; \
    c->avg_h264_chroma_pixels_tab[0] = avg_h264_chroma_mc8_ ## depth ## _c;    \
    c->avg_h264_chroma_pixels_tab[1] = avg_h264_chroma_mc4_ ## depth ## _c;    \
    c->avg_h264_chroma_pixels_tab[2] = ff_avg_h264_chroma_mc2_ ## depth ## _c; \

#ifdef __ARM_FEATURE_SIMD32
/* The 8-wide put for the ARM11, with the same results: four pixels at a time, two to a
 * register. VP6 asks for x or y, never both; anything else goes to the C one. */
static void put_h264_chroma_mc8_arm(uint8_t *dst, const uint8_t *src, ptrdiff_t stride, int h, int x, int y)
{
    const uint32_t E = x ? x * 8 : y * 8, A = 64 - E, mask = 0x00FF00FF, round = 0x00200020;
    const ptrdiff_t step = y ? stride : 1;
    int i;

    if (x && y) {
        put_h264_chroma_mc8_8_c(dst, src, stride, h, x, y);
        return;
    }
    for (; h > 0; h--, src += stride, dst += stride) {
        for (i = 0; i < 8; i += 4) {
            const uint32_t a = AV_RN32(src + i), b = AV_RN32(src + i + step);
            const uint32_t lo = (a & mask) * A + (b & mask) * E + round;
            const uint32_t hi = ((a >> 8) & mask) * A + ((b >> 8) & mask) * E + round;
            *(uint32_t *)(dst + i) = ((lo >> 6) & mask) | (((hi >> 6) & mask) << 8);
        }
    }
}
#endif

av_cold void ff_h264chroma_init(H264ChromaContext *c, int bit_depth)
{
    if (bit_depth > 8 && bit_depth <= 16) {
        SET_CHROMA(16);
    } else {
        SET_CHROMA(8);
#ifdef __ARM_FEATURE_SIMD32
        c->put_h264_chroma_pixels_tab[0] = put_h264_chroma_mc8_arm;
#endif
    }

#if ARCH_AARCH64
    ff_h264chroma_init_aarch64(c, bit_depth);
#elif ARCH_ARM
    ff_h264chroma_init_arm(c, bit_depth);
#elif ARCH_PPC
    ff_h264chroma_init_ppc(c, bit_depth);
#elif ARCH_X86 && HAVE_X86ASM
    ff_h264chroma_init_x86(c, bit_depth);
#elif ARCH_MIPS
    ff_h264chroma_init_mips(c, bit_depth);
#elif ARCH_LOONGARCH64
    ff_h264chroma_init_loongarch(c, bit_depth);
#elif ARCH_RISCV
    ff_h264chroma_init_riscv(c, bit_depth);
#endif
}
