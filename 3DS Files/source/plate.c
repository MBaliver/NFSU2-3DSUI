// A car's own licence plate text; see plate.h.
#include "plate.h"

#include <stdlib.h>
#include <string.h>
#include "platefont.h"

#define PW 128
#define PH 64
#define LEVELS 4
#define TEX_BYTES ((128 * 64 + 64 * 32 + 32 * 16 + 16 * 8) * 2)

// The wording's box on the game's plate, and the clean rows just above and below it.
#define BOX_X0 7
#define BOX_X1 123
#define ROW_ABOVE 19
#define ROW_BELOW 49
// The screws' columns, which break the lower clean row.
#define SCREW_L0 18
#define SCREW_L1 29
#define SCREW_R0 97
#define SCREW_R1 108
// Where the letters stand: the row their tops are on, and the widest line that fits.
#define TEXT_TOP 22
#define TEXT_W 110
#define LETTER_GAP 1.4f
#define SPACE_W 6.0f

void plate_clean(const char* in, char out[PLATE_TEXT_MAX + 1]) {
	int n = 0;
	for (; in && *in && n < PLATE_TEXT_MAX; in++) {
		char c = *in;
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 'a' + 'A');
		if (c == ' ' ? n > 0 : strchr(kPlateChars, c) != NULL)
			out[n++] = c;
	}
	while (n > 0 && out[n - 1] == ' ')
		n--;
	out[n] = '\0';
}

// A pixel's index in the PICA's order: 8x8 tiles, Morton order inside each.
static int tiled(int x, int y, int w) {
	int m = 0;
	for (int b = 0; b < 3; b++)
		m |= ((x >> b) & 1) << (2 * b) | ((y >> b) & 1) << (2 * b + 1);
	return ((y >> 3) * (w >> 3) + (x >> 3)) * 64 + m;
}

typedef struct { float r, g, b; } Rgb;

static Rgb unpack(unsigned v) {
	return (Rgb){ (float)(v >> 11) * (255.0f / 31.0f), (float)((v >> 5) & 63) * (255.0f / 63.0f),
		(float)(v & 31) * (255.0f / 31.0f) };
}

static int quant(float v, int max) {
	const int q = (int)(v * (float)max / 255.0f + 0.5f);
	return q < 0 ? 0 : q > max ? max : q;
}

static unsigned pack(Rgb c) {
	return (unsigned)(quant(c.r, 31) << 11 | quant(c.g, 63) << 5 | quant(c.b, 31));
}

static Rgb mix(Rgb a, Rgb b, float t) {
	return (Rgb){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
}

// Coverage, 0..1, of glyph g at a row and a fractional column.
static float cover(int g, float fx, int y) {
	const int w = kPlateGlyphW[g], stride = (w + 1) / 2;
	if (y < 0 || y >= PLATE_GLYPH_H || fx <= -1.0f || fx >= (float)w)
		return 0.0f;
	const int x0 = (int)(fx + 1.0f) - 1;
	const float t = fx - (float)x0;
	float v[2];
	for (int k = 0; k < 2; k++) {
		const int x = x0 + k;
		const unsigned char b = x >= 0 && x < w ? kPlateGlyphs[kPlateGlyphAt[g] + y * stride + x / 2] : 0;
		v[k] = (float)((x & 1) ? b >> 4 : b & 15) * (1.0f / 15.0f);
	}
	return v[0] + (v[1] - v[0]) * t;
}

// The wording's box, filled from the clean rows above and below so that the plate's
// own shading stays.
static void wipe(Rgb* px) {
	for (int x = BOX_X0; x < BOX_X1; x++) {
		const Rgb top = px[ROW_ABOVE * PW + x];
		const Rgb* low = &px[ROW_BELOW * PW];
		Rgb bot = low[x];
		if (x >= SCREW_L0 && x <= SCREW_L1)
			bot = mix(low[SCREW_L0 - 1], low[SCREW_L1 + 1],
				(float)(x - SCREW_L0 + 1) / (float)(SCREW_L1 - SCREW_L0 + 2));
		else if (x >= SCREW_R0 && x <= SCREW_R1)
			bot = mix(low[SCREW_R0 - 1], low[SCREW_R1 + 1],
				(float)(x - SCREW_R0 + 1) / (float)(SCREW_R1 - SCREW_R0 + 2));
		for (int y = ROW_ABOVE + 1; y < ROW_BELOW; y++)
			px[y * PW + x] = mix(top, bot, (float)(y - ROW_ABOVE) / (float)(ROW_BELOW - ROW_ABOVE));
	}
}

// Whether a point of the icon, drawn at twice its size, is on the plate.
static bool icon_solid(int x, int y) {
	const int x0 = 8, x1 = 119, y0 = 32, y1 = 95, r = 7;
	if (x < x0 || x > x1 || y < y0 || y > y1)
		return false;
	// Rounded corners.
	const int dx = x < x0 + r ? x0 + r - x : x > x1 - r ? x - (x1 - r) : 0;
	const int dy = y < y0 + r ? y0 + r - y : y > y1 - r ? y - (y1 - r) : 0;
	if (dx * dx + dy * dy > r * r)
		return false;
	// A line cut out inside the edge, and two screw holes.
	const bool in4 = x >= x0 + 4 && x <= x1 - 4 && y >= y0 + 4 && y <= y1 - 4;
	const bool in7 = x >= x0 + 7 && x <= x1 - 7 && y >= y0 + 7 && y <= y1 - 7;
	if (in4 && !in7)
		return false;
	const int sy = y - 44, sl = x - 36, sr = x - 91;
	return sl * sl + sy * sy > 9 && sr * sr + sy * sy > 9;
}

void plate_icon(unsigned char la[PLATE_ICON_DIM * PLATE_ICON_DIM * 2]) {
	static const char word[] = "NFS";
	float width = 0.0f;
	for (const char* c = word; *c; c++)
		width += (float)kPlateGlyphW[strchr(kPlateChars, *c) - kPlateChars] + 2.0f;
	for (int y = 0; y < PLATE_ICON_DIM; y++) {
		for (int x = 0; x < PLATE_ICON_DIM; x++) {
			float a = 0.0f;
			for (int k = 0; k < 4; k++) {
				const int px = x * 2 + (k & 1), py = y * 2 + (k >> 1);
				if (!icon_solid(px, py))
					continue;
				// The word is cut out of it too.
				float ink = 0.0f, at = 64.0f - width * 0.5f;
				for (const char* c = word; *c; c++) {
					const int g = (int)(strchr(kPlateChars, *c) - kPlateChars);
					ink += cover(g, (float)px - at, py - 54);
					at += (float)kPlateGlyphW[g] + 2.0f;
				}
				a += ink < 1.0f ? 1.0f - ink : 0.0f;
			}
			unsigned char* o = &la[tiled(x, y, PLATE_ICON_DIM) * 2];
			o[0] = (unsigned char)(a * 63.75f);
			o[1] = 225;
		}
	}
}

bool plate_paint(unsigned char* tex, size_t size, int w, int h, const char* text) {
	char t[PLATE_TEXT_MAX + 1];
	plate_clean(text, t);
	if (!tex || !t[0] || w != PW || h != PH || size != TEX_BYTES)
		return false;
	Rgb* px = (Rgb*)malloc(sizeof(Rgb) * PW * PH);
	float* ink = (float*)calloc(PW * PH, sizeof(float));
	if (!px || !ink) {
		free(px);
		free(ink);
		return false;
	}
	unsigned short* lv = (unsigned short*)tex;
	for (int y = 0; y < PH; y++)
		for (int x = 0; x < PW; x++)
			px[y * PW + x] = unpack(lv[tiled(x, y, PW)]);
	wipe(px);

	// The line's width, squeezed when it is too wide, and centred.
	float width = -LETTER_GAP;
	for (const char* c = t; *c; c++)
		width += (*c == ' ' ? SPACE_W : (float)kPlateGlyphW[strchr(kPlateChars, *c) - kPlateChars]) + LETTER_GAP;
	const float sx = width > (float)TEXT_W ? (float)TEXT_W / width : 1.0f;
	float at = ((float)PW - width * sx) * 0.5f;
	for (const char* c = t; *c; c++) {
		float gw = SPACE_W;
		if (*c != ' ') {
			const int g = (int)(strchr(kPlateChars, *c) - kPlateChars);
			gw = (float)kPlateGlyphW[g];
			for (int y = 0; y < PLATE_GLYPH_H; y++) {
				for (int x = (int)at - 1; x < (int)(at + gw * sx) + 2; x++) {
					if (x < 0 || x >= PW)
						continue;
					const float a = cover(g, ((float)x - at) / sx, y);
					float* o = &ink[(TEXT_TOP - PLATE_GLYPH_PAD + y) * PW + x];
					if (a > *o)
						*o = a;
				}
			}
		}
		at += (gw + LETTER_GAP) * sx;
	}
	// The stamped look of the game's lettering: a bright edge up and to the left of each
	// stroke, then the black face.
	static const Rgb white = { 250.0f, 250.0f, 250.0f }, black = { 4.0f, 6.0f, 6.0f };
	for (int y = ROW_ABOVE; y <= ROW_BELOW; y++) {
		for (int x = 1; x < PW - 1; x++) {
			const float a = ink[(y + 1) * PW + x + 1], b = ink[(y + 2) * PW + x + 1];
			const float hi = a * 0.9f > b * 0.7f ? a * 0.9f : b * 0.7f;
			Rgb* p = &px[y * PW + x];
			*p = mix(mix(*p, white, hi), black, ink[y * PW + x]);
		}
	}
	// Back into the texture, each smaller level from the one above it.
	int lw = PW, lh = PH;
	for (int l = 0; l < LEVELS; l++) {
		for (int y = 0; y < lh; y++)
			for (int x = 0; x < lw; x++)
				lv[tiled(x, y, lw)] = (unsigned short)pack(px[y * lw + x]);
		lv += lw * lh;
		for (int y = 0; y < lh / 2; y++)
			for (int x = 0; x < lw / 2; x++) {
				const Rgb* s = &px[y * 2 * lw + x * 2];
				px[y * (lw / 2) + x] = mix(mix(s[0], s[1], 0.5f), mix(s[lw], s[lw + 1], 0.5f), 0.5f);
			}
		lw /= 2;
		lh /= 2;
	}
	free(px);
	free(ink);
	return true;
}
