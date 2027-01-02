// The Old 3DS edition's own versions of the calls that write a draw into the GPU
// command list.
//
// The library writes a draw as fifteen separate function calls and looks at 200
// uniform flags one by one each time. These write the same words in one go, and look
// at the flags a word at a time. The Makefile's --wrap flags put them in place, in that
// edition only.
#include <3ds.h>
#include <citro3d.h>
#include <string.h>
#include "edition.h"

void __real_GPUCMD_Add(u32 header, const u32* param, u32 paramlength);
void __real_C3D_UpdateUniforms(GPU_SHADER_TYPE type);
void __real_C3D_DrawElements(GPU_Primitive_t primitive, int count, int type,
	const void* indices);
void __real_C3D_AlphaTest(bool on, GPU_TESTFUNC func, int ref);
void __real_C3D_DepthTest(bool on, GPU_TESTFUNC func, GPU_WRITEMASK mask);
void __real_C3D_CullFace(GPU_CULLMODE mode);
void __real_C3D_AlphaBlend(GPU_BLENDEQUATION ce, GPU_BLENDEQUATION ae, GPU_BLENDFACTOR cs,
	GPU_BLENDFACTOR cd, GPU_BLENDFACTOR as, GPU_BLENDFACTOR ad);

#if NFS_O3DS

// The four tests and blends a draw goes through. The library sends all of them again
// after any call, changed or not; these pass on a call only when it changes something.
void __wrap_C3D_AlphaTest(bool on, GPU_TESTFUNC func, int ref) {
	static u32 was = ~0u;
	const u32 now = (u32)on | (u32)func << 4 | (u32)(ref & 0xFF) << 8;
	if (now != was)
		__real_C3D_AlphaTest(on, func, ref);
	was = now;
}

void __wrap_C3D_DepthTest(bool on, GPU_TESTFUNC func, GPU_WRITEMASK mask) {
	static u32 was = ~0u;
	const u32 now = (u32)on | (u32)func << 4 | (u32)mask << 8;
	if (now != was)
		__real_C3D_DepthTest(on, func, mask);
	was = now;
}

void __wrap_C3D_CullFace(GPU_CULLMODE mode) {
	static u32 was = ~0u;
	if ((u32)mode != was)
		__real_C3D_CullFace(mode);
	was = (u32)mode;
}

void __wrap_C3D_AlphaBlend(GPU_BLENDEQUATION ce, GPU_BLENDEQUATION ae, GPU_BLENDFACTOR cs,
		GPU_BLENDFACTOR cd, GPU_BLENDFACTOR as, GPU_BLENDFACTOR ad) {
	static u32 was = ~0u;
	const u32 now = (u32)ce | (u32)ae << 4 | (u32)cs << 8 | (u32)cd << 12 | (u32)as << 16 |
		(u32)ad << 20;
	if (now != was)
		__real_C3D_AlphaBlend(ce, ae, cs, cd, as, ad);
	was = now;
}

// citro3d's context, as far as it is read here (its internal.h).
extern u32 __C3D_Context[];
#define CTX_FLAGS     __C3D_Context[8]
#define CTX_BUF_BASE  __C3D_Context[16]
#define CTX_DRAW_USED 0x2u
#define CTX_EFFECT    0x10u
#define CTX_PROGRAM   0x100u
void C3Di_UpdateContext(void);

extern u32 __ctru_linear_heap, __ctru_linear_heap_size;

// Has the next draw send the tests and the blend again, changed or not.
void o3ds_resend_tests(void) {
	CTX_FLAGS |= CTX_EFFECT;
}

// Set around a draw that changes nothing but the indices since the draw before it.
bool g_o3dsSameState;

// True while the shader's own constants are known to be up already.
static bool s_constsUp;

void __wrap_GPUCMD_Add(u32 header, const u32* param, u32 n) {
	if (n > 1 || !param || !gpuCmdBuf || gpuCmdBufOffset + 2 > gpuCmdBufSize) {
		__real_GPUCMD_Add(header, param, n);
		return;
	}
	u32* p = gpuCmdBuf + gpuCmdBufOffset;
	p[0] = *param;
	p[1] = header;
	gpuCmdBufOffset += 2;
}

void __wrap_C3D_UpdateUniforms(GPU_SHADER_TYPE type) {
	if (type == GPU_GEOMETRY_SHADER)
		return;   // no shader here has a geometry stage
	const u32* iv = (const u32*)(const void*)C3D_IVUnifDirty[type];
	u32 ivDirty;
	memcpy(&ivDirty, iv, sizeof(ivDirty));
	if (!s_constsUp || ivDirty || C3D_BoolUnifsDirty[type] ||
	    gpuCmdBufOffset + 1024 > gpuCmdBufSize) {
		__real_C3D_UpdateUniforms(type);
		return;
	}
	bool* dirty = C3D_FVUnifDirty[type];
	const u32 reg = GPUREG_VSH_FLOATUNIFORM_CONFIG;
	for (int i = 0; i < C3D_FVUNIF_COUNT;) {
		if (!(i & 15) && i + 16 <= C3D_FVUNIF_COUNT) {
			u32 w[4];
			memcpy(w, dirty + i, sizeof(w));
			if (!(w[0] | w[1] | w[2] | w[3])) {
				i += 16;
				continue;
			}
		}
		if (!(i & 3)) {
			u32 four;
			memcpy(&four, dirty + i, sizeof(four));
			if (!four) {
				i += 4;
				continue;
			}
		}
		if (!dirty[i]) {
			i++;
			continue;
		}
		int end = i;
		while (end < C3D_FVUNIF_COUNT && dirty[end] && end - i < 64)
			dirty[end++] = false;
		// The first register, then the vectors: a command is its first word, its
		// header, the rest, and a word of padding to keep the length even.
		const u32 words = (u32)(end - i) * 4;
		const u32* src = (const u32*)&C3D_FVUnif[type][i];
		u32* p = gpuCmdBuf + gpuCmdBufOffset;
		*p++ = 0x80000000u | (u32)i;
		*p++ = reg | 0xF0000u;
		*p++ = src[0];
		*p++ = (reg + 1) | 0xF0000u | (words - 1) << 20;
		for (u32 k = 1; k < words; k++)
			*p++ = src[k];
		*p++ = 0;
		gpuCmdBufOffset += words + 4;
		i = end;
	}
}

void __wrap_C3D_DrawElements(GPU_Primitive_t primitive, int count, int type,
		const void* indices) {
	const u32 at = (u32)indices;
	if (primitive != GPU_TRIANGLES || at - __ctru_linear_heap >= __ctru_linear_heap_size) {
		__real_C3D_DrawElements(primitive, count, type, indices);
		return;
	}
	static u32 toPhys;
	if (!toPhys)
		toPhys = osConvertVirtToPhys(indices) - at;
	const u32 pa = at + toPhys;
	if (pa < CTX_BUF_BASE)
		return;
	if (!g_o3dsSameState) {
		s_constsUp = !(CTX_FLAGS & CTX_PROGRAM);
		C3Di_UpdateContext();
		s_constsUp = false;
	}
	if (gpuCmdBufOffset + 30 > gpuCmdBufSize)
		svcBreak(USERBREAK_PANIC);
	u32* p = gpuCmdBuf + gpuCmdBufOffset;
#define W(reg, mask, val) (*p++ = (val), *p++ = (reg) | (u32)(mask) << 16)
	W(GPUREG_PRIMITIVE_CONFIG, 0x2, 0x300);
	W(GPUREG_RESTART_PRIMITIVE, 0xF, 1);
	W(GPUREG_INDEXBUFFER_CONFIG, 0xF, (pa - CTX_BUF_BASE) | (u32)type << 31);
	W(GPUREG_NUMVERTICES, 0xF, (u32)count);
	W(GPUREG_VERTEX_OFFSET, 0xF, 0);
	W(GPUREG_GEOSTAGE_CONFIG, 0x2, 0x100);
	W(GPUREG_GEOSTAGE_CONFIG2, 0x2, 0x100);
	W(GPUREG_START_DRAW_FUNC0, 0x1, 0);
	W(GPUREG_DRAWELEMENTS, 0xF, 1);
	W(GPUREG_START_DRAW_FUNC0, 0x1, 1);
	W(GPUREG_GEOSTAGE_CONFIG, 0x2, 0);
	W(GPUREG_GEOSTAGE_CONFIG2, 0x2, 0);
	W(GPUREG_VTX_FUNC, 0xF, 1);
	W(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
	W(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
#undef W
	gpuCmdBufOffset += 30;
	CTX_FLAGS |= CTX_DRAW_USED;
}

#endif
