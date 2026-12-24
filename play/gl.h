/* Resident playback module (gapless): shared definitions. */
#ifndef GL_H
#define GL_H
#include "fw.h"

#define GL_MAGIC   0x35334c47u      /* "GL35" */
#define GL_VERSION "7.2.0"

/* ---- firmware (V3.0.0), see docs/GAPLESS_PLAN.md section 7 ---------------- */
#define TICKS        (*(volatile u32 *)0x0300c170)        /* 10 ms */
#define PLAY_STATE   (*(volatile u16 *)0x0300c03a)        /* 0 play, 3 paused, 1/2 FF/REW */
#define OUT          ((volatile u8 *)0x0300c008)          /* decode handler state block */
#define DEC_STATE    (*(volatile u16 *)0x0300c010)        /* 0 running, 4 stopped */
#define DMA_BUSY     (*(volatile u32 *)0x0300c01c)        /* 0: DMA ran dry (or idle) */
#define STARVED      (*(volatile u32 *)0x0300c020)        /* 1: waiting for B */
#define CODEC_TYPE   (*(volatile u32 *)0x03039c74)        /* 6 = FLAC, 0xff = none */
#define CINFO        ((volatile u32 *)0x03039c00)         /* [0] cur ms [1] total [3] bits [4] rate [5] ch [9] ready [10] pending [11] eof */
#define GLUE_TAB     ((u32 *)0x030350a0)                  /* codec glue entry per type */
#define FLAC_SLICE   ((volatile u32 *)0x0303c7d4)         /* FLAC glue slice state: [1] pos [2] total */
#define CTL          ((volatile u32 *)0x030394e8)         /* mod33 control block (word index) */
#define TRACK        (*(volatile u32 **)0x030394f4)       /* [0] total ms [1] cur ms; +8 rate, +0x9c bits */
#define FI           ((volatile u8 *)0x0300c834)          /* file info / playlist */
#define SETTINGS     ((volatile u8 *)0x0300c190)
#define AUDIO_H      (*(volatile u32 *)0x0300457c)        /* current audio file handle */

#define fw_msg_test  FW(0x0306ba00, int, u32 id)          /* nonzero if set, no clear */
#define fw_msg_post  FW(0x0306b9a0, void, u32 id)
#define fw_msg_clear FW(0x0306b9e2, void, u32 id)
#define fw_advance   FW(0x03060cec, void, volatile u8 *fi, int n)  /* playlist step on a file-info struct */
#define TAGBUF       ((volatile u8 *)0x030396a8)          /* titles of the current entry (library lists) */
#define TAGBUF_SIZE  0x556
#define FI_SIZE      0x348
#define AB_STATE     (*(volatile u8 *)0x03039694)         /* A-B repeat */
#define PLAY_C130    (*(volatile u32 *)0x0300c130)        /* AudioStart / next-track set it to 2 */
#define TICK_STAMP   (*(volatile u32 *)0x0300c12c)        /* ticks at the last track start */
#define GL_SWITCH    (SETTINGS[0x241])                    /* Settings > Gapless Playback, 0 = enabled */

#define FI16(o)      (*(volatile u16 *)(FI + (o)))
#define FI32(o)      (*(volatile u32 *)(FI + (o)))
#define FW_PRINTF    0x03071f44

/* B core, FLAC image (mod78) */
#define B_INFO       ((volatile u32 *)0x010529b0)         /* [6..7] total samples, [10..11] decoded */
#define B_OUTIDX     (*(volatile u32 *)0x010222a4)        /* output buffer index */
#define B_OUTTAB     ((volatile u32 *)0x010222b4)         /* output buffer base per index */
#define B_OUTOFF     (*(volatile u32 *)0x01022114)
#define B_FRAMES     (*(volatile u32 *)0x010222ac)        /* frames of the last decoded frame */
#define B_CTX        ((volatile u32 *)0x01042958)         /* FLAC context; +0x54 = pieces pending */
#define B_OUT_LO     0x0102694c
#define B_OUT_HI     0x0103e94c

/* ---- RAM used outside the module (free while mod33 is loaded) --------------- */
#define GL_LOG       0x03096400       /* event ring, survives a service restart */
#define GL_LOG_SIZE  0x2000
#define GL_STASH     0x03087c30       /* final-frame stash (packed PCM) */
#define GL_STASH_MAX 0x8000
#define GL_FI_NEXT   0x0308fc30       /* chain: file info of the armed next entry */
#define GL_FI_CUE    0x03090000       /* CUE: peek copy of the file info */
#define GL_TAG_BAK   0x03090400       /* CUE / chain: tag buffer backup during a peek */
#define GL_TEXT      0x03087c30       /* log text while flushing (all of the above idle) */
#define GL_TEXT_END  0x03090c00
#define GL_CANARY    0x03090c00       /* never used: canary proves the range stays free */
#define GL_CANARY_END 0x03092138

/* ---- module ------------------------------------------------------------------ */
extern u32 gl_magic;
void gl_init(void);
u32 gl_now_us(void);
u32 gl_irq_off(void);
void gl_irq_restore(u32 primask);

/* events */
enum {
    EV_INIT = 1, EV_CMD, EV_MB1, EV_MB2, EV_PCM, EV_WRAP, EV_STARTED, EV_EOF, EV_EOF2,
    EV_EOF3, EV_STAT, EV_UNDER, EV_F3, EV_FLUSH, EV_CUE, EV_ARM, EV_CHAIN, EV_FAIL, EV_COMMIT,
    EV_STASH, EV_DISARM, EV_MBOX,
};
void gl_log(u32 id, u32 a, u32 b, u32 c);
void gl_log_flush(void);
void gl_log_flush_n(u32 max);
void gl_log_flush_small(void);
#ifndef GL_LOG_FILE
#define GL_LOG_FILE  0                   /* 1 (make GAPLOG=1): write CFWGAP.TXT (pause 2 s, after arm, track start) */
#endif
extern u32 gl_log_file;                  /* = GL_LOG_FILE; a variable so the emulator tests can switch it */
#define GL_STEP_DIAG 0                   /* diagnostic: log written before each deferred chain send / commit step */
#define GL_DEFER     1                   /* chain commands sent from the service pass, not from the IRQ that saw B's reply */
u32 gl_log_dirty(void);
extern u32 gl_flush_req;            /* thread: write the log at the next service pass */
void gl_copy(volatile void *dst, const volatile void *src, u32 n);
int gl_same(const volatile void *a, const volatile void *b, u32 n);
static inline int gl_enabled(void) { return GL_SWITCH == 0; }

#endif
