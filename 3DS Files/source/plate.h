// A car's own licence plate text. The game ships one plate, "UNDRGND 2"; this cleans
// that wording off the plate's picture and letters the player's text in its place.
#pragma once

#include <stdbool.h>
#include <stddef.h>

// Most characters on a plate, as many as the game's own has.
#define PLATE_TEXT_MAX 8

// Copies `in` to `out` as it can go on a plate: capitals, unknown characters dropped,
// no spaces at the ends, PLATE_TEXT_MAX characters at most. "" when nothing is left.
void plate_clean(const char* in, char out[PLATE_TEXT_MAX + 1]);

// Letters `text` onto the plate's texture, `tex` being the LICENSE_PLATE entry of
// CARS/PLATES.nfsk as it lies in the kit: 128x64 RGB565 in the PICA's tiled order with
// its three smaller levels behind it. False, with nothing changed, when the texture is
// of another size or there is no text.
bool plate_paint(unsigned char* tex, size_t size, int w, int h, const char* text);

// Draws the shop menu's licence plate icon, in the flat style of the game's own ones:
// PLATE_ICON_DIM square, LA8, tiled.
#define PLATE_ICON_DIM 64
void plate_icon(unsigned char la[PLATE_ICON_DIM * PLATE_ICON_DIM * 2]);
