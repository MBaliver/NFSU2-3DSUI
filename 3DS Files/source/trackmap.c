#include "trackmap.h"
#include "openroads.h"
#include "texpack.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// Loads one track's city map with its route drawn on it. See trackmap.h.

void trackmap_init(TrackMap* m) {
	memset(m, 0, sizeof(*m));
	m->trackId = -1;
}

void trackmap_free(TrackMap* m) {
	if (m->valid)
		C3D_TexDelete(&m->tex);
	memset(m, 0, sizeof(*m));
	m->trackId = -1;
}

u32 trackmap_texture_hash(int trackId) {
	// Same bStringHash as trackdb_track_name_hash(): seed 0xFFFFFFFF,
	// h = c + h * 0x21. The name is already upper case, so no fold is needed.
	char key[32];
	snprintf(key, sizeof(key), "TRACKMAP%d", trackId);
	u32 h = 0xFFFFFFFFu;
	for (const unsigned char* p = (const unsigned char*)key; *p; p++)
		h = (u32)*p + h * 0x21u;
	return h;
}

void trackmap_rel_path(int trackId, char* out, size_t outSize) {
	snprintf(out, outSize, "TRACKS/TRACKMAP%d.BIN", trackId);
}

// The free-roam map, and where its art lies in the world: the corner at its top left and
// its side, in metres, from the track's record.
#define CITY_TRACK    4000
#define CITY_ORIGIN_X (-3425.43f)
#define CITY_ORIGIN_Y 3287.26f
#define CITY_SPAN     5633.16f

static bool s_extraRoads;

void trackmap_set_extra_roads(bool on) {
	s_extraRoads = on;
}

// Draws one road the way the art has its own: a soft-edged band in the colour of a freeway
// or a street. It only ever lightens, which keeps freeways on top where roads cross.
static void paintRoad(u8* rgba, int w, int h, const OpenRoad* o, const u8 colour[3]) {
	const float px = (float)w / CITY_SPAN; // pixels to a metre
	for (int i = 0; i + 1 < o->count; i++) {
		const OpenRoadPt* a = &o->pts[i];
		const OpenRoadPt* b = &o->pts[i + 1];
		const float ax = (a->x - CITY_ORIGIN_X) * px, ay = (CITY_ORIGIN_Y - a->y) * px;
		const float dx = (b->x - a->x) * px, dy = (a->y - b->y) * px;
		const float half = fmaxf((a->half + b->half) * 0.5f * px, 0.75f), pad = half + 1.0f;
		const int x0 = (int)fmaxf(floorf(fminf(ax, ax + dx) - pad), 0.0f);
		const int y0 = (int)fmaxf(floorf(fminf(ay, ay + dy) - pad), 0.0f);
		const int x1 = (int)fminf(ceilf(fmaxf(ax, ax + dx) + pad), (float)(w - 1));
		const int y1 = (int)fminf(ceilf(fmaxf(ay, ay + dy) + pad), (float)(h - 1));
		for (int y = y0; y <= y1; y++) {
			for (int x = x0; x <= x1; x++) {
				const float ex = (float)x + 0.5f - ax, ey = (float)y + 0.5f - ay;
				const float t = fminf(fmaxf((ex * dx + ey * dy) / (dx * dx + dy * dy), 0.0f), 1.0f);
				const float cover = half + 0.5f - hypotf(ex - dx * t, ey - dy * t);
				if (cover <= 0.0f)
					continue;
				u8* p = rgba + ((size_t)y * w + x) * 4;
				for (int k = 0; k < 3; k++)
					if (colour[k] > p[k])
						p[k] = (u8)(p[k] + (float)(colour[k] - p[k]) * fminf(cover, 1.0f));
			}
		}
	}
}

static void paintExtraRoads(u8* rgba, int w, int h) {
	static const u8 kFreeway[3] = { 221, 219, 221 }, kStreet[3] = { 131, 135, 138 };
	for (int i = 0; i < OPEN_ROAD_COUNT; i++)
		paintRoad(rgba, w, h, open_road(i), i == OPEN_ROAD_STREET ? kStreet : kFreeway);
}

bool trackmap_load(TrackMap* m, const char* filePath, int trackId, int maxDim) {
	const bool extra = s_extraRoads && trackId == CITY_TRACK;
	if (m->valid && m->trackId == trackId && m->extraRoads == extra)
		return true;

	trackmap_free(m);

	// The file is one texture pack, released again as soon as its one texture
	// is decoded.
	TexPack pack;
	if (!texpack_load(filePath, &pack))
		return false;

	u32 hash = trackmap_texture_hash(trackId);
	const TexPackEntry* e = texpack_find(&pack, hash);
	// These packs hold exactly one texture. If its name does not match, take it
	// anyway: the file was chosen by track id, so it cannot be another track's.
	if (!e && pack.count == 1)
		e = &pack.entries[0];
	if (!e) {
		texpack_free(&pack);
		return false;
	}

	// opaqueIfAlphaEmpty: these are DXT3 with an entirely empty alpha channel
	// (see trackmap.h) and would come out fully transparent without it.
	bool ok = texpack_decode_entry_painted(e, maxDim, true, extra ? paintExtraRoads : NULL,
		&m->tex, &m->subtex);
	texpack_free(&pack);
	if (!ok)
		return false;

	m->image.tex = &m->tex;
	m->image.subtex = &m->subtex;
	m->trackId = trackId;
	m->valid = true;
	m->extraRoads = extra;
	return true;
}
