#include "minimap.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texpack.h"

// The bottom-screen minimap. minimap.h describes the placement, markers, ring and GPS.

// Texture hashes: bStringHash of the names in Global\HudTexturesGlobal.tpk.
#define MM_HASH_MASK   0x40CDC515u // MINIMAP_MASK,             256x256 DXT3
#define MM_HASH_BORDER 0x92A75587u // MINIMAP_BORDER,           128x128 DXT3
#define MM_HASH_NORTH  0xF2A54430u // MINIMAP_NORTH_INDICATOR,   32x16  DXT3
#define MM_HASH_CAR    MINIMAP_ICON_CAR // 16x16 DXT3, the player and AI art

#define MM_HASH_SHOP   MINIMAP_ICON_SAFE_HOUSE

#define MM_HASH_EVENT  MINIMAP_ICON_CIRCUIT
#define MM_HASH_SPON   MINIMAP_ICON_CROSS
#define MM_HASH_STAR   MINIMAP_ICON_STAR

// The GPS rings' art, and the search group's satellite, the one texture here that
// comes from InGameFreeRoam.bun.
#define MM_HASH_GPS    0xE2848973u // MINIMAP_GPS_SELECTOR
#define MM_HASH_SAT    0xEED72BCEu // ICON_SATELLITE

typedef enum {
	MM_MASK, MM_BORDER, MM_NORTH, MM_CAR, MM_SHOP, MM_EVENT, MM_SPON, MM_GPS, MM_STAR,
	// From InGameFreeRoam.bun; everything before it is InGameCommon.bun's.
	MM_SAT,
	MM_COUNT
} MinimapTex;

static const u32 kTexHash[MM_COUNT] = {
	MM_HASH_MASK, MM_HASH_BORDER, MM_HASH_NORTH, MM_HASH_CAR, MM_HASH_SHOP,
	MM_HASH_EVENT, MM_HASH_SPON, MM_HASH_GPS, MM_HASH_STAR, MM_HASH_SAT,
};

// The compass and car icons' sizes: HUD_SingleRace.fng's canvas units, drawn as pixels.
#define MM_NORTH_W 32.0f
#define MM_NORTH_H 16.0f
#define MM_CAR_W   12.0f
#define MM_CAR_H   16.0f
// C2D_Color32's packing as a constant expression, for the table below.
#define MM_RGBA(r, g, b, a) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))

// Each element type's colour, from its widget in HUD_SingleRace.fng.
static const u32 kElementColor[MINIMAP_ELEM_COUNT] = {
	[MINIMAP_ELEM_NONE]            = 0xFFFFFFFFu,
	[2]                            = 0xFFFFFFFFu,
	[MINIMAP_ELEM_STARTLINE]       = MM_RGBA(192, 192, 192, 255),
	[MINIMAP_ELEM_AIRACER]         = MM_RGBA(207, 128,  48, 255),
	[MINIMAP_ELEM_PLAYERCAR]       = MM_RGBA( 48, 207,  48, 255),
	// From the widget's "Static" script, which every showcase zone plays. Its authored
	// colour is never seen.
	[MINIMAP_ELEM_SHOWCASE]        = MM_RGBA(210, 195,  25, 255),
	[MINIMAP_ELEM_CRIB]            = MM_RGBA( 91,   2, 125, 255),
	[MINIMAP_ELEM_PAINTSHOP]       = MM_RGBA(114,  16,  29, 255),
	[MINIMAP_ELEM_PARTSSHOP]       = MM_RGBA( 16, 112,  16, 255),
	[MINIMAP_ELEM_ICESHOP]         = MM_RGBA(128, 128,   0, 255),
	[MINIMAP_ELEM_PERFORMANCESHOP] = MM_RGBA( 43, 100, 164, 255),
	[MINIMAP_ELEM_CARLOT]          = MM_RGBA( 82, 163, 163, 255),
	[MINIMAP_ELEM_CIRCUITEVENT]    = MM_RGBA(165,  60, 233, 255),
	[MINIMAP_ELEM_DRAGEVENT]       = MM_RGBA( 50, 130, 200, 255),
	[MINIMAP_ELEM_STREETEVENT]     = MM_RGBA(130, 190, 230, 255),
	[MINIMAP_ELEM_DRIFTEVENT]      = MM_RGBA(202, 244, 138, 255),
	[MINIMAP_ELEM_SPRINTEVENT]     = MM_RGBA( 14, 156,  14, 255),
	[MINIMAP_ELEM_URLEVENT]        = MM_RGBA(190, 180,  45, 255),
	[MINIMAP_ELEM_SUVEVENT]        = MM_RGBA(207, 128,  48, 255),
};

// The other markers' authored size, drawn as pixels in the same way.
#define MM_MARKER_W 14.5f
#define MM_MARKER_H 14.5f
// How solid the ring is drawn. PORT: a value picked by eye. The art's own alpha is made for
// the 3D view and reads as a dark haze over this panel's black, so it is rescaled to opaque
// at load and brought back down here.
#define MM_BORDER_ALPHA 112

// The ring's quarter is not centred on its tile. As fractions of the tile's size: how far
// its centre is from the tile's, on both axes, and the radius of its outer edge.
#define MM_BORDER_ARC_C 0.125f  // 16 / 128, tile centre -> arc centre
#define MM_BORDER_ARC_R 0.625f  // 80 / 128, arc centre -> the ring's outer edge

// How far the north indicator sits from the centre, as a fraction of the widget: on the
// ring. It travels round with north as the map turns.
#define MM_NORTH_R 0.5625f // 72 / 128 of the widget, centre -> the indicator

// Its colour. The .fng stores colour bytes in the opposite order to MM_RGBA's.
#define MM_NORTH_COLOR MM_RGBA(207, 128, 48, 200)

// Where an off-map icon is pinned, in windows from the centre: the disc's edge. PORT:
// retail's 0.55 puts it on the ring, which is much fainter there.
#define MM_PIN 0.50f

// How far away an icon may be and still show, in windows, with the GPS idle and engaged.
#define MM_LIMIT_IDLE 1.0f  // 0x80327B0C
#define MM_LIMIT_GPS  10.0f // 0x80327B1C

// The GPS rings' script (0x03826A28): 1600 ms, looping, linear. Ring A and ring B have
// their own alpha and size keys below; the sizes are drawn as pixels, times the group's
// scale.
#define MM_GPS_LOOP_MS 1600u
#define MM_GPS_SCALE   0.8f
#define MM_GPS_RING_DY 1.0f
// The rings' retail colour, with alpha 0 for the script's to be ORed in.
#define MM_GPS_COLOR   MM_RGBA(0, 128, 255, 0)
// PORT: the colour in use, which minimap_set_gps_colour() changes.
static u32 s_gpsColor = MM_GPS_COLOR;

static bool s_square = false;
static float s_pinTop = 0.0f, s_pinRight = 0.0f, s_pinBottom = 0.0f, s_pinLeft = 0.0f;

void minimap_set_square(bool square) {
	s_square = square;
}

void minimap_set_pin_margins(float top, float right, float bottom, float left) {
	s_pinTop    = top    > 0.0f ? top    : 0.0f;
	s_pinRight  = right  > 0.0f ? right  : 0.0f;
	s_pinBottom = bottom > 0.0f ? bottom : 0.0f;
	s_pinLeft   = left   > 0.0f ? left   : 0.0f;
}

// How far in a pinned car icon (a panned view) and the north indicator sit.
#define MM_SQ_PIN_PAD   9.0f

// PORT (the user, 2026-11-26, after a round of mockups): on the square
// panel a fixed marker off the map is not pulled in to sit whole inside the
// edge -- that read as the place being right there. It goes where its true
// bearing from the car first meets something that hides the map (the
// screen's edge, the GPS strip's band, a HUD chip or button) and is drawn
// centred on that line and cut by it: half an icon cannot be on the map, and
// the cut is the rectangle's stand-in for retail's ring. No pointer, no rim.
// Rivals never do this: off the map they are not drawn, and zooming out is
// how they are found.
#define MM_WALL_MAX 12
static float s_walls[MM_WALL_MAX][4]; // x0, y0, x1, y1, screen pixels
static int s_wallN;

void minimap_set_pin_walls(const float (*rects)[4], int n) {
	s_wallN = 0;
	for (int i = 0; i < n && s_wallN < MM_WALL_MAX; i++) {
		if (rects[i][2] <= rects[i][0] || rects[i][3] <= rects[i][1])
			continue;
		for (int k = 0; k < 4; k++)
			s_walls[s_wallN][k] = rects[i][k];
		s_wallN++;
	}
}

// Liang-Barsky: where the segment (cx, cy) + t (dx, dy), t in (0, 1],
// enters the rect, and through which side (0 left, 1 right, 2 top, 3 bottom).
static bool mmSegEnter(float cx, float cy, float dx, float dy, const float* r,
		float* tOut, int* side) {
	const float p[4] = { -dx, dx, -dy, dy };
	const float q[4] = { cx - r[0], r[2] - cx, cy - r[1], r[3] - cy };
	float t0 = 0.0f, t1 = 1.0f;
	int s0 = -1;
	for (int i = 0; i < 4; i++) {
		if (p[i] == 0.0f) {
			if (q[i] < 0.0f)
				return false;
			continue;
		}
		const float t = q[i] / p[i];
		if (p[i] < 0.0f) {
			if (t > t1)
				return false;
			if (t > t0) {
				t0 = t;
				s0 = i;
			}
		} else {
			if (t < t0)
				return false;
			if (t < t1)
				t1 = t;
		}
	}
	if (s0 < 0 || t0 <= 0.0f)
		return false;
	*tOut = t0;
	*side = s0;
	return true;
}

// The straddle. (u, v) is the marker and (cu, cv) the car, both relative to
// the panel's centre; the panel is w x h with the GPS strip's band at the
// bottom. Returns false when the marker is on the map as it is (drawn
// whole). Otherwise (du, dv) is its centre on the cut and clip[] the part of
// the screen that keeps the map's side of it.
static bool mmStraddle(float u, float v, float cu, float cv, float px, float py,
		float w, float h, float* du, float* dv, float clip[4]) {
	const float x0 = -w * 0.5f, x1 = w * 0.5f, y0 = -h * 0.5f;
	const float y1 = h * 0.5f - s_pinBottom;
	bool hidden = u < x0 || u > x1 || v < y0 || v > y1;
	for (int i = 0; !hidden && i < s_wallN; i++) {
		const float* r = s_walls[i];
		const float wu = u + px, wv = v + py;
		hidden = wu >= r[0] && wu <= r[2] && wv >= r[1] && wv <= r[3];
	}
	if (!hidden)
		return false;
	const float dx = u - cu, dy = v - cv;
	float t = 1.0f;
	// The map's own bounds, left from the inside.
	if (dx > 0.0f && (x1 - cu) / dx < t) t = (x1 - cu) / dx;
	if (dx < 0.0f && (x0 - cu) / dx < t) t = (x0 - cu) / dx;
	if (dy > 0.0f && (y1 - cv) / dy < t) t = (y1 - cv) / dy;
	if (dy < 0.0f && (y0 - cv) / dy < t) t = (y0 - cv) / dy;
	if (t < 0.0f)
		t = 0.0f;
	clip[0] = px + x0;
	clip[1] = py + y0;
	clip[2] = px + x1;
	clip[3] = py + y1;
	// The HUD's chips and buttons, entered from the map's side.
	for (int i = 0; i < s_wallN; i++) {
		float te;
		int side;
		if (!mmSegEnter(cu + px, cv + py, dx, dy, s_walls[i], &te, &side) || te >= t)
			continue;
		t = te;
		clip[0] = px + x0;
		clip[1] = py + y0;
		clip[2] = px + x1;
		clip[3] = py + y1;
		const float* r = s_walls[i];
		if (side == 0) clip[2] = r[0];
		else if (side == 1) clip[0] = r[2];
		else if (side == 2) clip[3] = r[1];
		else clip[1] = r[3];
	}
	*du = cu + dx * t;
	*dv = cv + dy * t;
	return true;
}

// PORT: AutoFrame (the same round of mockups). While the GPS has a target
// and the view is not panned by hand, the camera slides the car off centre
// -- at most MM_AF_MAX_X across and MM_AF_MAX_Y up or down -- and borrows up
// to two zoom-out steps (the buttons' own 0.8) so the target sits whole on
// the map, inside the frame below. When even that does not fit it lets go
// and the target is straddled like any other marker. Eased, about half a
// second.
#define MM_AF_MAX_X   60.0f
#define MM_AF_MAX_Y   48.0f
#define MM_AF_LEFT    18.0f  // the frame, in from the panel's left edge
#define MM_AF_RIGHT   52.0f  // ... its right edge (the zoom column)
#define MM_AF_TOP     12.0f  // ... below the chip row's margin
#define MM_AF_BOTTOM  16.0f  // ... above the strip's band
#define MM_AF_EASE    0.12f

static bool mmFitAxis(float lo, float hi, float lim, float* out) {
	if (lo > hi)
		return false;
	const float v = lo > 0.0f ? lo : (hi < 0.0f ? hi : 0.0f);
	if (fabsf(v) > lim)
		return false;
	*out = v;
	return true;
}

// Pin box bounds relative to the panel centre (cx, cy), respecting any HUD
// strip margins set via minimap_set_pin_margins().
static void mmPinBounds(float w, float h, float pad,
		float* minU, float* maxU, float* minV, float* maxV) {
	*minU = -w * 0.5f + s_pinLeft   + pad;
	*maxU =  w * 0.5f - s_pinRight  - pad;
	*minV = -h * 0.5f + s_pinTop    + pad;
	*maxV =  h * 0.5f - s_pinBottom - pad;
	if (*minU > 0.0f) *minU = 0.0f;
	if (*maxU < 0.0f) *maxU = 0.0f;
	if (*minV > 0.0f) *minV = 0.0f;
	if (*maxV < 0.0f) *maxV = 0.0f;
}

// Pulls (u, v) in along its own ray from (0, 0) until it lies inside
// [minU, maxU] x [minV, maxV] -- the square panel's stand-in for mmPlace()'s
// pin circle.
//
// False past the limit, measured from the panel's own edges, not from the
// car. Retail's limit is `limit` windows from the car over a disc whose rim
// is half a window out, so it reaches (limit - 0.5) windows past the rim; the
// panel (halfW x halfH about the car) gets that same reach past its sides and
// corners. Testing the car's distance instead was the disc's rule left over
// on the rectangle: icons came and went on an invisible circle, and one in a
// corner of the map, on screen, was not drawn at all.
static bool mmPlaceRect(float u, float v, float windowPx, float limit,
		float halfW, float halfH,
		float minU, float maxU, float minV, float maxV, float* du, float* dv) {
	const float ex = fabsf(u) - halfW, ey = fabsf(v) - halfH;
	const float ox = ex > 0.0f ? ex : 0.0f, oy = ey > 0.0f ? ey : 0.0f;
	const float reach = (limit - 0.5f) * windowPx;
	if (ox * ox + oy * oy >= reach * reach)
		return false;
	float k = 1.0f;
	if (u > maxU && maxU > 0.0f) {
		const float t = maxU / u;
		if (t < k) k = t;
	} else if (u < minU && minU < 0.0f) {
		const float t = minU / u;
		if (t < k) k = t;
	}
	if (v > maxV && maxV > 0.0f) {
		const float t = maxV / v;
		if (t < k) k = t;
	} else if (v < minV && minV < 0.0f) {
		const float t = minV / v;
		if (t < k) k = t;
	}
	*du = u * k;
	*dv = v * k;
	return true;
}

void minimap_set_gps_colour(u32 rgb) {
	s_gpsColor = MM_RGBA((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu, 0);
}
// The two rings' key times (ms), alphas and sizes.
static const float kRingAMs[5]    = { 0.0f, 200.0f, 600.0f, 1200.0f, 1600.0f };
static const float kRingAAlpha[5] = { 0.0f, 255.0f, 180.0f, 0.0f, 0.0f };
static const float kRingASize[5]  = { 28.75f, 37.833f, 56.0f, 70.0f, 70.0f };
static const float kRingBMs[4]    = { 0.0f, 400.0f, 1000.0f, 1600.0f };
static const float kRingBAlpha[4] = { 0.0f, 255.0f, 180.0f, 0.0f };
static const float kRingBSize[4]  = { 28.75f, 28.75f, 56.0f, 70.0f };

struct Minimap {
	TrackMap map;
	C3D_Tex tex[MM_COUNT];
	Tex3DS_SubTexture sub[MM_COUNT];
	C2D_Image img[MM_COUNT];
	bool texValid[MM_COUNT];

	// The part of the map art on show, rebuilt every frame from the panel's centre.
	// map.subtex stays the whole picture.
	Tex3DS_SubTexture window;
	C2D_Image windowImg;

	float originX, originY, span, zoom;

	// Touch panning (minimap_pan_px): the view's offset from the car in world
	// units, and what the last draw used to turn pixels into world units.
	float panX, panY;
	float lastAngle, lastPerArt;
	float lastCarX, lastCarY;
	float viewZoom;                  // minimap_set_view_zoom, 0 = 1
	float lastCx, lastCy, lastViewX, lastViewY;
	float lastX0, lastY0, lastX1, lastY1;
	float lastLimit, lastShortAxis;
	float lastPinMinU, lastPinMaxU, lastPinMinV, lastPinMaxV;
	bool  drawn, lastSquare;
	// AutoFrame's eased camera shift (panel px) and borrowed zoom (1, 0.8,
	// 0.64), and where the car was drawn relative to the panel's centre.
	float afX, afY, afB;
	float lastCarU, lastCarV;
};

static bool mmPlace(float u, float v, float windowPx, float limit, float radius,
	float pad, float* du, float* dv);

void minimap_set_view_zoom(Minimap* m, float z) {
	if (m)
		m->viewZoom = z;
}

float minimap_view_zoom(const Minimap* m) {
	return m && m->viewZoom > 0.0f ? m->viewZoom : 1.0f;
}

bool minimap_world_to_panel(const Minimap* m, float wx, float wy, float* sx, float* sy) {
	if (!m || !m->drawn || m->span <= 0.0f)
		return false;
	const float u = ((wx - m->lastViewX) / m->span) * m->lastPerArt;
	const float v = ((m->lastViewY - wy) / m->span) * m->lastPerArt;
	const float c = cosf(m->lastAngle), sn = sinf(m->lastAngle);
	*sx = m->lastCx + u * c - v * sn;
	*sy = m->lastCy + u * sn + v * c;
	return *sx >= m->lastX0 && *sx < m->lastX1 && *sy >= m->lastY0 && *sy < m->lastY1;
}

bool minimap_marker_to_panel(const Minimap* m, float wx, float wy, float* sx, float* sy) {
	if (!m || !m->drawn || m->span <= 0.0f || m->lastPerArt <= 0.0f)
		return false;
	const float u = ((wx - m->lastViewX) / m->span) * m->lastPerArt;
	const float v = ((m->lastViewY - wy) / m->span) * m->lastPerArt;
	const float c = cosf(m->lastAngle), sn = sinf(m->lastAngle);
	const float ru = u * c - v * sn;
	const float rv = u * sn + v * c;
	float du, dv;
	if (m->lastSquare
			? !mmPlaceRect(ru, rv, m->lastShortAxis, m->lastLimit,
				(m->lastX1 - m->lastX0) * 0.5f, (m->lastY1 - m->lastY0) * 0.5f,
				m->lastPinMinU, m->lastPinMaxU, m->lastPinMinV, m->lastPinMaxV, &du, &dv)
			: !mmPlace(ru, rv, m->lastShortAxis, m->lastLimit,
				MM_PIN * m->lastShortAxis, 0.0f, &du, &dv))
		return false;
	if (m->lastSquare) {
		// Where minimap_draw() put it: whole, or straddling its cut.
		float clip[4];
		du = ru;
		dv = rv;
		mmStraddle(ru, rv, m->lastCarU, m->lastCarV, m->lastCx, m->lastCy,
			m->lastX1 - m->lastX0, m->lastY1 - m->lastY0, &du, &dv, clip);
	}
	*sx = m->lastCx + du;
	*sy = m->lastCy + dv;
	return true;
}

void minimap_pan_px(Minimap* m, float dxPx, float dyPx) {
	if (!m || m->lastPerArt <= 0.0f || m->span <= 0.0f)
		return;
	// The content is turned by lastAngle: screen = R(a) (u, v). Moving the
	// view by the finger's opposite and turning it back gives (u, v), and
	// (u, v) is world (dX, -dY) over span times perArt.
	const float c = cosf(m->lastAngle), sn = sinf(m->lastAngle);
	const float u = c * (-dxPx) + sn * (-dyPx);
	const float v = -sn * (-dxPx) + c * (-dyPx);
	m->panX += u * m->span / m->lastPerArt;
	m->panY -= v * m->span / m->lastPerArt;
	// Keep the view's centre on the city art.
	const float vx = m->lastCarX + m->panX, vy = m->lastCarY + m->panY;
	const float x0 = m->originX, x1 = m->originX + m->span;
	const float y0 = m->originY - m->span, y1 = m->originY;
	if (vx < x0) m->panX += x0 - vx;
	if (vx > x1) m->panX -= vx - x1;
	if (vy < y0) m->panY += y0 - vy;
	if (vy > y1) m->panY -= vy - y1;
}

void minimap_pan_reset(Minimap* m) {
	if (m)
		m->panX = m->panY = 0.0f;
}

void minimap_pan_ease(Minimap* m, float k) {
	if (!m)
		return;
	m->panX -= m->panX * k;
	m->panY -= m->panY * k;
	if (fabsf(m->panX) + fabsf(m->panY) < 0.5f)
		m->panX = m->panY = 0.0f;
}

bool minimap_panned(const Minimap* m) {
	return m && (m->panX != 0.0f || m->panY != 0.0f);
}

void minimap_view_get(const Minimap* m, MinimapView* v) {
	if (!m || !v)
		return;
	v->panX = m->panX; v->panY = m->panY;
	v->lastAngle = m->lastAngle; v->lastPerArt = m->lastPerArt;
	v->lastCarX = m->lastCarX; v->lastCarY = m->lastCarY;
	v->viewZoom = m->viewZoom;
	v->lastCx = m->lastCx; v->lastCy = m->lastCy;
	v->lastViewX = m->lastViewX; v->lastViewY = m->lastViewY;
	v->lastX0 = m->lastX0; v->lastY0 = m->lastY0;
	v->lastX1 = m->lastX1; v->lastY1 = m->lastY1;
	v->lastLimit = m->lastLimit; v->lastShortAxis = m->lastShortAxis;
	v->lastPinMinU = m->lastPinMinU; v->lastPinMaxU = m->lastPinMaxU;
	v->lastPinMinV = m->lastPinMinV; v->lastPinMaxV = m->lastPinMaxV;
	v->pinTop = s_pinTop; v->pinRight = s_pinRight;
	v->pinBottom = s_pinBottom; v->pinLeft = s_pinLeft;
	v->drawn = m->drawn;
	v->square = s_square;
	v->lastSquare = m->lastSquare;
}

void minimap_view_set(Minimap* m, const MinimapView* v) {
	if (!m || !v)
		return;
	m->panX = v->panX; m->panY = v->panY;
	m->lastAngle = v->lastAngle; m->lastPerArt = v->lastPerArt;
	m->lastCarX = v->lastCarX; m->lastCarY = v->lastCarY;
	m->viewZoom = v->viewZoom;
	m->lastCx = v->lastCx; m->lastCy = v->lastCy;
	m->lastViewX = v->lastViewX; m->lastViewY = v->lastViewY;
	m->lastX0 = v->lastX0; m->lastY0 = v->lastY0;
	m->lastX1 = v->lastX1; m->lastY1 = v->lastY1;
	m->lastLimit = v->lastLimit; m->lastShortAxis = v->lastShortAxis;
	m->lastPinMinU = v->lastPinMinU; m->lastPinMaxU = v->lastPinMaxU;
	m->lastPinMinV = v->lastPinMinV; m->lastPinMaxV = v->lastPinMaxV;
	s_pinTop = v->pinTop; s_pinRight = v->pinRight;
	s_pinBottom = v->pinBottom; s_pinLeft = v->pinLeft;
	m->drawn = v->drawn;
	s_square = v->square;
	m->lastSquare = v->lastSquare;
}

// main.c's scissorLogical(), which is static there. Same contract: logical
// screen coordinates with the origin top-left, converted to the GPU's rotated
// framebuffer axes, and C2D_Flush() first because the scissor applies to
// everything already queued in the batch.
// PORT: the bottom screen's unless minimap_set_screen() says otherwise (the
// pause's map on the top screen).
static float MM_SCREEN_W = 320.0f;
static float MM_SCREEN_H = 240.0f;

void minimap_set_screen(float w, float h) {
	MM_SCREEN_W = w > 0.0f ? w : 320.0f;
	MM_SCREEN_H = h > 0.0f ? h : 240.0f;
}

static void mmScissor(float x, float y, float w, float h) {
	float x0 = x, y0 = y, x1 = x + w, y1 = y + h;
	if (x0 < 0.0f) x0 = 0.0f;
	if (y0 < 0.0f) y0 = 0.0f;
	if (x1 > MM_SCREEN_W) x1 = MM_SCREEN_W;
	if (y1 > MM_SCREEN_H) y1 = MM_SCREEN_H;
	if (x1 <= x0 || y1 <= y0) {
		x1 = x0 + 1.0f;
		y1 = y0 + 1.0f;
	}
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL,
		(u32)(MM_SCREEN_H - y1), (u32)(MM_SCREEN_W - x1),
		(u32)(MM_SCREEN_H - y0), (u32)(MM_SCREEN_W - x0));
}

static void mmScissorReset(void) {
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}

// A script track's value at `ms`: linear between its keys, held past either end.
static float mmKeys(const float* t, const float* v, int n, float ms) {
	if (ms <= t[0])
		return v[0];
	for (int i = 1; i < n; i++) {
		if (ms <= t[i]) {
			const float f = (ms - t[i - 1]) / (t[i] - t[i - 1]);
			return v[i - 1] + (v[i] - v[i - 1]) * f;
		}
	}
	return v[n - 1];
}

// Places an icon on the round panel. (u, v) is its offset from the centre in pixels,
// already turned with the map, and `windowPx` a window's size in pixels. False when it is
// more than `limit` windows away. Past the rim, `radius` less `pad`, it is pulled in along
// the same line (retail GetScreenPositionForWorldCoordinate).
static bool mmPlace(float u, float v, float windowPx, float limit, float radius,
		float pad, float* du, float* dv) {
	const float r = sqrtf(u * u + v * v);
	if (r >= limit * windowPx)
		return false;
	const float rim = radius - pad > 1.0f ? radius - pad : 1.0f;
	if (r > rim && r > 0.0f) {
		u *= rim / r;
		v *= rim / r;
	}
	*du = u;
	*dv = v;
	return true;
}

Minimap* minimap_open(const char* mapPath, int trackId, const char* hudBunPath,
	const char* freeRoamBunPath, float originX, float originY, float span, float zoom,
	void (*log)(const char*))
{
	Minimap* m = (Minimap*)calloc(1, sizeof(Minimap));
	if (!m)
		return NULL;
	trackmap_init(&m->map);
	m->afB = 1.0f;
	m->originX = originX;
	m->originY = originY;
	m->span = span;
	// Guards the division by zoom. No shipped record has a 0.
	m->zoom = (zoom > 0.0f) ? zoom : 1.0f;

	char b[700];
	// Full size: a small part of the art is blown up to fill the panel, so halving it
	// would show.
	if (trackmap_load(&m->map, mapPath, trackId, TRACKMAP_FULL_DIM)) {
		if (log) {
			snprintf(b, sizeof(b), "minimap: TRACKMAP%d loaded (%dx%d), art origin "
				"%.2f,%.2f span %.2f zoom %.1f", trackId,
				m->map.subtex.width, m->map.subtex.height,
				(double)originX, (double)originY, (double)span, (double)m->zoom);
			log(b);
		}
	} else if (log) {
		snprintf(b, sizeof(b), "minimap: %s MISSING -- frame only, no map art", mapPath);
		log(b);
	}

	// The HUD textures. The pack is only held for these decodes.
	TexPack pack;
	if (texpack_load_shared(hudBunPath, &pack)) {
		for (int i = 0; i < MM_SAT; i++) {
			const TexPackEntry* e = texpack_find(&pack, kTexHash[i]);
			// maxDim 0: these are small already, so no downscaling. The mask and ring
			// have their alpha rescaled to opaque, see minimap.h.
			const bool got = e && (i == MM_MASK || i == MM_BORDER
				? texpack_decode_entry_alpha_full(e, &m->tex[i], &m->sub[i])
				: texpack_decode_entry(e, 0, false, &m->tex[i], &m->sub[i]));
			if (got) {
				m->texValid[i] = true;
				m->img[i].tex = &m->tex[i];
				m->img[i].subtex = &m->sub[i];
			} else if (log) {
				snprintf(b, sizeof(b), "minimap: texture 0x%08lx not in %s",
					(unsigned long)kTexHash[i], hudBunPath);
				log(b);
			}
		}
		texpack_release(&pack);
	} else if (log) {
		snprintf(b, sizeof(b), "minimap: %s would not load (texpack stage %d) -- "
			"no frame, no compass", hudBunPath, g_texpackFail.stage);
		log(b);
	}
	// The satellite, from the free-roam pack.
	if (freeRoamBunPath && texpack_load_shared(freeRoamBunPath, &pack)) {
		for (int i = MM_SAT; i < MM_COUNT; i++) {
			const TexPackEntry* e = texpack_find(&pack, kTexHash[i]);
			if (e && texpack_decode_entry(e, 0, false, &m->tex[i], &m->sub[i])) {
				m->texValid[i] = true;
				m->img[i].tex = &m->tex[i];
				m->img[i].subtex = &m->sub[i];
			} else if (log) {
				snprintf(b, sizeof(b), "minimap: texture 0x%08lx not in %s",
					(unsigned long)kTexHash[i], freeRoamBunPath);
				log(b);
			}
		}
		texpack_release(&pack);
	} else if (freeRoamBunPath && log) {
		snprintf(b, sizeof(b), "minimap: %s would not load -- no GPS satellite",
			freeRoamBunPath);
		log(b);
	}

	m->windowImg.tex = &m->map.tex;
	m->windowImg.subtex = &m->window;
	return m;
}

void minimap_close(Minimap* m) {
	if (!m)
		return;
	trackmap_free(&m->map);
	for (int i = 0; i < MM_COUNT; i++) {
		if (m->texValid[i])
			C3D_TexDelete(&m->tex[i]);
	}
	free(m);
}

bool minimap_set_track(Minimap* m, const char* mapPath, int trackId,
		float originX, float originY, float span, float zoom,
		void (*log)(const char*)) {
	char b[700];
	if (!m || !mapPath)
		return false;
	if (m->map.valid && m->map.trackId == trackId)
		return true;
	// trackmap_load() frees the old art first, so a failed read leaves no map. The window
	// image points at &m->map.tex, whose address doesn't change.
	if (!trackmap_load(&m->map, mapPath, trackId, TRACKMAP_FULL_DIM)) {
		if (log) {
			snprintf(b, sizeof(b), "minimap: %s MISSING -- no map art for track %d",
				mapPath, trackId);
			log(b);
		}
		return false;
	}
	m->originX = originX;
	m->originY = originY;
	m->span = span;
	m->zoom = (zoom > 0.0f) ? zoom : 1.0f;
	if (log) {
		snprintf(b, sizeof(b), "minimap: TRACKMAP%d loaded (%dx%d), art origin "
			"%.2f,%.2f span %.2f zoom %.1f", trackId,
			m->map.subtex.width, m->map.subtex.height,
			(double)originX, (double)originY, (double)span, (double)m->zoom);
		log(b);
	}
	return true;
}

bool minimap_have_map(const Minimap* m) {
	return m && m->map.valid;
}

bool minimap_map_art(const Minimap* m, C2D_Image* out, float* originX, float* originY,
		float* span) {
	if (!m)
		return false;
	// The placement holds without the art, so markers can still be placed.
	*originX = m->originX;
	*originY = m->originY;
	*span = m->span;
	if (!m->map.valid) {
		memset(out, 0, sizeof(*out));
		return false;
	}
	*out = m->map.image;
	return true;
}

bool minimap_draw_icon(const Minimap* m, u32 texHash, u32 rgba, float cx, float cy, float size,
		float angle, float z) {
	if (!m)
		return false;
	int slot = -1;
	for (int k = 0; k < MM_COUNT; k++)
		if (kTexHash[k] == texHash) {
			slot = k;
			break;
		}
	if (slot < 0 || !m->texValid[slot] || !m->sub[slot].width || !m->sub[slot].height)
		return false;
	// The colour multiplies the texels, as the markers' do (minimap_draw()).
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, rgba, 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	const float sx = size / (float)m->sub[slot].width, sy = size / (float)m->sub[slot].height;
	if (angle != 0.0f)
		C2D_DrawImageAtRotated(m->img[slot], cx, cy, z, angle, &tint, sx, sy);
	else
		C2D_DrawImageAt(m->img[slot], cx - size * 0.5f, cy - size * 0.5f, z, &tint, sx, sy);
	C2D_SetTintMode(C2D_TintSolid);
	return true;
}

bool minimap_satellite(const Minimap* m, C2D_Image* out) {
	if (!m || !m->texValid[MM_SAT])
		return false;
	*out = m->img[MM_SAT];
	return true;
}

void minimap_draw(Minimap* m, float worldX, float worldY, float headingRad,
	float x, float y, float w, float h, MinimapMode mode,
	const MinimapMarker* markers, int markerCount, const MinimapGps* gps)
{
	if (!m || mode == MINIMAP_MODE_OFF || w <= 0.0f || h <= 0.0f)
		return;
	// The car, kept for the panning maths, and the view's centre: the car
	// plus the touch pan. Everything below works about the view's centre.
	m->lastCarX = worldX;
	m->lastCarY = worldY;
	const float carWX = worldX, carWY = worldY;
	worldX += m->panX;
	worldY += m->panY;

	// The map only turns in Rotate mode. The art has north up, so on screen the car's
	// forward is (cos yaw, -sin yaw), and citro2d turns clockwise for a positive angle:
	// yaw - pi/2 brings that forward to screen up.
	const float full = headingRad - (float)M_PI * 0.5f;
	const float mapAngle = (mode == MINIMAP_MODE_ROTATE) ? full : 0.0f;
	// The car icon's art points up. In Rotate mode the map has done the turning; in
	// Static mode the icon carries it.
	const float carAngle = mapAngle - full;

	// The round panel is a square centred in the caller's rectangle; the disc is
	// inscribed in it.
	const float panelX = x, panelY = y, panelW = w, panelH = h;
	const float panel = (w < h) ? w : h;
	// The widget is sized by its frame, not by its disc: MINIMAP_BORDER's soft
	// outer skirt reaches MM_BORDER_ARC_R of the widget from its centre, past
	// the mask's own half, so sizing the disc to the panel would push the ring
	// off the screen's bottom edge. The skirt touches the panel instead and
	// the disc is what is left, which is still a circle the height of the
	// touch screen below the bank line.
	// Snapped to a whole multiple of eight. Whole pixels because mmScissor
	// truncates, so a square that ends on a fraction leaves the scissor a pixel
	// wider than the mask quad and a column of map art survives unmasked down
	// the square's right and bottom edges; a multiple of eight because the
	// frame's four quarters are offset by an eighth of it (MM_BORDER_ARC_C) and
	// each quarter covers its own quadrant exactly, so a half-pixel offset puts
	// a visible step in the ring where two of them meet.
	const float d = floorf(panel * 0.5f / MM_BORDER_ARC_R / 8.0f) * 8.0f;
	// PORT: one window across the round panel's diameter, whichever shape is
	// drawn, so the square shows the same scale over more ground.
	const float winPx = d;
	const bool square = s_square;
	if (square) {
		x = floorf(panelX);
		y = floorf(panelY);
		w = floorf(panelX + panelW) - x;
		h = floorf(panelY + panelH) - y;
	} else {
		x = floorf(panelX + (panelW - d) * 0.5f);
		y = floorf(panelY + (panelH - d) * 0.5f);
		w = d;
		h = d;
	}

	const float cx = x + w * 0.5f;
	const float cy = y + h * 0.5f;

	// The turned map quad is bigger than the square and the mask only covers the square,
	// so clip both to it. The ring and icons get the whole panel.
	mmScissor(x, y, w, h);

	// AutoFrame (see MM_AF_MAX_X): the target shift and zoom borrow for this
	// frame, eased into m->afX/afY/afB, then the view's centre moves by the
	// shift exactly as a finger's pan would move it (minimap_pan_px()).
	const float baseWindow = 0.3f / m->zoom / minimap_view_zoom(m);
	const float afAxis = winPx > 0.0f ? winPx : ((w < h) ? w : h);
	{
		float tx = 0.0f, ty = 0.0f, tb = 1.0f;
		if (square && gps && gps->engaged && gps->icon && !gps->racing
				&& !minimap_panned(m) && m->span > 0.0f && baseWindow > 0.0f) {
			const float c = cosf(mapAngle), sn = sinf(mapAngle);
			const float minX = MM_AF_LEFT - w * 0.5f, maxX = w * 0.5f - MM_AF_RIGHT;
			const float minY = s_pinTop + MM_AF_TOP - h * 0.5f;
			const float maxY = h * 0.5f - s_pinBottom - MM_AF_BOTTOM;
			static const float kBorrow[3] = { 1.0f, 0.8f, 0.64f };
			for (int b = 0; b < 3; b++) {
				const float pa = afAxis / (baseWindow / kBorrow[b]);
				const float u = ((gps->iconX - carWX) / m->span) * pa;
				const float v = ((carWY - gps->iconY) / m->span) * pa;
				const float du = u * c - v * sn, dv = u * sn + v * c;
				float ox, oy;
				if (mmFitAxis(du - maxX, du - minX, MM_AF_MAX_X, &ox)
						&& mmFitAxis(dv - maxY, dv - minY, MM_AF_MAX_Y, &oy)) {
					tx = ox;
					ty = oy;
					tb = kBorrow[b];
					break;
				}
			}
		}
		if (m->afB <= 0.0f)
			m->afB = 1.0f;
		m->afX += (tx - m->afX) * MM_AF_EASE;
		m->afY += (ty - m->afY) * MM_AF_EASE;
		m->afB += (tb - m->afB) * MM_AF_EASE;
		if (fabsf(tx - m->afX) < 0.05f) m->afX = tx;
		if (fabsf(ty - m->afY) < 0.05f) m->afY = ty;
		if (fabsf(tb - m->afB) < 0.0005f) m->afB = tb;
		if ((m->afX != 0.0f || m->afY != 0.0f) && m->span > 0.0f) {
			const float c = cosf(mapAngle), sn = sinf(mapAngle);
			const float pa = afAxis / (baseWindow / m->afB);
			const float su = c * m->afX + sn * m->afY, sv = -sn * m->afX + c * m->afY;
			worldX += su * m->span / pa;
			worldY -= sv * m->span / pa;
		}
	}

	// Tick's art mapping, literally.
	const float artX = (worldX - m->originX) / m->span;
	const float artY = (m->originY - worldY) / m->span;

	// Retail's aperture is `0.3f / zoom` of the art across a 128-unit
	// square widget. Keeping that scale means the panel's SHORT axis shows
	// the same stretch of city; the long axis then shows more of it. The
	// quad drawn is the square that covers the panel at any rotation, so
	// the scissor -- not an empty corner -- is what bounds the picture.
	//
	// The markers below need the same aperture, and it does not depend on the
	// map art having loaded -- only on the track record's placement fields --
	// so it is worked out here rather than inside the map's own block.
	const float window = baseWindow / m->afB;
	const float side = sqrtf(w * w + h * h);
	const float shortAxis = winPx > 0.0f ? winPx : ((w < h) ? w : h);
	const float half = (side * 0.5f / shortAxis) * window;

	if (m->map.valid) {
		// The picture sits in a padded power-of-two texture, so the window's fractions
		// are scaled to the part it fills.
		const float fx = m->map.subtex.right - m->map.subtex.left;
		const float fy = m->map.subtex.top - m->map.subtex.bottom;

		m->window.width = (u16)(side + 0.5f);
		m->window.height = (u16)(side + 0.5f);
		m->window.left = m->map.subtex.left + (artX - half) * fx;
		m->window.right = m->map.subtex.left + (artX + half) * fx;
		m->window.top = m->map.subtex.top - (artY - half) * fy;
		m->window.bottom = m->map.subtex.top - (artY + half) * fy;

		C2D_DrawImageAtRotated(m->windowImg, cx, cy, 0.1f, mapAngle, NULL, 1.0f, 1.0f);

		// psMiniMapAlphaMask (Speed.elf 0x801e6640) multiplies MINIMAP_MASK's
		// alpha into what the map widget drew, and that is what rounds the
		// inset. Same thing here, as a blend: dst *= src.alpha clears the
		// square's corners and leaves the disc. The mask's own 204 is a
		// translucency for compositing over the 3D view and is rescaled away
		// at load (texpack.h), so inside the disc the art keeps its full
		// brightness. citro2d only issues a quad on a flush and reads the
		// blend then, so both sides are flushed.
		if (m->texValid[MM_MASK] && !square) {
			C2D_Flush();
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ZERO, GPU_SRC_ALPHA,
				GPU_ZERO, GPU_SRC_ALPHA);
			C2D_DrawImageAt(m->img[MM_MASK], x, y, 0.15f, NULL,
				w / (float)m->sub[MM_MASK].width, h / (float)m->sub[MM_MASK].height);
			C2D_Flush();
			C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA,
				GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
		}
	}

	mmScissor(panelX, panelY, panelW, panelH);

	// The frame, before every icon. HUD_SingleRace.fng authors it at z 100, the
	// farthest of the screen's widgets -- the mask is at 10, an element
	// indicator at 8, the north indicator and the GPS rings at 1 -- so retail's
	// ring is under the map and under every icon, and a marker the placement
	// pins onto it is drawn over it rather than swallowed by it. Under the
	// icons is kept; under the map is not, and cannot be: the mask pass
	// multiplies the square's corners to nothing, and the ring runs through
	// those corners on its way round, so drawing it first costs it everything
	// between the compass points. It makes no difference to the picture,
	// because the ring begins exactly where the mask's disc ends and the two
	// never overlap.
	//
	// HUD_SingleRace.fng's four Minimap_Border copies (guids
	// 900976-900979) at 0 / 90 / 180 / 270 degrees. The art is one quarter of
	// the ring, and it is drawn about its own tile's centre -- over the
	// 128x128 tile the opaque band runs from radius 41 to radius 64, so the
	// ring's outer edge is the tile inscribed. Four copies therefore sit at
	// ONE point, the circle's centre, each turned a quarter turn; drawing them
	// at four corners (which is what a rectangular panel asked for) is what
	// made the brackets the user saw. Scaled by the tile, the ring lands
	// exactly on the mask's rim, which is inscribed in the same square.
	if (square) {
		// No frame: the map runs to the screen's edges (the user's mockup).
	} else if (m->texValid[MM_BORDER]) {
		const float bs = w / (float)m->sub[MM_BORDER].width;
		const float bsy = h / (float)m->sub[MM_BORDER].height;
		C2D_ImageTint rim;
		C2D_PlainImageTint(&rim, MM_RGBA(255, 255, 255, MM_BORDER_ALPHA), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		// The offset from tile centre to arc centre, less a fraction of a pixel. The
		// quarters meet at the edge of their art, and without the nudge the filtering
		// picks up the clear texels beyond it and leaves a hairline at each join.
		const float ox = MM_BORDER_ARC_C * w - (0.5f * bs - 0.5f);
		const float oy = MM_BORDER_ARC_C * h - (0.5f * bsy - 0.5f);
		for (int k = 0; k < 4; k++) {
			// citro2d turns an image about its own centre, so place the tile such that
			// the arc's centre lands on the circle's.
			const float a = (float)k * (float)M_PI * 0.5f;
			const float c = cosf(a), sn = sinf(a);
			C2D_DrawImageAtRotated(m->img[MM_BORDER],
				cx - (ox * c - oy * sn), cy - (ox * sn + oy * c), 0.05f, a, &rim,
				bs, bsy);
		}
		C2D_SetTintMode(C2D_TintSolid);
	}

	// The markers: each one's world offset from the panel's centre, scaled to pixels and
	// turned with the map. perArt is screen pixels per unit of art.
	const float perArt = (m->span > 0.0f && half > 0.0f) ? side / (2.0f * half) : 0.0f;
	const float ca = cosf(mapAngle);
	const float sa = sinf(mapAngle);
	m->lastAngle = mapAngle;
	m->lastPerArt = perArt;
	m->lastCx = cx;
	m->lastCy = cy;
	m->lastViewX = worldX;
	m->lastViewY = worldY;
	m->lastX0 = x;
	m->lastY0 = y;
	m->lastX1 = x + w;
	m->lastY1 = y + h;
	m->drawn = true;
	const float limit = (gps && (gps->engaged || gps->stageZero)) ? MM_LIMIT_GPS : MM_LIMIT_IDLE;
	float pinMinU = 0.0f, pinMaxU = 0.0f, pinMinV = 0.0f, pinMaxV = 0.0f;
	mmPinBounds(w, h, MM_SQ_PIN_PAD, &pinMinU, &pinMaxU, &pinMinV, &pinMaxV);
	m->lastLimit = limit;
	m->lastShortAxis = shortAxis;
	m->lastPinMinU = pinMinU;
	m->lastPinMaxU = pinMaxU;
	m->lastPinMinV = pinMinV;
	m->lastPinMaxV = pinMaxV;
	m->lastSquare = square;
	// PORT: the GPS's path, under every icon: a dark casing, then the line,
	// with round joints, all opaque so the overlaps blend nothing.
	if (gps && gps->route && gps->routeN >= 2 && perArt > 0.0f) {
		float px = 0.0f, py = 0.0f;
		for (int pass = 0; pass < 2; pass++) {
			const float th = pass == 0 ? 7.0f : 3.5f;
			const u32 c = pass == 0 ? MM_RGBA(14, 16, 20, 255) : (gps->routeRgba | 0xFF000000u);
			const float z = pass == 0 ? 0.16f : 0.17f;
			for (int k = 0; k < gps->routeN; k++) {
				const float u = ((gps->route[k][0] - worldX) / m->span) * perArt;
				const float v = ((worldY - gps->route[k][1]) / m->span) * perArt;
				const float sx = cx + u * ca - v * sa, sy = cy + u * sa + v * ca;
				if (k > 0)
					C2D_DrawLine(px, py, c, sx, sy, c, th, z);
				C2D_DrawCircleSolid(sx, sy, z, th * 0.5f, c);
				px = sx;
				py = sy;
			}
		}
	}
	// The car on the panel, relative to its centre: the straddle's ray
	// starts there (at the centre instead while a hand pan has put the car
	// off the map, where a bearing from it means nothing on screen).
	float carU = 0.0f, carV = 0.0f;
	if (perArt > 0.0f && m->span > 0.0f) {
		const float u = ((carWX - worldX) / m->span) * perArt;
		const float v = ((worldY - carWY) / m->span) * perArt;
		carU = u * ca - v * sa;
		carV = u * sa + v * ca;
		if (fabsf(carU) > w * 0.5f - 8.0f || carV < -h * 0.5f + 8.0f
				|| carV > h * 0.5f - s_pinBottom - 8.0f)
			carU = carV = 0.0f;
	}
	m->lastCarU = carU;
	m->lastCarV = carV;
	// Where straddled markers went, so the GPS rings know whether their
	// target already shows as a cut icon.
	float cutX[8], cutY[8];
	int cutN = 0;
	if (markers && markerCount > 0 && perArt > 0.0f) {
		// The colour multiplies the texels; citro2d's default tint would replace them.
		C2D_SetTintMode(C2D_TintMult);
		for (int i = 0; i < markerCount; i++) {
			int slot = -1;
			for (int k = 0; k < MM_COUNT; k++) {
				if (kTexHash[k] == markers[i].texHash) {
					slot = k;
					break;
				}
			}
			if (slot < 0 || !m->texValid[slot])
				continue;
			const u8 el = markers[i].element;
			const bool rival = el == MINIMAP_ELEM_AIRACER;
			// artX/artY cancel: the difference of the two art mappings is just
			// the world delta over the span, with Y flipped as the art's V
			// axis runs south.
			const float u = ((markers[i].worldX - worldX) / m->span) * perArt;
			const float v = ((worldY - markers[i].worldY) / m->span) * perArt;
			// citro2d rotates content by (x cos - y sin, x sin + y cos), the
			// same transform the map quad above gets.
			const float ru = u * ca - v * sa, rv = u * sa + v * ca;
			float du = ru, dv = rv;
			float clip[4];
			bool cut = false;
			if (square && rival) {
				// PORT: rivals are never pinned -- off the map they are not
				// drawn; zooming out is how they are found (the user).
				const float r = MM_MARKER_W * 0.5f;
				if (fabsf(ru) > w * 0.5f + r || fabsf(rv) > h * 0.5f + r)
					continue;
			} else if (square) {
				float pu, pv;
				if (!mmPlaceRect(ru, rv, shortAxis, limit, w * 0.5f, h * 0.5f,
						pinMinU, pinMaxU, pinMinV, pinMaxV, &pu, &pv))
					continue;
				cut = mmStraddle(ru, rv, carU, carV, cx, cy, w, h, &du, &dv, clip);
			} else if (!mmPlace(ru, rv, shortAxis, limit,
					MM_PIN * shortAxis, 0.0f, &du, &dv)) {
				continue;
			}
			const float sx = cx + du;
			const float sy = cy + dv;
			C2D_ImageTint tint;
			u32 col = kElementColor[el < MINIMAP_ELEM_COUNT ? el : MINIMAP_ELEM_NONE];
			if (markers[i].dim)
				col = (col & 0x00FFFFFFu) | 0x80000000u; // half alpha
			C2D_PlainImageTint(&tint, col, 1.0f);
			if (cut) {
				// Only the map's side of the cut: the HUD over the other half
				// is not always opaque.
				C2D_Flush();
				mmScissor(clip[0], clip[1], clip[2] - clip[0], clip[3] - clip[1]);
				if (cutN < 8) {
					cutX[cutN] = sx;
					cutY[cutN] = sy;
					cutN++;
				}
			}
			if (markers[i].turns) {
				// Turned by its own heading, as the player's icon is below.
				C2D_DrawImageAtRotated(m->img[slot], sx, sy, 0.2f,
					mapAngle - (markers[i].heading - (float)M_PI * 0.5f), &tint,
					MM_MARKER_W / (float)m->sub[slot].width,
					MM_MARKER_H / (float)m->sub[slot].height);
			} else {
				C2D_DrawImageAt(m->img[slot], sx - MM_MARKER_W * 0.5f,
					sy - MM_MARKER_H * 0.5f, 0.2f, &tint,
					MM_MARKER_W / (float)m->sub[slot].width,
					MM_MARKER_H / (float)m->sub[slot].height);
			}
			if (cut) {
				C2D_Flush();
				mmScissor(panelX, panelY, panelW, panelH);
			}
		}
		C2D_SetTintMode(C2D_TintSolid);
	}

	// The GPS icon group: the two rings at GetMinimapArtCenter's point,
	// through the same placement, above the markers. PORT: while the target
	// is cut by the edge the rings stop -- they say "here" -- unless no
	// marker of its own shows there, when one still ring stands in for it,
	// cut the same way.
	if (gps && gps->icon && perArt > 0.0f && m->texValid[MM_GPS]) {
		const float u = ((gps->iconX - worldX) / m->span) * perArt;
		const float v = ((worldY - gps->iconY) / m->span) * perArt;
		const float ru = u * ca - v * sa, rv = u * sa + v * ca;
		float du = ru, dv = rv, clip[4];
		bool cut = false, placed;
		if (square) {
			float pu, pv;
			placed = mmPlaceRect(ru, rv, shortAxis, limit, w * 0.5f, h * 0.5f,
				pinMinU, pinMaxU, pinMinV, pinMaxV, &pu, &pv);
			if (placed)
				cut = mmStraddle(ru, rv, carU, carV, cx, cy, w, h, &du, &dv, clip);
		} else {
			placed = mmPlace(ru, rv, shortAxis, limit, MM_PIN * shortAxis, 0.0f, &du, &dv);
		}
		bool covered = false;
		for (int k = 0; cut && k < cutN; k++)
			if (fabsf(cutX[k] - (cx + du)) < 12.0f && fabsf(cutY[k] - (cy + dv)) < 12.0f)
				covered = true;
		const float rw = (float)m->sub[MM_GPS].width, rh = (float)m->sub[MM_GPS].height;
		if (placed && cut && !covered) {
			const float px = kRingASize[0] * MM_GPS_SCALE;
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, s_gpsColor | 0xFF000000u, 1.0f);
			C2D_SetTintMode(C2D_TintMult);
			C2D_Flush();
			mmScissor(clip[0], clip[1], clip[2] - clip[0], clip[3] - clip[1]);
			C2D_DrawImageAt(m->img[MM_GPS], cx + du - px * 0.5f, cy + dv - px * 0.5f,
				0.25f, &tint, px / rw, px / rh);
			C2D_Flush();
			mmScissor(panelX, panelY, panelW, panelH);
			C2D_SetTintMode(C2D_TintSolid);
		} else if (placed && !cut) {
			const float ms = (float)(gps->ms % MM_GPS_LOOP_MS);
			const float alpha[2] = { mmKeys(kRingAMs, kRingAAlpha, 5, ms),
			                         mmKeys(kRingBMs, kRingBAlpha, 4, ms) };
			const float size[2] = { mmKeys(kRingAMs, kRingASize, 5, ms),
			                        mmKeys(kRingBMs, kRingBSize, 4, ms) };
			C2D_SetTintMode(C2D_TintMult);
			for (int k = 0; k < 2; k++) {
				const float px = size[k] * MM_GPS_SCALE;
				C2D_ImageTint tint;
				C2D_PlainImageTint(&tint, s_gpsColor | ((u32)(alpha[k] + 0.5f) << 24), 1.0f);
				C2D_DrawImageAt(m->img[MM_GPS], cx + du - px * 0.5f,
					cy + dv + MM_GPS_RING_DY * MM_GPS_SCALE - px * 0.5f, 0.25f, &tint,
					px / rw, px / rh);
			}
			C2D_SetTintMode(C2D_TintSolid);
		}
	}

	// The north indicator rides the ring at north. The map turns under it, so
	// north is screen-up only while the map is unrotated; the rest of the time
	// the indicator is that far round the ring, pointing out of it, which is
	// the direction the city's north lies in from the car. The map quad is
	// drawn through the same rotation, and citro2d turns content by
	// (x cos - y sin, x sin + y cos), so screen-up (0, -1) becomes
	// (sin, -cos) -- and the art, which points up, is turned to match.
	if (m->texValid[MM_NORTH]) {
		const float nr = MM_NORTH_R * w;
		float nx = nr * sinf(mapAngle), ny = -nr * cosf(mapAngle);
		if (square) {
			// On the frame along north's line, kept just inside it.
			const float big = w + h;
			float nMinU, nMaxU, nMinV, nMaxV;
			mmPinBounds(w, h, MM_NORTH_W * 0.5f + 2.0f, &nMinU, &nMaxU, &nMinV, &nMaxV);
			mmPlaceRect(big * sinf(mapAngle), -big * cosf(mapAngle), 1.0f, 1e9f,
				w * 0.5f, h * 0.5f, nMinU, nMaxU, nMinV, nMaxV, &nx, &ny);
		}
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, MM_NORTH_COLOR, 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		C2D_DrawImageAtRotated(m->img[MM_NORTH],
			cx + nx, cy + ny, 0.4f, mapAngle,
			&tint,
			MM_NORTH_W / (float)m->sub[MM_NORTH].width,
			MM_NORTH_H / (float)m->sub[MM_NORTH].height);
		C2D_SetTintMode(C2D_TintSolid);
	}

	// The player, at the centre of the window by construction -- which is why
	// Minimap::GetScreenPositionForWorldCoordinate is only ever asked about
	// other things.
	// Green, PLAYERCARINDICATOR_1's colour.
	if (m->texValid[MM_CAR]) {
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, kElementColor[MINIMAP_ELEM_PLAYERCAR], 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		// At the centre unless the view is panned off it.
		float px = 0.0f, py = 0.0f;
		if ((minimap_panned(m) || m->afX != 0.0f || m->afY != 0.0f) && perArt > 0.0f) {
			const float u = ((carWX - worldX) / m->span) * perArt;
			const float v = ((worldY - carWY) / m->span) * perArt;
			if (square)
				mmPlaceRect(u * ca - v * sa, u * sa + v * ca, 1.0f, 1e9f,
					w * 0.5f, h * 0.5f, pinMinU, pinMaxU, pinMinV, pinMaxV, &px, &py);
			else
				mmPlace(u * ca - v * sa, u * sa + v * ca, 1.0f, 1e9f,
					MM_PIN * shortAxis, 0.0f, &px, &py);
		}
		// PORT: half again as big on the full-bleed panel, where the
		// authored 12x16 got lost in the city art.
		const float cs = square ? 1.5f : 1.0f;
		C2D_DrawImageAtRotated(m->img[MM_CAR], cx + px, cy + py, 0.5f, carAngle, &tint,
			cs * MM_CAR_W / (float)m->sub[MM_CAR].width,
			cs * MM_CAR_H / (float)m->sub[MM_CAR].height);
		C2D_SetTintMode(C2D_TintSolid);
	}

	mmScissorReset();
}
