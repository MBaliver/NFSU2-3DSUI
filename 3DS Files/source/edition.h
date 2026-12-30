// Which edition this build is (the Makefile's MODEL).
//
// One source folder makes two programs. NFS_O3DS is 1 in the Old 3DS's
// (NFSU2-O3DS) and 0 in the New 3DS's (NFSU2-3DS). Whatever the Old 3DS needs
// done differently is behind it, so the New 3DS's build stays what it was.
// docs/old3ds-edition.md lists every such place.
//
// All of it is drawing, memory, threads and buttons. The driving simulation must
// not depend on NFS_O3DS: the two editions race each other over local wireless.
#ifndef EDITION_H
#define EDITION_H

#ifndef NFS_O3DS
#define NFS_O3DS 0
#endif

#include <stdbool.h>

// The hydraulics' button when the config names none: 0 is the C-stick. An Old 3DS
// has no C-stick, so there it is L with the Circle Pad.
#define EDITION_HYD_KEY (NFS_O3DS ? KEY_L : 0)

// Put between a profile's name and its settings files' (.display, .controls): the
// two editions share one card and must not take each other's picture or buttons.
#define EDITION_FILE_EXT (NFS_O3DS ? "-o3ds" : "")

// Help's button in the menus, as the pad sheet's letter: ZL, or on an Old 3DS, which
// has none, SELECT.
#define EDITION_HELP_GLYPH (NFS_O3DS ? 'e' : 'l')

// True on the frame SELECT is let go without having been used with the D-Pad. That is
// Help in the Old 3DS edition's menus; always false in the other.
bool edition_select_tapped(void);

// The core the workers run on (world loader, music stream, movie decoder). An Old
// 3DS has no core 2, so there they share the game's core.
#define EDITION_WORKER_CORE (NFS_O3DS ? 0 : 2)

// The core for the small threads that may otherwise run on either core. On an Old
// 3DS core 1 is left to the system: the GPU's service runs there, and time the
// game takes from it comes back as long waits on every GPU request.
#define EDITION_ANY_CORE    (NFS_O3DS ? 0 : -1)

// The share of core 1 the app asks for, in percent (APT_SetAppCpuTimeLimit).
#define EDITION_CORE1_PCT   (NFS_O3DS ? 5 : 80)

#endif
