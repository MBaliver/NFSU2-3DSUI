/*
 * movie.c -- picks a decoder per movie and forwards to it; see movie.h.
 */
#include "movie.h"
#include "dbglog.h"
#include "edition.h"
#include <stdio.h>
#include <string.h>

static bool g_hwVideo = true;
static bool g_hwSelfTest = false;

static void movie_log(const char *msg) {
    dbglog_line("[movie] ", msg);
}

void movie_set_policy(bool hwVideo, bool hwSelfTest) {
    g_hwVideo = hwVideo;
    g_hwSelfTest = hwSelfTest;
    /* HwVideo=0 is the all-CPU baseline: no MVD, and no Y2R under VP6. */
    vp6_set_hw_colour(hwVideo);
}

bool movie_open(MoviePlayer *m, const char *mvdPath, const char *vp6Path, int vp6DownscaleDiv) {
    char b[700];
    memset(m, 0, sizeof(*m));
    /* The Old 3DS has no video hardware: its clips are .etm, beside the .mvd. */
    if (NFS_O3DS && mvdPath && g_hwVideo) {
        char path[512];
        const char *dot = strrchr(mvdPath, '.');
        snprintf(path, sizeof(path), "%.*s.etm",
                 dot ? (int)(dot - mvdPath) : (int)strlen(mvdPath), mvdPath);
        if (etm_player_open(&m->etm, path)) {
            m->gpu = true;
            snprintf(b, sizeof(b), "%s: %s", path, movie_backend(m));
            movie_log(b);
            return true;
        }
        snprintf(b, sizeof(b), "%s is not on the card or would not open -- the slow software "
                 "decoder plays the .vp6", path);
        movie_log(b);
    }
    if (mvdPath && !NFS_O3DS && (g_hwVideo || g_hwSelfTest)) {
        if (mvd_player_open(&m->mvd, mvdPath, g_hwSelfTest)) {
            m->hw = true;
            snprintf(b, sizeof(b), "%s: %s", mvdPath, movie_backend(m));
            movie_log(b);
            return true;
        }
    }
    if (vp6_player_open(&m->vp6, vp6Path, vp6DownscaleDiv)) {
        snprintf(b, sizeof(b), "%s: %s%s", vp6Path, movie_backend(m),
                 !mvdPath ? " (no hardware version)" : !g_hwVideo ? " (HwVideo=0)" : "");
        movie_log(b);
        return true;
    }
    return false;
}

bool movie_advance(MoviePlayer *m, unsigned wantFrame) {
    if (NFS_O3DS && m->gpu)
        return etm_player_advance(&m->etm, wantFrame);
    if (!m->hw) {
        if (NFS_O3DS)
            vp6_player_set_due(&m->vp6, wantFrame);
        return vp6_player_advance(&m->vp6);
    }
    /* The MVD decodes ahead on its own thread, so after a hitch it jumps
     * straight to the frame that is due. */
    unsigned have = m->mvd.frames_decoded;
    unsigned count = wantFrame >= have ? wantFrame + 1 - have : 1;
    return mvd_player_advance(&m->mvd, count);
}

void movie_draw(MoviePlayer *m, float boxX, float boxY, float boxW, float boxH) {
    if (NFS_O3DS && m->gpu)
        etm_player_draw(&m->etm, boxX, boxY, boxW, boxH);
    else if (m->hw)
        mvd_player_draw(&m->mvd, boxX, boxY, boxW, boxH);
    else
        vp6_player_draw(&m->vp6, boxX, boxY, boxW, boxH);
}

void movie_close(MoviePlayer *m) {
    if (NFS_O3DS && m->gpu)
        etm_player_close(&m->etm);
    else if (m->hw)
        mvd_player_close(&m->mvd);
    else
        vp6_player_close(&m->vp6);
    m->hw = m->gpu = false;
}

double movie_fps(const MoviePlayer *m) {
    return NFS_O3DS && m->gpu ? m->etm.fps : m->hw ? m->mvd.fps : m->vp6.fps;
}

unsigned movie_frames_decoded(const MoviePlayer *m) {
    return NFS_O3DS && m->gpu ? m->etm.frames_decoded : m->hw ? m->mvd.frames_decoded : m->vp6.frames_decoded;
}

bool movie_tex_ready(const MoviePlayer *m) {
    return NFS_O3DS && m->gpu ? m->etm.tex_ready : m->hw ? m->mvd.tex_ready : m->vp6.tex_ready;
}

void movie_dims(const MoviePlayer *m, int *vidW, int *vidH, int *texW, int *texH) {
    if (NFS_O3DS && m->gpu) {
        *vidW = m->etm.picW; *vidH = m->etm.picH;
        *texW = m->etm.tex.width; *texH = m->etm.tex.height;
    } else if (m->hw) {
        *vidW = m->mvd.picW; *vidH = m->mvd.picH;
        *texW = m->mvd.codedW; *texH = m->mvd.codedH;
    } else {
        *vidW = m->vp6.vid_w; *vidH = m->vp6.vid_h;
        *texW = m->vp6.tex_w; *texH = m->vp6.tex_h;
    }
}

const char *movie_backend(const MoviePlayer *m) {
    if (NFS_O3DS && m->gpu)
        return "ETC1 blocks, decoded by the GPU";
    if (!m->hw)
        return m->vp6.y2r ? "software VP6, hardware colour (Y2R)" : "software VP6";
    return m->mvd.selfTest ? "hardware path SELF-TEST card" : "hardware H.264 (MVD)";
}
