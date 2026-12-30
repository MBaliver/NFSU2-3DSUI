// etm_player.h -- plays an .etm movie, the Old 3DS edition's format.
//
// Each picture is ETC1 blocks, which the GPU decodes itself: a frame is a copy of the
// blocks that changed into the texture on screen. tools/fmv_etm_pack.py makes the files
// and describes them.
#ifndef ETM_PLAYER_H
#define ETM_PLAYER_H

#include <3ds.h>
#include <citro2d.h>

typedef struct EtmPlayer {
	double   fps;
	unsigned frames_decoded;
	bool     tex_ready;
	int      picW, picH;

	// The reader thread's. It keeps `ring` full of the file from `fileAt` on.
	int      fd;
	Thread   thread;
	LightEvent wake;
	volatile bool quit, readFailed;
	u8*      ring;
	volatile u32 head, tail;   // bytes written and bytes used, counting up
	u32      dataEnd, fileAt;

	u32      frameCount, maxFrame;
	u32*     keys;             // frame, offset pairs
	u32      keyCount;
	u8*      frame;            // one frame, taken out of the ring
	C3D_Tex  tex;
	Tex3DS_SubTexture sub;
	C2D_Image image;

	u64      ticks, ticksMax;
	unsigned shown, waits, skipped;
} EtmPlayer;

bool etm_player_open(EtmPlayer* p, const char* path);
// Brings the picture up to frame `want`. False once the movie is over. Call after
// C3D_FrameBegin(), when the GPU is done with the texture.
bool etm_player_advance(EtmPlayer* p, unsigned want);
void etm_player_draw(EtmPlayer* p, float x, float y, float w, float h);
void etm_player_close(EtmPlayer* p);

#endif
