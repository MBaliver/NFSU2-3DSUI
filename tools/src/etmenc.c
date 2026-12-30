/* etmenc -- makes an .etm movie, the Old 3DS edition's format, from raw pictures.
 *
 *   etmenc <width> <height> <fps num> <fps den> <out.etm> < rgb24 frames
 *
 * tools/fmv_etm_pack.py runs it and describes the file. Built with
 *   cc -O3 -o tools/bin/etmenc tools/src/etmenc.c -lm
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

/* Frames between whole pictures: where a player that is late can go on from. */
#define KEY_EVERY 300
/* A block stays as it is while its weighted square error is no more than this. */
#define KEEP_ERROR (12 * 16 * 10)

static const int kTable[8][2] = {
	{ 2, 8 }, { 5, 17 }, { 9, 29 }, { 13, 42 }, { 18, 60 }, { 24, 80 }, { 33, 106 }, { 47, 183 },
};
static const int kWeight[3] = { 3, 6, 1 };

static int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* One half of a block: its base colour, table and eight pixel codes. */
typedef struct {
	int q[3], table, err;
	uint8_t code[8], rgb[8][3];
} Half;

static int expand(int q, int bits) { return bits == 5 ? q << 3 | q >> 2 : q * 17; }

/* Tries every table on base colour `q`, and keeps the best in `h`. */
static void tryBase(const int px[8][3], const int q[3], int bits, Half *h) {
	const int c[3] = { expand(q[0], bits), expand(q[1], bits), expand(q[2], bits) };
	for (int t = 0; t < 8; t++) {
		const int a = kTable[t][0], b = kTable[t][1];
		const int mod[4] = { a, b, -a, -b };
		int col[4][3];
		for (int k = 0; k < 4; k++)
			for (int j = 0; j < 3; j++)
				col[k][j] = clamp(c[j] + mod[k]);
		int err = 0;
		uint8_t code[8];
		for (int i = 0; i < 8 && err < h->err; i++) {
			int best = 1 << 30, at = 0;
			for (int k = 0; k < 4; k++) {
				const int r = px[i][0] - col[k][0], g = px[i][1] - col[k][1], u = px[i][2] - col[k][2];
				const int d = kWeight[0] * r * r + kWeight[1] * g * g + kWeight[2] * u * u;
				if (d < best) {
					best = d;
					at = k;
				}
			}
			code[i] = (uint8_t)at;
			err += best;
		}
		if (err >= h->err)
			continue;
		h->err = err;
		h->table = t;
		memcpy(h->q, q, sizeof(h->q));
		memcpy(h->code, code, sizeof(code));
		for (int i = 0; i < 8; i++)
			for (int j = 0; j < 3; j++)
				h->rgb[i][j] = (uint8_t)col[code[i]][j];
	}
}

/* Encodes 16 pixels, row by row. Fills `out` with what the GPU will show and returns
 * the weighted square error. */
static int encodeBlock(const uint8_t px[16][3], uint8_t out[16][3], uint64_t *bits64) {
	int best = 1 << 30;
	for (int flip = 0; flip < 2; flip++) {
		int at[2][8], n[2] = { 0, 0 }, half[2][8][3], sum[2][3] = { { 0 } };
		for (int i = 0; i < 16; i++) {
			const int s = flip ? i >> 3 : (i & 3) >> 1;
			for (int j = 0; j < 3; j++)
				sum[s][j] += half[s][n[s]][j] = px[i][j];
			at[s][n[s]++] = i;
		}
		for (int bits = 5; bits >= 4; bits--) {
			const int top = (1 << bits) - 1;
			Half h[2];
			for (int s = 0; s < 2; s++) {
				h[s].err = 1 << 29;
				for (int step = 0; step < 3; step++) {
					int q[3];
					for (int j = 0; j < 3; j++) {
						q[j] = (sum[s][j] * top + 1020) / 2040 + (step == 2 ? -1 : step);
						q[j] = q[j] < 0 ? 0 : q[j] > top ? top : q[j];
					}
					tryBase(half[s], q, bits, &h[s]);
				}
			}
			if (h[0].err + h[1].err >= best)
				continue;
			if (bits == 5) {
				int fits = 1;
				for (int j = 0; j < 3; j++) {
					const int d = h[1].q[j] - h[0].q[j];
					fits &= d >= -4 && d <= 3;
				}
				if (!fits)
					continue;
			}
			best = h[0].err + h[1].err;
			uint64_t v = (uint64_t)((bits == 5 ? 2 : 0) | flip) << 32 |
				(uint64_t)h[0].table << 37 | (uint64_t)h[1].table << 34;
			for (int j = 0; j < 3; j++) {
				const int a = h[0].q[j], b = h[1].q[j];
				v |= (uint64_t)(bits == 5 ? a << 3 | ((b - a) & 7) : a << 4 | b) << (56 - 8 * j);
			}
			for (int s = 0; s < 2; s++)
				for (int i = 0; i < 8; i++) {
					const int p = at[s][i], bit = (p & 3) * 4 + (p >> 2);   /* down the columns */
					v |= (uint64_t)(h[s].code[i] & 1) << bit | (uint64_t)(h[s].code[i] >> 1) << (bit + 16);
					memcpy(out[p], h[s].rgb[i], 3);
				}
			*bits64 = v;
		}
	}
	return best;
}

static void put32(uint8_t *p, uint32_t v) {
	for (int i = 0; i < 4; i++)
		p[i] = (uint8_t)(v >> (8 * i));
}

static int fail(const char *what) {
	fprintf(stderr, "etmenc: %s\n", what);
	return 1;
}

int main(int argc, char **argv) {
	if (argc != 6)
		return fail("usage: etmenc <width> <height> <fps num> <fps den> <out.etm> < rgb24 frames");
#ifdef _WIN32
	_setmode(_fileno(stdin), _O_BINARY);
#endif
	const int w = atoi(argv[1]), h = atoi(argv[2]);
	if (w < 8 || h < 8 || w > 512 || h > 256 || (w & 7) || (h & 7))
		return fail("the size must be a multiple of 8, at most 512x256");
	const int tiles = w / 8 * (h / 8), mapBytes = (tiles + 7) & ~7;
	const size_t size = (size_t)w * h * 3;
	uint8_t *in = malloc(size), *held = calloc(1, size), *frame = malloc(8 + mapBytes + tiles * 32);
	uint32_t *keys = NULL, frames = 0, largest = 0, keyCount = 0, at = 32;
	double sse = 0;
	FILE *f = fopen(argv[5], "wb");
	if (!in || !held || !frame || !f)
		return fail("cannot write the file");
	uint8_t head[32] = { 0 };
	fwrite(head, 1, sizeof(head), f);
	while (fread(in, 1, size, stdin) == size) {
		const int key = frames % KEY_EVERY == 0;
		if (key) {
			keys = realloc(keys, (keyCount + 1) * 8);
			if (!keys)
				return fail("out of memory");
			keys[keyCount * 2] = frames;
			keys[keyCount++ * 2 + 1] = at;
		}
		uint8_t *map = frame + 8, *o = map + mapBytes;
		memset(frame, 0, 8 + mapBytes);
		frame[4] = (uint8_t)key;
		for (int t = 0; t < tiles; t++)
			for (int b = 0; b < 4; b++) {
				const int x = t % (w / 8) * 8 + (b & 1) * 4, y = t / (w / 8) * 8 + (b >> 1) * 4;
				uint8_t px[16][3], old[16][3], now[16][3];
				int64_t err = 0;
				for (int i = 0; i < 4; i++) {
					memcpy(px[i * 4], in + ((size_t)(y + i) * w + x) * 3, 12);
					memcpy(old[i * 4], held + ((size_t)(y + i) * w + x) * 3, 12);
				}
				for (int i = 0; i < 16; i++)
					for (int j = 0; j < 3; j++) {
						const int d = px[i][j] - old[i][j];
						err += kWeight[j] * d * d;
					}
				if (!key && err <= KEEP_ERROR)
					continue;
				uint64_t v = 0;
				const int64_t got = encodeBlock((const uint8_t (*)[3])px, now, &v);
				if (!key && got * 11 >= err * 10)
					continue;
				map[t] |= (uint8_t)(1 << b);
				put32(o, (uint32_t)v);
				put32(o + 4, (uint32_t)(v >> 32));
				o += 8;
				for (int i = 0; i < 4; i++)
					memcpy(held + ((size_t)(y + i) * w + x) * 3, now[i * 4], 12);
			}
		for (size_t i = 0; i < size; i++)
			sse += (double)((in[i] - held[i]) * (in[i] - held[i]));
		const uint32_t n = (uint32_t)(o - frame);
		put32(frame, n - 4);
		if (n - 4 > largest)
			largest = n - 4;
		if (fwrite(frame, 1, n, f) != n)
			return fail("cannot write the file");
		at += n;
		frames++;
	}
	if (!frames)
		return fail("no pictures came in");
	for (uint32_t i = 0; i < keyCount * 2; i++) {
		put32(frame, keys[i]);
		fwrite(frame, 1, 4, f);
	}
	memcpy(head, "ETM1", 4);
	put32(head + 4, (uint32_t)(w | h << 16));
	put32(head + 8, frames);
	put32(head + 12, (uint32_t)atoi(argv[3]));
	put32(head + 16, (uint32_t)atoi(argv[4]));
	put32(head + 20, largest);
	put32(head + 24, at);
	put32(head + 28, keyCount);
	if (fseek(f, 0, SEEK_SET) || fwrite(head, 1, 32, f) != 32 || fclose(f))
		return fail("cannot write the file");
	printf("%u frames, PSNR %.1f dB\n", frames, 10 * log10(65025.0 / (sse / frames / size + 1e-9)));
	return 0;
}
