#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>

#include "trackmap.h"

// The minimap on the bottom screen: the city map round the car, with markers for shops,
// events, racers and the GPS target. minimap_draw() is retail's round one;
// minimap_draw_view() can also fill a rectangle, pan and zoom.
//
// Retail's code (Speed.elf)
//   Minimap::Minimap                              0x80115CBC
//   Minimap::Tick                                 0x80115FBC
//   Minimap::GetScreenPositionForWorldCoordinate  0x8011668C
//   Minimap::AddUnlockedTriggerZone               0x80115B6C
//   MinimapElement::Update                        0x801156F4
//   MinimapWrapper::UpdateGPS                     0x8010EEB8
//
// Placement
//   artX = (worldX - originX) / span
//   artY = (originY - worldY) / span      originY is the art's top edge
//   window = 0.3 / zoom                   the share of the art shown across the panel
// The window is centred on the car. The origin, span and zoom come from the track's record
// (+0xAC / +0xB0 / +0xB4 / +0xC0, see trackdb.h).
//
// Rotation
// The map turns with the car only when the Explore Map Mode option (FEDatabase+0x5A) is
// Rotate, which is retail's default (GameplaySettings::Default, 0x80130B88).
//
// What the port does differently
//   * Retail's minimap is a 128-unit inset over the 3D view. Here it is the biggest circle
//     the panel holds, at retail's scale: the same stretch of city, drawn larger.
//   * The mask's and ring's alphas are translucencies meant for the 3D view. The panel has
//     only black behind it, so they are rescaled to opaque at load (texpack.h) and only
//     the shapes are used.
//   * Retail pins an off-map icon 0.55 windows out, across the ring. Here it is pinned on
//     the disc's edge (MM_PIN).
//
// Markers
// A trigger zone's marker sits at the middle of the zone's box. Its MinimapElementType
// picks the art and colour, both authored on HUD_SingleRace.fng's indicator widgets:
//
//   element  1      start line                Minimap_Icon_Start_Line  0x059B3EC6
//   element  3, 4   AI racer, player          Minimap_Icon_Car         0xADA85247
//   element  5      showcase                  Minimap_Icon_Cop_star    0x9B34E14C
//   element  6..11  crib and the five shops   Minimap_Icon_Safe_House  0x2CFD5273
//   element 12..18  the seven event types     Minimap_Icon_Circuit     0x25559384
//
// The art is a white shape in a black outline, multiplied by the widget's colour
// (kElementColor), and colour is all that tells the shops apart. That is retail's own
// authoring: only the event types change texture in code, to Minimap_Icon_Cross.
//
// The ring
// MINIMAP_BORDER is one quarter of the ring. Four copies turned by 90 degrees make the
// whole, just outside the mask's disc.
//
// The GPS
// An icon more than a limit away is not drawn: 1 window normally, 10 while the GPS is
// engaged or the career stage is 0. Inside the limit but off the map, it is pinned to the
// edge, so the GPS target always shows. While the GPS is engaged retail also hides every
// other trigger zone's icon (MinimapElement::IsRenderable, 0x801154D8); the caller applies
// that to the marker list.
//
// The target's icon is two Minimap_GPS_Selector rings that grow and fade in a 1600 ms loop
// (script 0x03826A28). The "searching" group, with its satellite icon and error text, is
// drawn by main.c.

// The Explore Map Mode option's values.
typedef enum {
	MINIMAP_MODE_OFF = 0,
	MINIMAP_MODE_STATIC = 1,
	MINIMAP_MODE_ROTATE = 2,
} MinimapMode;

#define MINIMAP_MODE_DEFAULT MINIMAP_MODE_ROTATE

typedef struct Minimap Minimap;

// Loads the map art and the HUD textures. `mapPath` is TRACKS/TRACKMAP<trackId>.BIN,
// `hudBunPath` GLOBAL/InGameCommon.bun, which has the MINIMAP_* art, and `freeRoamBunPath`
// GLOBAL/InGameFreeRoam.bun, which has only the GPS satellite (NULL to go without).
// `originX/originY/span/zoom` are the track record's. `log` may be NULL.
//
// A missing file is logged, not fatal: the panel still draws what it has, and
// minimap_have_map() says whether the map itself loaded. NULL only when out of memory.
Minimap* minimap_open(const char* mapPath, int trackId, const char* hudBunPath,
	const char* freeRoamBunPath, float originX, float originY, float span, float zoom,
	void (*log)(const char*));

void minimap_close(Minimap* m);

// False when TRACKMAP<id>.BIN could not be read. The frame still draws.
bool minimap_have_map(const Minimap* m);

// The loaded map art and its placement, which the in-game world map borrows rather than
// decode the same picture twice. False when no map is loaded; the placement is still
// filled in as long as `m` isn't NULL, and `out` then has no texture.
bool minimap_map_art(const Minimap* m, C2D_Image* out, float* originX, float* originY,
	float* span);

// Retail's MinimapElementType, in MinimapEntityNames' order (Speed.elf 0x8035B884).
// Nothing uses type 2.
typedef enum {
	MINIMAP_ELEM_NONE = 0,
	MINIMAP_ELEM_STARTLINE = 1,
	MINIMAP_ELEM_AIRACER = 3,
	MINIMAP_ELEM_PLAYERCAR = 4,
	MINIMAP_ELEM_SHOWCASE = 5,
	MINIMAP_ELEM_CRIB = 6,
	MINIMAP_ELEM_PAINTSHOP = 7,
	MINIMAP_ELEM_PARTSSHOP = 8,
	MINIMAP_ELEM_ICESHOP = 9,
	MINIMAP_ELEM_PERFORMANCESHOP = 10,
	MINIMAP_ELEM_CARLOT = 11,
	MINIMAP_ELEM_CIRCUITEVENT = 12,
	MINIMAP_ELEM_DRAGEVENT = 13,
	MINIMAP_ELEM_STREETEVENT = 14,
	MINIMAP_ELEM_DRIFTEVENT = 15,
	MINIMAP_ELEM_SPRINTEVENT = 16,
	MINIMAP_ELEM_URLEVENT = 17,
	MINIMAP_ELEM_SUVEVENT = 18,
	MINIMAP_ELEM_COUNT
} MinimapElementType;

// One marker at a world point. `texHash` is one of the MINIMAP_ICON_* textures below (any
// other draws nothing), and `element`, a MinimapElementType, picks its colour.
typedef struct {
	float worldX, worldY;
	u32 texHash;
	u8 element;

	// Which way it faces, in the port's world yaw (0 = world +X, counter-clockwise). Only
	// read when `turns` is set, which is for the other cars; shops and events stay
	// upright.
	bool  turns;
	float heading;

	// Drawn half transparent: retail does this to an AI racer that isn't leading its race
	// (MinimapElement::Update).
	bool  dim;
} MinimapMarker;

// The marker icons, by retail's texture hash. A new one also needs an entry in minimap.c's
// kTexHash.
#define MINIMAP_ICON_SAFE_HOUSE 0x2CFD5273u

// Minimap_Icon_Car, for the AI racers. The player's own is drawn by minimap.c.
#define MINIMAP_ICON_CAR 0xADA85247u

// The career events: CROSS for a sponsor event, CIRCUIT for any other.
#define MINIMAP_ICON_CIRCUIT 0x25559384u
#define MINIMAP_ICON_CROSS   0xB90F50BBu

// Minimap_Icon_Cop_star, for showcases and world challenges (element 5).
#define MINIMAP_ICON_STAR 0x9B34E14Cu

// One of the icons above, for another screen: the World Map's markers and
// its legend use this map's own art. `size` px square, centred on (cx, cy),
// multiplied by `rgba` the way this map tints its markers, turned `angle`
// radians (citro2d's, clockwise on screen; 0 upright). False when the icon
// did not load.
bool minimap_draw_icon(const Minimap* m, u32 texHash, u32 rgba, float cx, float cy, float size,
	float angle, float z);

// Swaps the map art for another track's, and with it the world-to-art
// placement. This is the race route: every Location4 record's TRACKMAP<id>.BIN
// is the same Bayview city plate with that track's route drawn on it in white
// and the rest of the city dimmed, which is why free roam uses 4000 (the one
// with no route) and a race uses its own. Retail does exactly this -- one
// SetTextureHash on widget 0x90FE80F3, see trackmap.h -- rather than drawing
// the route itself.
//
// False when the file won't load, which leaves the panel with no map. A track that is
// already up is a no-op.
bool minimap_set_track(Minimap* m, const char* mapPath, int trackId,
	float originX, float originY, float span, float zoom,
	void (*log)(const char*));

// The GPS's state for the frame, see "The GPS" above.
typedef struct {
	bool  engaged;   // GetGPSStatus reads 0..3
	bool  stageZero; // the stage global 0x803BB288 reads 0
	bool  racing;    // PORT: active race or getaway -- never distance-cull AI racers
	bool  icon;      // the GPS is started: draw the rings at iconX/iconY
	float iconX, iconY;
	u32   ms;        // a free-running millisecond clock for the rings' loop
	// PORT: the path to the goal (gps_route_polyline), world (x, y), drawn
	// under the markers in `routeRgba` (C2D_Color32 order). NULL/0 for none.
	const float (*route)[2];
	int   routeN;
	u32   routeRgba;
} MinimapGps;

// Sets the GPS rings' colour, 0xRRGGBB. PORT: a profile option; the default is retail's.
void minimap_set_gps_colour(u32 rgb);

// PORT: the panel's shape. Round (false, the default) is retail's disc,
// inscribed in the rect; square fills the whole rect with the map, with a
// thin frame instead of the ring, icons pinned to its edges and the north
// indicator riding the frame. The scale stays the round panel's, so the extra
// area shows more of the city rather than zooming in.
void minimap_set_square(bool square);

// PORT: inset margins (in panel pixels) kept clear when pinning icons and the
// north indicator to a square panel's edges -- e.g. bottom=36 so icons behind
// the car sit above the opaque 36 px bottom strip instead of hidden under it.
void minimap_set_pin_margins(float top, float right, float bottom, float left);

// PORT: the HUD's chips and buttons over a square panel, as screen rects
// {x0, y0, x1, y1}. A fixed marker off the map is drawn centred on the first
// edge its bearing from the car meets -- the panel's, the bottom margin's or
// one of these -- and cut by it (minimap.c, mmStraddle). Copied; up to 12.
void minimap_set_pin_walls(const float (*rects)[4], int n);

// PORT: touch panning, like a GPS. The view's centre is the car plus a world
// offset; minimap_pan_px() moves it by a finger's drag in panel pixels (the
// map follows the finger, rotation included), clamped to the city art.
// minimap_pan_ease() pulls it back toward the car by `k` (0..1) of the way.
// While panned the car icon is drawn where it is, pinned to the edge if off
// the panel. minimap_panned() says whether the view is off the car.
void minimap_pan_px(Minimap* m, float dxPx, float dyPx);
void minimap_pan_reset(Minimap* m);
void minimap_pan_ease(Minimap* m, float k);
bool minimap_panned(const Minimap* m);

// PORT: the view's zoom on top of retail's aperture (1 = retail's; >1 shows
// less ground bigger), and where a world point landed in the last draw, in
// panel pixels -- false if it was outside the panel or nothing has been drawn.
// minimap_marker_to_panel() applies the same edge-pinning and distance culling
// as minimap_draw(), returning true with the drawn pixel (in-bounds or pinned)
// iff the marker was actually visible.
void minimap_set_view_zoom(Minimap* m, float z);
float minimap_view_zoom(const Minimap* m);
bool minimap_world_to_panel(const Minimap* m, float wx, float wy, float* sx, float* sy);
bool minimap_marker_to_panel(const Minimap* m, float wx, float wy, float* sx, float* sy);

// PORT: a second view of the same map (the pause's, on the top screen). The
// pan, the zoom, the last draw's placement (minimap_world_to_panel(), the
// pan's pixel scale) and the panel's shape are one view's; a caller that
// draws another view takes them with minimap_view_get() first and puts them
// back with minimap_view_set() after, so the bottom panel's touch and pan
// find their own.
typedef struct {
	float panX, panY, lastAngle, lastPerArt, lastCarX, lastCarY, viewZoom;
	float lastCx, lastCy, lastViewX, lastViewY, lastX0, lastY0, lastX1, lastY1;
	float lastLimit, lastShortAxis;
	float lastPinMinU, lastPinMaxU, lastPinMinV, lastPinMaxV;
	float pinTop, pinRight, pinBottom, pinLeft;
	bool  drawn, square, lastSquare;
} MinimapView;
void minimap_view_get(const Minimap* m, MinimapView* v);
void minimap_view_set(Minimap* m, const MinimapView* v);

// PORT: the logical size of the target minimap_draw() draws into, for its
// scissor: 320x240 (the bottom screen) by default, 400x240 for the top one.
// 0 restores the default.
void minimap_set_screen(float w, float h);

void minimap_draw(Minimap* m, float worldX, float worldY, float headingRad,
	float x, float y, float w, float h, MinimapMode mode,
	const MinimapMarker* markers, int markerCount, const MinimapGps* gps);

// ICON_SATELLITE (GPS_Search_Group's icon, guid 924606), for the caller that
// draws the group. False when InGameFreeRoam.bun did not give it.
bool minimap_satellite(const Minimap* m, C2D_Image* out);
