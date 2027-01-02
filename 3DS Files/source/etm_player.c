// etm_player.c -- the Old 3DS edition's movie player; see etm_player.h.
#include "etm_player.h"
#include "dbglog.h"
#include "edition.h"
#include "framepace.h"
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RING_BYTES  (1024u * 1024u)    // over a second of the busiest movie
#define READ_BYTES  (64u * 1024u)
#define TEX_W 512
#define TEX_H 256
#define LATE_FRAMES 30                 // this far behind, go on from a later whole picture

typedef struct {
	char magic[4];
	u16  w, h;
	u32  frames, fpsNum, fpsDen, maxFrame, keyAt, keyCount;
} EtmHeader;

static void elog(const char* msg) {
	dbglog_line("[etm] ", msg);
}

static bool readAll(int fd, void* dst, u32 n) {
	for (u32 got = 0; got < n;) {
		const int r = read(fd, (u8*)dst + got, n - got);
		if (r <= 0)
			return false;
		got += (u32)r;
	}
	return true;
}

// Fills the ring whenever there is room for a read.
static void readThread(void* arg) {
	EtmPlayer* p = arg;
	while (!p->quit) {
		const u32 room = RING_BYTES - (p->head - p->tail);
		u32 n = p->dataEnd - p->fileAt;
		if (n > READ_BYTES)
			n = READ_BYTES;
		if (!n || room < n) {
			LightEvent_Wait(&p->wake);
			continue;
		}
		const u32 at = p->head % RING_BYTES;
		if (n > RING_BYTES - at)
			n = RING_BYTES - at;
		if (!readAll(p->fd, p->ring + at, n)) {
			p->readFailed = true;
			return;
		}
		p->fileAt += n;
		__dmb();
		p->head += n;
	}
}

static bool startReader(EtmPlayer* p) {
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	p->quit = false;
	LightEvent_Init(&p->wake, RESET_ONESHOT);
	// Above the main thread, whose core it may share: it only waits on the card.
	p->thread = threadCreate(readThread, p, 8 * 1024, prio > 0x19 ? prio - 1 : prio,
		EDITION_WORKER_CORE, false);
	return p->thread != NULL;
}

static void stopReader(EtmPlayer* p) {
	if (!p->thread)
		return;
	p->quit = true;
	LightEvent_Signal(&p->wake);
	threadJoin(p->thread, U64_MAX);
	threadFree(p->thread);
	p->thread = NULL;
}

// Copies `n` bytes out of the ring, `skip` bytes past the read point.
static void peek(const EtmPlayer* p, u32 skip, void* dst, u32 n) {
	const u32 at = (p->tail + skip) % RING_BYTES;
	const u32 first = n < RING_BYTES - at ? n : RING_BYTES - at;
	memcpy(dst, p->ring + at, first);
	memcpy((u8*)dst + first, p->ring, n - first);
}

static void release(EtmPlayer* p) {
	stopReader(p);
	if (p->fd >= 0)
		close(p->fd);
	free(p->ring);
	free(p->keys);
	free(p->frame);
	// The last frame may still be drawing it.
	framepace_free_after_gpu(p->tex.data);
	memset(p, 0, sizeof(*p));
	p->fd = -1;
}

bool etm_player_open(EtmPlayer* p, const char* path) {
	char b[300];
	memset(p, 0, sizeof(*p));
	p->fd = open(path, O_RDONLY);
	if (p->fd < 0)
		return false;
	EtmHeader h;
	if (!readAll(p->fd, &h, sizeof(h)) || memcmp(h.magic, "ETM1", 4) != 0 ||
			!h.w || h.w > TEX_W || (h.w & 7) || !h.h || h.h > TEX_H || (h.h & 7) ||
			!h.frames || !h.fpsNum || !h.fpsDen || h.maxFrame > RING_BYTES / 4 ||
			!h.keyCount || h.keyCount > h.frames || h.keyAt <= sizeof(h)) {
		snprintf(b, sizeof(b), "%s: bad header", path);
		elog(b);
		release(p);
		return false;
	}
	p->picW = h.w;
	p->picH = h.h;
	p->fps = (double)h.fpsNum / h.fpsDen;
	p->frameCount = h.frames;
	p->maxFrame = h.maxFrame;
	p->dataEnd = h.keyAt;
	p->fileAt = sizeof(h);
	p->keyCount = h.keyCount;
	p->keys = malloc(h.keyCount * 8);
	p->ring = memalign(0x40, RING_BYTES);
	p->frame = memalign(8, h.maxFrame + 8);   // read in at +4, which puts the blocks on 8
	if (!p->keys || !p->ring || !p->frame ||
			lseek(p->fd, (off_t)h.keyAt, SEEK_SET) < 0 || !readAll(p->fd, p->keys, h.keyCount * 8) ||
			lseek(p->fd, (off_t)sizeof(h), SEEK_SET) < 0 ||
			!C3D_TexInit(&p->tex, TEX_W, TEX_H, GPU_ETC1) || !startReader(p)) {
		snprintf(b, sizeof(b), "%s: no memory, or a short file", path);
		elog(b);
		release(p);
		return false;
	}
	memset(p->tex.data, 0, p->tex.size);
	C3D_TexSetFilter(&p->tex, GPU_LINEAR, GPU_LINEAR);
	p->sub = (Tex3DS_SubTexture){ (u16)h.w, (u16)h.h, 0.0f, 1.0f, (float)h.w / TEX_W,
		1.0f - (float)h.h / TEX_H };
	p->image = (C2D_Image){ &p->tex, &p->sub };
	return true;
}

// Copies a frame's blocks into the texture. False when the frame does not add up.
static bool putFrame(EtmPlayer* p, u32 size) {
	const int tilesX = p->picW / 8, tilesY = p->picH / 8;
	const u32 mapBytes = ((u32)(tilesX * tilesY) + 7u) & ~7u;
	if (size < 4 + mapBytes)
		return false;
	const u8* map = p->frame + 8;
	const u64* src = (const u64*)(map + mapBytes);
	const u64* end = (const u64*)(p->frame + 4 + size);
	u64* row = p->tex.data;
	for (int y = 0; y < tilesY; y++, row += TEX_W / 8 * 4) {
		u64* dst = row;
		for (int x = 0; x < tilesX; x++, dst += 4) {
			const u32 m = *map++;
			if (!m)
				continue;
			if (src + 4 > end && src + __builtin_popcount(m & 15) > end)
				return false;
			if (m & 1) dst[0] = *src++;
			if (m & 2) dst[1] = *src++;
			if (m & 4) dst[2] = *src++;
			if (m & 8) dst[3] = *src++;
		}
	}
	return true;
}

// Moves to the last whole picture at or before `want`, if that is ahead.
static void catchUp(EtmPlayer* p, unsigned want) {
	u32 k = p->keyCount;
	while (k-- > 0)
		if (p->keys[k * 2] <= want)
			break;
	if (k >= p->keyCount || p->keys[k * 2] <= p->frames_decoded)
		return;
	stopReader(p);
	p->head = p->tail = 0;
	p->fileAt = p->keys[k * 2 + 1];
	if (p->readFailed || lseek(p->fd, (off_t)p->fileAt, SEEK_SET) < 0 || !startReader(p)) {
		p->readFailed = true;
		return;
	}
	p->skipped += p->keys[k * 2] - p->frames_decoded;
	p->frames_decoded = p->keys[k * 2];
}

bool etm_player_advance(EtmPlayer* p, unsigned want) {
	if (p->frames_decoded >= p->frameCount || want > p->frameCount + LATE_FRAMES)
		return false;
	if (want > p->frames_decoded + LATE_FRAMES)
		catchUp(p, want);
	const u64 t0 = svcGetSystemTick();
	bool any = false;
	while (p->frames_decoded <= want && p->frames_decoded < p->frameCount) {
		const u32 have = p->head - p->tail;
		__dmb();
		u32 size = 0;
		if (have >= 4)
			peek(p, 0, &size, 4);
		if (size > p->maxFrame) {
			elog("a frame is longer than the header allows: stopped");
			return false;
		}
		if (have < 4 || have < 4 + size) {
			if (p->readFailed) {
				elog("the card stopped answering: stopped");
				return false;
			}
			p->waits++;
			break;
		}
		peek(p, 4, p->frame + 4, size);
		p->tail += 4 + size;
		LightEvent_Signal(&p->wake);
		if (!putFrame(p, size)) {
			elog("a frame is cut short: stopped");
			return false;
		}
		p->frames_decoded++;
		p->shown++;
		any = true;
	}
	if (any) {
		C3D_TexFlush(&p->tex);
		p->tex_ready = true;
		const u64 t = svcGetSystemTick() - t0;
		p->ticks += t;
		if (t > p->ticksMax)
			p->ticksMax = t;
	}
	return true;
}

void etm_player_draw(EtmPlayer* p, float x, float y, float w, float h) {
	if (p->tex_ready)
		C2D_DrawImageAt(p->image, x, y, 0.5f, NULL, w / p->picW, h / p->picH);
}

void etm_player_close(EtmPlayer* p) {
	if (p->shown) {
		const double ms = SYSCLOCK_ARM11 / 1000.0;
		char b[160];
		snprintf(b, sizeof(b), "%u of %lu frames, %.2f ms avg / %.2f ms max, %u waits for the card, "
			"%u skipped", p->shown, (unsigned long)p->frameCount, p->ticks / ms / p->shown,
			p->ticksMax / ms, p->waits, p->skipped);
		elog(b);
	}
	release(p);
}
