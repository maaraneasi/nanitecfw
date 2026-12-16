/*
 * Resident playback module (firmware module 35): gapless playback.
 *
 * Alive whenever the music service (mod33) is loaded; see play/link.ld and
 * docs/GAPLESS_PLAN.md. Hooks: play/hooks.txt, shims: play/start.S.
 *
 * Contexts: gl_ev1/gl_ev2 run in the codec / file mailbox IRQs, gl_getpcm in
 * the decode handler (PendSV, lowest priority) or in thread code (AudioStart,
 * resume, seek), gl_service_pre/gl_cmd/probes in thread context.
 */
#include "fw.h"
#include "gl.h"

u32 gl_magic;
u32 gl_flush_req;
u32 gl_log_file = GL_LOG_FILE;

void gl_log_reset_if_bad(void);
void gl_canary_fill(void);
u32 gl_canary_check(u32 *first);
u32 gl_log_dirty(void);

/* chain.c / arm.c */
int gl_chain_ev1(u32 cmd, u32 data);
void gl_chain_ev2(u32 cmd, u32 data);
int gl_chain_eof(void);
int gl_stash_pending(void);
int gl_stash_take(u32 *ptr, u32 *len);
int gl_chain_getpcm(u32 *ptr, u32 *len);
void gl_chain_service(void);
void gl_chain_cmd(u32 cmd);
void gl_chain_track_start(void);
int gl_chain_busy(void);

/* ---- per-track statistics ------------------------------------------------------ */
static u32 chunks, starves, unders, d_n, d_sum, d_min, d_max;
static u32 t_req;               /* time the glue asked B for a frame (FLAC only) */
static u32 window;              /* log every pcm / mb1 event while nonzero */

static void stats_reset(void)
{
    chunks = starves = unders = d_n = d_sum = d_max = 0;
    d_min = ~0u;
    t_req = 0;
}

/* service pass period */
u32 gl_svc_n, gl_svc_min = ~0u, gl_svc_max, gl_svc_sum;
static u32 svc_last, pause_since, paused, f3_seen;

/* music service init (patches/gapless_10_mod33_init.S), before stock MusicInit */
__attribute__((section(".text.entry"))) void gl_init(void)
{
    gl_magic = GL_MAGIC;
    gl_log_reset_if_bad();
    u32 first, bad = gl_canary_check(&first);
    gl_canary_fill();
    stats_reset();
    /* a = 1: no earlier fill to compare against (first service start since boot / refresh) */
    gl_log(EV_INIT, bad == ~0u, bad > 0xffff ? 0xffff : bad, first);
}

static int near_end(void)
{
    u32 total = CINFO[1], cur = CINFO[0];
    return total && cur + 1500 >= total;
}

/* ---- codec mailbox (B -> A channel 1), before the stock case; 1 = swallow ---- */
int gl_ev1(u32 cmd, u32 data)
{
    u32 now = gl_now_us();
    if (cmd == 5) {
        if (t_req) {
            u32 d = now - t_req;
            d_n++;
            d_sum += d;
            if (d < d_min) d_min = d;
            if (d > d_max) d_max = d;
            t_req = 0;
        }
        if (window || near_end())
            gl_log(EV_MB1, 0, cmd, data);
        return 0;
    }
    gl_log(EV_MB1, 0, cmd, data);
    if (gl_chain_ev1(cmd, data))
        return 1;
    if (cmd == 6) {
        if (CODEC_TYPE == 6) {
            u32 idx = B_OUTIDX, frames = B_FRAMES, bits = CINFO[3];
            u32 ptr = idx < 2 ? B_OUTTAB[idx] + B_OUTOFF : 0;
            u32 bytes = frames * bits / 4, sum = 0, nz = 0;
            if (frames && frames <= 0x2000 && ptr >= B_OUT_LO && ptr + bytes <= B_OUT_HI)
                for (const volatile u8 *p = (const u8 *)ptr; p < (const u8 *)ptr + bytes; p++) {
                    sum += *p;
                    nz |= *p;
                }
            gl_log(EV_EOF, idx, frames, B_INFO[10]);
            gl_log(EV_EOF2, B_CTX[0x54 / 4] != 0, B_INFO[11], B_INFO[6]);
            gl_log(EV_EOF3, nz != 0, FLAC_SLICE[2] - FLAC_SLICE[1], sum);
            extern u32 gl_cur_total;
            gl_log(EV_EOF3, 2, B_INFO[10] - frames, gl_cur_total);   /* block start, STREAMINFO total */
        }
        u32 davg = d_n ? d_sum / d_n : 0;
        gl_log(EV_STAT, unders > 255 ? 255 : unders, starves > 0xffff ? 0xffff : starves,
               (d_max / 100) << 16 | (davg / 100 & 0xffff));
        gl_log(EV_STAT, 1, chunks > 0xffff ? 0xffff : chunks, (d_min == ~0u ? 0 : d_min / 100) << 16 | CINFO[4] / 10);
        window = 12;
        if (gl_chain_eof())
            return 1;                   /* chain started: stock must not see the EOF */
    }
    return 0;
}

/* ---- file mailbox (B -> A channel 2): log everything but the read traffic ----- */
void gl_ev2(u32 cmd, u32 data)
{
    gl_chain_ev2(cmd, data);
    if (cmd != 0x6b && cmd != 0x69 && cmd != 0x6f && cmd != 0x6d && cmd != 0x0f && cmd != 0x11)
        gl_log(EV_MB2, 0, cmd, data);
}

/* ---- get-PCM (replaces the mod33 stub 0x030841d8) -------------------------------- */
typedef int (*glue_fn)(u32 cmd, u32 a, u32 b, u32 c);

int gl_getpcm(u32 *ptr, u32 *len)
{
    u32 type = CODEC_TYPE;
    if (type == 0xff)
        return -1;
    if (gl_stash_pending()) {           /* final block of the previous file first */
        chunks++;
        return gl_stash_take(ptr, len);
    }
    if (type == 6 && gl_chain_getpcm(ptr, len)) {   /* EOF seen: start the chain */
        chunks++;
        return 1;
    }
    if (DEC_STATE == 0 && chunks > 2 && !DMA_BUSY && PLAY_STATE == 0) {
        unders++;
        gl_log(EV_UNDER, 0, chunks, 0);
    }
    /* FLAC glue sends B "decode next" iff the slice is used up and B is ready or idle */
    if (type == 6 && FLAC_SLICE[1] >= FLAC_SLICE[2] && !t_req &&
        ((CINFO[9] == 1 && CINFO[11] != 1) || (CINFO[9] != 1 && CINFO[10] == 0)))
        t_req = gl_now_us();
    int r = ((glue_fn)GLUE_TAB[type])(0xA, (u32)ptr, (u32)len, 0);
    if (r == 1)
        chunks++;
    else if (r == 2)
        starves++;
    if (window || (r != 1 && r != 2) || near_end()) {
        gl_log(EV_PCM, r & 0xff, r == 1 ? *len : 0, DMA_BUSY << 16 | DEC_STATE);
        if (window)
            window--;
    }
    return r;
}

/* ---- music service, start of every pass (wrap of bl 0x0308304e) ----------------- */
void gl_service_pre(void)
{
    u32 now = gl_now_us();
    if (svc_last) {
        u32 dt = now - svc_last;
        gl_svc_n++;
        gl_svc_sum += dt;
        if (dt < gl_svc_min) gl_svc_min = dt;
        if (dt > gl_svc_max) gl_svc_max = dt;
    }
    svc_last = now;
    gl_chain_service();
    /* diagnostics: write the log after an arm / commit / track start, so a later
       freeze (watchdog reset clears RAM) still leaves the events before it */
    extern volatile u32 gl_chain_state;
    if (gl_log_file && gl_flush_req && gl_chain_state == 0 && !gl_stash_pending() && gl_log_dirty()) {
        gl_flush_req = 0;
        gl_log_flush_n(400);
        svc_last = 0;
    }
    if (fw_msg_test(0xf3)) {
        if (!f3_seen)
            gl_log(EV_F3, 0, 0, 0);
        f3_seen = 1;
    } else {
        f3_seen = 0;
    }
    /* paused for 2 s with B idle: write the log */
    if (PLAY_STATE == 3) {
        if (!paused) {
            paused = 1;
            pause_since = TICKS;
        } else if (gl_log_file && (int)(TICKS - pause_since) >= 200 && CINFO[10] == 0 && !gl_chain_busy() &&
                   gl_log_dirty()) {
            gl_log_flush();
            gl_svc_n = gl_svc_sum = gl_svc_max = 0;
            gl_svc_min = ~0u;
            svc_last = 0;
        }
    } else {
        paused = 0;
    }
}

/* ---- every music service command (thunk 0x0308178c -> 0x030830f0) --------------- */
void gl_cmd(u32 cmd, u32 param)
{
    /* any command restarts the 2 s quiet time before a flush: seeking runs in
       PLAY_STATE 3 too, and a held seek key repeats every ~160 ms */
    paused = 0;
    if (cmd != 0xff)            /* volume steps */
        gl_log(EV_CMD, 0, cmd, param);
    gl_chain_cmd(cmd);
}

/* ---- probes ----------------------------------------------------------------------- */
struct site { u32 ret, target; const char *tag; };
static const struct site sites[] = {
#define WRAP(ret, target, tag) { ret, target, tag },
#include "play_wraps.h"
#undef WRAP
    { 0, 0, 0 }
};

const char *gl_wrap_tag(u32 i)
{
    return i < sizeof sites / sizeof sites[0] - 1 ? sites[i].tag : "?";
}

/* bl site -> gl_wrap (start.S): log, return the original target */
u32 gl_wrap_enter(u32 lr)
{
    lr &= ~1u;
    for (u32 i = 0; sites[i].ret; i++)
        if (sites[i].ret == lr) {
            gl_log(EV_WRAP, 0, i, CODEC_TYPE);
            if (sites[i].target == 0x03082d30)      /* track end: about to tear down */
                window = 12;
            if (sites[i].ret == 0x0308201a)         /* AudioStart entry: stock track start */
                gl_chain_track_start();
            return sites[i].target | 1;
        }
    for (;;)
        ;   /* unreachable: every wrap site is in the table */
}

/* AudioStart done ("MusicService start ok" printf, a tail call) */
void gl_started(void)
{
    extern u32 gl_cue_declined;
    gl_cue_declined = 0;
    stats_reset();
    window = 12;
    u32 *t = (u32 *)TRACK;
    gl_log(EV_STARTED, CODEC_TYPE, CINFO[3], t ? t[2] : 0);
    gl_flush_req = 1;
}
