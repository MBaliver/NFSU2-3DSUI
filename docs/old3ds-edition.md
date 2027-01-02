# The Old 3DS edition

`NFSU2-O3DS.cia` is the same game built for the Old 3DS, Old 3DS XL and 2DS. It comes
from the same source as the New 3DS's CIA and reads the same game data folder; what
differs is behind `NFS_O3DS` in `source/edition.h`. It has its own title ID, so both can
be installed. The New 3DS edition's picture and behaviour are not touched by any of this.

## Building

```powershell
powershell -ExecutionPolicy Bypass -File tools/build_cia.ps1 -Model o3ds
```

`-Model n3ds` builds the New 3DS edition alone, and `all` (the default) both.

## What the console has less of

| | New 3DS | Old 3DS |
|---|---|---|
| CPU | 804 MHz, L2 cache | 268 MHz, no L2 cache |
| Memory for the game | 178 MB mode | 80 MB mode |
| Cores | 0, 1 and 2 | 0, and a small share of 1 |
| Video decoder, C-Stick, ZL, ZR | yes | no |

The GPU is the same, so the edition is mostly about CPU time and memory.

## Memory

- The world streams sections within 170 m and draws them within 260 m (260 and 400 on the
  New 3DS). Fog hides the end of the street.
- The largest level of a big car texture stays in the file, and car skins are half size:
  `model3d.c`, in the texture load. `model3d_set_skin()` halves the composed skin to fit.
- Street textures are half size (`computeTexBaseLevel()` in `world.c`). Most of them move to
  video memory.
- Menu art is 16-bit and half size (`texpack.c`).
- The heap is 22 MB, from 28 (`heapcfg.c`).

## Speed

- `o3dsdraw.c` replaces several citro3d calls with versions that write the same command
  words with fewer function calls, and leaves out state changes that change nothing. The
  Makefile's `--wrap` flags put them in.
- Each section lists which draws every scenery object is part of (`buildInstBatches()`).
  A frame marks the draws of the objects in range and never looks at the others.
- The sound graphs run in one jump-table loop (`vmRunForward()` in `aems.c`), in both
  editions. A graph that does not run straight through keeps the general loop.
- A traffic car, an opponent, a shadow or a headlight pool wholly outside the view is not
  worked out or drawn (`ballInView()`, `roadLight()`), in both editions. With the 3D slider
  up, cars and their shadows are always drawn.
- The traffic's driver and lane walk skip sums whose result is unused or unchanged, in both
  editions. The cars drive exactly as before.
- `collectRanges()` works out what a world batch draws before any state is bound, and a
  section with nothing in view does no set-up.
- Scenery drops out at 0.45 of the New 3DS's distance (`LOD_REACH`).
- The GPU is handed work at most five times a frame, from 14: each hand-over is a request
  to a service.
- The first run starts at performance level 2, with fog, the near scenery's full models
  and the simple car shadow. As on the PC, that level leaves out car and road reflections,
  the bleached colours, over-bright lights, motion blur, light streaks, particles, depth of
  field, raindrops on the lens, and the car's plate and window decals. Every option can still be turned up in
  the Display menu: level 5 takes about 79 ms in the same city street.
- The painted panels' gloss is drawn for near cars only.
- The sound graphs catch up at most two ticks a frame.
- While a street section is loading, the main thread steps aside for 5 ms a frame, 10 for a
  late one (`loaderShare()`). The loader shares its core and got nothing from a busy frame:
  sections took up to 23 seconds in a race, and now take under 2.
- The workers run on core 0. The game asks for 5% of core 1, because the system's GPU
  service runs there and a larger share slows every hand-over.

In Azahar at 30% clock (see Testing), a four-car race takes about 48 ms a frame, about 21
FPS. Two city streets take 52 and 57 ms (43 to 65), 17 to 19 FPS, and an open road with
traffic passing 59 ms, 17 FPS. Traffic is the same as on the New 3DS, up to 16 cars of four
types. How much it costs depends on how many of the cars are on screen. On a real Old 3DS a race ran at
about 45 to 60 ms a frame.

The simulation is the same in both editions, and must stay so: consoles of either kind
can meet in a Local Wireless race.

- Streets are read ahead for the point 5 s in front of the car, 3 s on the New 3DS.
- When the wanted sections do not all fit, one close ahead replaces the last in loading order that is well past it
  and over 100 m from the car (`streamFarther()` in world.c).
- An object keeps its detail level until it is 10 % past the cut-off (`LOD_KEEP` in model3d.c). The cut-offs are close
  here, and without this objects blink as the camera turns.
- Cars keep theirs the same way (`CAR_LOD_KEEP` in world.c), so a rival holding its distance does not flick between two.

## Controls

The console has no ZL or ZR, so the menus' Help is on SELECT, and whatever is set to ZL or
ZR in Controls is SELECT + D-Pad Down or SELECT + D-Pad Up (`o3dsinput.c`).

## Movies

The game's movies are VP6, which an Old 3DS cannot decode in time: the opening movie takes
176 ms a picture at 30% clock, and one is due every 33 ms. This edition plays `.etm` copies
instead: 400x240 pictures in ETC1, a format the GPU reads by itself, so a picture costs the
CPU under 1 ms and plays at the full 30 a second (`etm_player.c`). They look slightly
blockier than the originals.

Data Setup makes them when "Make movies for" is Old 3DS / 2DS or Both
(`tools/stage.py --console o3ds` or `both`). On their own:

```powershell
python tools/fmv_etm_pack.py --out <GameDir>/video --all
```

The 28 files take 764 MB in `video/`. A movie without its `.etm` is played from the `.vp6`,
slowly. A card used only in an Old 3DS does not need the `.vp6` or `.mvd` files.

## Testing

`tools/run_azahar_test_career.ps1 -O3ds -PortableDir <folder>` runs this edition in an
Azahar with its CPU clock at 30% (`-OldClock`), which is close to the console for CPU
time. Azahar times neither the GPU nor the caches as the console does, so its figures
are a guide to CPU time only.

`DbgPrime=<0-3>` sets how the first draw after a shader change is covered: 3 (this
edition's default) drains the GPU around it, 1 is what the New 3DS edition does. The
console can lose draws there; Azahar never does. `DbgBeamOnePass=0` draws the road in
the headlight beam twice instead of once, which is slower but never loses the road.
A new pass that binds its own program and draws into the scene must call
`model3d_draw_prime()` right before its first draw, or it can go out with the last
draw's blend for a frame.

`DbgQuietAfter=<seconds>;` in `nfsu2_config.txt` stops the log that long after the world
opens, but for a frame rate line every 60 frames. Use it to compare speeds.
