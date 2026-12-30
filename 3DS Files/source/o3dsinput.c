// The Old 3DS edition's stand-ins for the buttons that console lacks.
//
// Every read of the pad goes through here (the Makefile's --wrap flags).
// SELECT held with D-Pad Up reads as ZR, and with D-Pad Down as ZL; neither
// direction is seen by the game while SELECT is down. In the New 3DS edition the
// functions pass straight through.
#include <3ds.h>
#include "edition.h"

void __real_hidScanInput(void);
u32  __real_hidKeysHeld(void);
u32  __real_hidKeysDown(void);
u32  __real_hidKeysUp(void);

#if NFS_O3DS
#define CHORDS (KEY_DUP | KEY_DDOWN)

static u32 s_held, s_down, s_up;
static bool s_scanned;
static bool s_tapped;

void __wrap_hidScanInput(void) {
	__real_hidScanInput();
	const u32 raw = __real_hidKeysHeld();
	const u32 was = s_held;
	u32 now = raw;
	// A direction that began a chord stays out of the game until it is let go,
	// even if SELECT goes first.
	static u32 masked;
	if (raw & KEY_SELECT)
		masked |= raw & CHORDS;
	masked &= raw;
	now &= ~masked;
	if (raw & KEY_SELECT) {
		if (masked & KEY_DUP)
			now |= KEY_ZR;
		if (masked & KEY_DDOWN)
			now |= KEY_ZL;
	}
	static bool alone;
	const bool select = (raw & KEY_SELECT) != 0;
	s_tapped = !select && (was & KEY_SELECT) && alone;
	alone = select && !masked && (alone || !(was & KEY_SELECT));
	s_held = now;
	// Down and up edges the system saw between two reads are kept for every key
	// that is not part of a chord.
	const u32 plain = ~(CHORDS | KEY_ZL | KEY_ZR);
	s_down = (__real_hidKeysDown() & plain) | (now & ~was & ~plain);
	s_up = (__real_hidKeysUp() & plain) | (was & ~now & ~plain);
	s_scanned = true;
}

u32 __wrap_hidKeysHeld(void) { return s_scanned ? s_held : __real_hidKeysHeld(); }
u32 __wrap_hidKeysDown(void) { return s_scanned ? s_down : __real_hidKeysDown(); }
u32 __wrap_hidKeysUp(void)   { return s_scanned ? s_up : __real_hidKeysUp(); }
bool edition_select_tapped(void) { return s_tapped; }
#else
void __wrap_hidScanInput(void) { __real_hidScanInput(); }
u32 __wrap_hidKeysHeld(void)   { return __real_hidKeysHeld(); }
u32 __wrap_hidKeysDown(void)   { return __real_hidKeysDown(); }
u32 __wrap_hidKeysUp(void)     { return __real_hidKeysUp(); }
bool edition_select_tapped(void) { return false; }
#endif
