/*
 * Phase 0: CUE continue-through (docs/GAPLESS_PLAN.md section 2.2).
 *
 * The service loop refreshes the decode position once per pass with
 * "bl 0x03084106" at 0x03083bce and stores it in track-info +4 (cur ms). The
 * decode handler ends a CUE track when cur ms >= file info +0x4c (end) and
 * stock then tears everything down, reboots B, reopens the same file and
 * seeks to start + 1.5 s. gl_time wraps that call: when the boundary is
 * reached and the next playlist entry is the next CUE track of the same file,
 * starting exactly where this one ends, the file info is advanced in place
 * and the decoder simply keeps going. Thread context (service pass).
 */
#include "fw.h"
#include "gl.h"

#define fw_time      FW(0x03084106, void, u32 *ms)

#define SH16(o)      (*(volatile u16 *)(sh + (o)))
#define SH32(o)      (*(volatile u32 *)(sh + (o)))

u32 gl_cue_n;                   /* boundaries continued through */
u32 gl_cue_declined;            /* entry number + 1 whose boundary was left to stock */

/* list types whose step reads the library DB only (no directory walk): 0/1/3/4/5/100 */
static int library_list(u32 t)
{
    return t <= 1 || t == 3 || t == 4 || t == 5 || t == 100;
}

/* play mode (track-info +0x1c, a copy of settings +0x6d) -> pre-step of the
 * next-track switch (0x03082352) on file info +0xa, or -1: never continue */
int gl_mode_prestep(volatile u32 *track)
{
    u32 mode = track[0x1c / 4];
    if (mode == 0)
        return 2;                       /* repeat all */
    if (mode == 4)
        return 3;                       /* repeat all, folder jumping */
    if (mode == 2 || mode == 6) {       /* to the end of the list */
        if (track[0x20 / 4] == 1 || FI16(2) >= FI16(0))
            return -1;
        return mode == 2 ? 2 : 0;       /* 0: mode 6 leaves +0xa alone */
    }
    return -1;                          /* repeat one, shuffle, play one, ... */
}

/* 0 = eligible, else the reason for the log */
static u32 cue_reason(volatile u32 *track)
{
    if (!gl_enabled())
        return 1;
    if (PLAY_STATE != 0 || DEC_STATE != 0)
        return 2;
    if (FI16(0xc) == 1)
        return 3;                       /* shuffle order */
    if (!library_list(FI16(0xf2)))
        return 4;
    if (gl_mode_prestep(track) < 0)
        return 5;
    if (*(volatile u32 *)&AB_STATE)
        return 6;                       /* A-B repeat */
    if (fw_msg_test(0x1db))
        return 8;                       /* going backwards */
    return 0;
}

/* the bookkeeping AudioStart does after a track start (mod33 0x03081ffe) */
void gl_track_started_ui(void)
{
    *(volatile u8 *)0x0300c141 = 0;
    fw_msg_post(0xf7);                  /* Now Playing: reload titles / cover */
    fw_msg_clear(0x1db);
    fw_msg_post(0x2b);
    PLAY_C130 = 2;
    fw_msg_post(0x23);
    TICK_STAMP = TICKS;
}

void gl_time(u32 *out)
{
    fw_time(out);
    volatile u32 *track = TRACK;
    u32 cur = *out;
    if (!track || FI32(0x44) != 1 || cur < FI32(0x4c) || cur == ~0u)
        return;
    u32 entry = FI16(2);
    if (gl_cue_declined == entry + 1)
        return;                         /* already left to stock, which ends the track now */

    u32 why = cue_reason(track);
    if (!why) {
        volatile u8 *sh = (volatile u8 *)GL_FI_CUE;
        gl_copy(sh, FI, FI_SIZE);
        gl_copy((volatile u8 *)GL_TAG_BAK, TAGBUF, TAGBUF_SIZE);
        int pre = gl_mode_prestep(track);
        if (pre)
            SH16(0xa) = pre;
        fw_advance(sh, 1);
        u32 end = SH32(0x4c) ? SH32(0x4c) : track[0];
        if (SH32(0x44) != 1 || !gl_same(sh + 0x34, FI + 0x34, 8) || SH32(0x48) != FI32(0x4c) ||
            SH16(2) != entry + 1 || end <= SH32(0x48)) {
            why = 7;                    /* next entry is not the continuation */
        } else {
            SH32(0x4c) = end;
            gl_copy(FI, sh, FI_SIZE);   /* titles are already in the tag buffer */
            CTL[1] = 0;                 /* consecutive errors */
            CTL[2] = 0;                 /* manual skip */
            gl_track_started_ui();
            gl_cue_n++;
            gl_cue_declined = 0;
            gl_log(EV_CUE, 0, entry + 1, end);
            return;                     /* stock stores cur ms, now < the new end */
        }
        gl_copy(TAGBUF, (volatile u8 *)GL_TAG_BAK, TAGBUF_SIZE);
    }
    gl_cue_declined = entry + 1;
    gl_log(EV_CUE, why, entry, FI16(0xf2) << 16 | (track[0x1c / 4] & 0xffff));
}
