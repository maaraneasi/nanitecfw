/*
 * Phase 2, thread side: arm (open the next entry's file while the current one
 * still plays), disarm, and commit (switch file info / titles after the
 * chain). Runs in the service pass (gl_service_pre) and the command thunk.
 * Facts: docs/GAPLESS_PLAN.md 2.3 and the RE notes on mod34 0x03085bd0,
 * AudioStart 0x03081ffe and 0x030819b2.
 */
#include "fw.h"
#include "gl.h"

#define fw_open      FW(0x0305beba, int, volatile u8 *name, u32 dir, u32 index, u32 fsmode, const char *mode)
#define fw_close     FW(0x0305c388, int, int h)
#define fw_longname  FW(0x0305e478, int, u32 dir, u32 index, u32 fsmode, u8 *out)
#define tag_parse    FW(0x03081f6a, void, void)          /* mod33: own handle, fills TAGBUF */
#define FS_MODE_R    ((const char *)0x0300495c)          /* "R" */
#define OPEN_SEL     (*(volatile u8 *)0x0300c494)
#define LONGNAME     ((u8 *)0x03039578)
#define STALL        ((volatile u32 *)0x0300428c)
#define FD           ((volatile u8 *)0x03039c30)
#define fw_fread     FW(FREAD_ADDR, u32, void *dst, u32 n, u32 h)

#define SH8(o)       (*(volatile u8 *)(sh + (o)))
#define SH16(o)      (*(volatile u16 *)(sh + (o)))
#define SH32(o)      (*(volatile u32 *)(sh + (o)))

extern volatile u32 gl_chain_state, gl_armed, gl_next_size, gl_commit_pending;
extern volatile int gl_next_h, gl_close_pending_h;
int gl_mode_prestep(volatile u32 *track);
void gl_track_started_ui(void);
int gl_stash_pending(void);
void gl_stash_clear(void);
int gl_chain_old_h(void);
void gl_chain_timeout(void);
void gl_chain_abort_cmd(void);

static u32 arm_tried;                   /* arm failed for this track: do not retry */
static u32 last_why;                    /* last logged refusal (reset per track) */
u32 gl_cur_total;                       /* STREAMINFO total samples of the playing file (0 = unknown) */
u32 gl_next_ms;                         /* STREAMINFO length of the armed file, ms */
static u32 snap_mode, snap_entry, snap_h;
u32 gl_arm_n, gl_commit_n;

static u32 fs_mode(u32 list)
{
    return list == 10 ? 1 : list == 8 ? 2 : 3;
}

static int list_ok(u32 t)
{
    return t <= 1 || t == 3 || t == 4 || t == 5 || t == 100 || t == 10 || t == 99;
}

/* 0 = may arm now, else reason */
static u32 arm_reason(volatile u32 *track)
{
    if (!gl_enabled())
        return 1;
    if (CODEC_TYPE != 6 || FI32(0x44) != 0)
        return 2;
    if (PLAY_STATE != 0 || DEC_STATE != 0)
        return 3;
    u32 total = track[0], cur = track[1];
    if (!total || cur > total || total - cur > 10000 || total - cur < 1500)
        return 4;                       /* arm late: fewer races with the user */
    if (FI16(0xc) == 1 || !list_ok(FI16(0xf2)))
        return 5;
    if (gl_mode_prestep(track) < 0 || FI16(2) >= FI16(0))
        return 6;                       /* never wrap around the list */
    if (*(volatile u32 *)&AB_STATE || fw_msg_test(0x1db))
        return 7;
    return 0;
}

/* STREAMINFO of a file-info entry's file, read through a second handle (B
 * owns the first). Neither B's info block nor its block length gives the real
 * end of the stream (both off on device files). 0 = not a plain FLAC file
 * ("fLaC" + STREAMINFO first). Stock would reject such a file (B is rebooted,
 * its header parser fails); a chained B keeps the previous track's stream info
 * when the magic is missing (mod78 0x01002ca4) and would accept it, so the
 * chain must never open one (issue #5: wrong library entry -> crash). */
struct si { u32 rate, bits, ch, total; };

static int read_si(volatile u8 *fi, struct si *s)
{
    u8 name[16], b[42];
    OPEN_SEL = fi[0x5c];
    int h = fw_open(name, *(volatile u32 *)(fi + 0x34), *(volatile u32 *)(fi + 0x38) - 1,
                    fs_mode(*(volatile u16 *)(fi + 0xf2)), FS_MODE_R);
    if (h < 0 || h > 7)
        return 0;
    u32 n = fw_fread(b, sizeof b, h);
    fw_close(h);
    /* "fLaC", block header (type 0 = STREAMINFO, length 34), STREAMINFO from
     * byte 8: rate 20 bits at byte 18, channels-1 3 bits, bits-1 5 bits, total
     * samples 36 bits (bytes 21 low nibble .. 25) */
    if (n != sizeof b || b[0] != 'f' || b[1] != 'L' || b[2] != 'a' || b[3] != 'C' ||
        (b[4] & 0x7f) != 0 || b[5] != 0 || b[6] != 0 || b[7] != 34 || (b[21] & 0x0f) != 0)
        return 0;
    s->rate = (u32)b[18] << 12 | (u32)b[19] << 4 | b[20] >> 4;
    s->ch = (b[20] >> 1 & 7) + 1;
    s->bits = ((b[20] & 1) << 4 | b[21] >> 4) + 1;
    s->total = (u32)b[22] << 24 | (u32)b[23] << 16 | (u32)b[24] << 8 | b[25];
    return s->rate && s->total;
}

/* stream length in ms as B computes it (total * 1000 / rate), no 64-bit math */
static u32 si_ms(const struct si *s)
{
    return s->total / s->rate * 1000 + s->total % s->rate * 1000 / s->rate;
}

static void arm(volatile u32 *track)
{
    volatile u8 *sh = (volatile u8 *)GL_FI_NEXT;
    u32 why = 0;
    struct si cur, nx;
    arm_tried = 1;
    gl_cur_total = 0;
    if (!read_si(FI, &cur)) {
        gl_log(EV_ARM, 10, FI16(2), 0);
        return;
    }
    gl_cur_total = cur.total;
    gl_copy(sh, FI, FI_SIZE);
    gl_copy((volatile u8 *)GL_TAG_BAK, TAGBUF, TAGBUF_SIZE);
    int pre = gl_mode_prestep(track);
    if (pre)
        SH16(0xa) = pre;
    fw_advance(sh, 1);
    gl_copy(TAGBUF, (volatile u8 *)GL_TAG_BAK, TAGBUF_SIZE);
    if (SH16(2) != FI16(2) + 1 || SH32(0x44) != 0 || !gl_same(sh + 0x1c, FI + 0x1c, 3) ||
        SH8(0x5c) != FI[0x5c]) {
        why = 8;                        /* not the next FLAC file */
    } else if (!read_si(sh, &nx)) {
        why = 11;                       /* next entry is no plain FLAC file */
    } else if (nx.rate != cur.rate || nx.bits != cur.bits || nx.ch != cur.ch) {
        why = 12;                       /* format change: B would reject it after the close */
    } else {
        OPEN_SEL = SH8(0x5c);
        int h = fw_open(sh + 0x14, SH32(0x34), SH32(0x38) - 1, fs_mode(SH16(0xf2)), FS_MODE_R);
        if (h < 0 || h > 7 || h == (int)AUDIO_H) {
            why = 9;
        } else {
            struct file *f = (struct file *)(FILES + h * FILE_SIZE);
            gl_next_h = h;
            gl_next_size = f->size;
            gl_next_ms = si_ms(&nx);
            snap_mode = track[0x1c / 4];
            snap_entry = FI16(2);
            snap_h = AUDIO_H;
            gl_armed = 1;
            gl_arm_n++;
            gl_log(EV_ARM, 0, h, gl_cur_total);
            gl_flush_req = 1;
            return;
        }
    }
    gl_log(EV_ARM, why, SH16(2), FI16(0xf2));
}

/* thread: forget the armed file (interrupts masked against the chain start) */
static void disarm(u32 why)
{
    u32 pm = gl_irq_off();
    int h = -1;
    if (gl_armed && gl_chain_state == 0) {
        gl_armed = 0;
        h = gl_next_h;
        gl_next_h = -1;
    }
    gl_irq_restore(pm);
    if (h >= 0) {
        fw_close(h);
        gl_log(EV_DISARM, why, h, 0);
    }
}

/* fd struct for B's mailbox 0x65, as the FLAC case of 0x03081ad0 fills it (IRQ) */
void gl_fd_fill(int h, u32 size)
{
    for (u32 i = 0; i < 0x18; i += 4)
        *(volatile u32 *)(FD + i) = 0;
    FD[0] = h;
    *(volatile u32 *)(FD + 4) = size;
    *(volatile u32 *)(FD + 8) = ((struct file *)(FILES + h * FILE_SIZE))->pos;
    *(volatile u32 *)(FD + 0x14) = CODEC_TYPE;
}

/* track info from the new stream info, as 0x030819b2 (IRQ); 0 = invalid stream */
int gl_track_info_fill(void)
{
    volatile u32 *ti = TRACK;
    if (!ti)
        return 0;
    if (!CINFO[2] || !CINFO[4] || (int)CINFO[3] < 16 || !CINFO[1] || CINFO[5] > 2 ||
        CINFO[4] == 8000 || CINFO[4] == 384000)
        return 0;
    ti[0x14 / 4] = ti[0x18 / 4] = 0;
    ti[0] = CINFO[1];                   /* total ms */
    ti[1] = 0;                          /* cur ms: else the end detector compares the old one */
    ti[0x8 / 4] = CINFO[4];
    ti[0xc / 4] = CINFO[2];
    ti[0x10 / 4] = CINFO[5];
    ti[0x9c / 4] = CINFO[3];
    return 1;
}

/* diagnostic step mode: log + write the log between the commit's steps */
static void crumb(u32 step)
{
#if GL_STEP_DIAG
    gl_log(EV_COMMIT, step, FI16(2), FI16(0xf2));
    gl_log_flush_small();
#else
    (void)step;
#endif
}

/* thread: the new file plays; make the rest of the system follow (AudioStart's
 * file-info / metadata / bookkeeping part, nothing that touches audio) */
static void commit(void)
{
    volatile u8 *sh = (volatile u8 *)GL_FI_NEXT;
    int old = gl_chain_old_h();
    gl_commit_pending = 0;
    if (old >= 0)
        fw_close(old);
    crumb(1);
    gl_copy(FI, sh, FI_SIZE);
    CTL[1] = 0;                         /* consecutive errors */
    CTL[2] = 0;                         /* manual skip */
    CTL[0x24 / 4] = CTL[0x28 / 4] = CTL[0x2c / 4] = 0;
    CTL[0x38 / 4] = ~0u;
    CTL[0x3c / 4] = CTL[0x40 / 4] = CTL[0x44 / 4] = CTL[0x48 / 4] = 0;
    CTL[0x4c / 4] = ~0u;
    STALL[0] = STALL[2] = 0;
    volatile u32 *ti = TRACK;
    if (ti)
        ti[0x98 / 4] = 0;
    crumb(2);
    fw_longname(FI32(0x34), FI32(0x38) - 1, fs_mode(FI16(0xf2)), LONGNAME);
    crumb(3);
    tag_parse();
    crumb(4);
    fw_msg_clear(0x12d);
    gl_track_started_ui();
    arm_tried = last_why = 0;
    gl_commit_n++;
    gl_log(EV_COMMIT, 0, FI16(2), TRACK ? TRACK[0] : 0);
    if (GL_STEP_DIAG)
        gl_flush_req = 1;               /* else written at the next arm: no dropout right after the boundary */
}

/* service pass, before stock work */
void gl_chain_step_service(void);

void gl_chain_service(void)
{
    gl_chain_timeout();
    gl_chain_step_service();
    if (gl_close_pending_h >= 0) {
        fw_close(gl_close_pending_h);
        gl_close_pending_h = -1;
    }
    if (gl_commit_pending && !gl_stash_pending()) {
        if (GL_STEP_DIAG && gl_log_dirty())
            gl_log_flush_n(400);        /* diagnostics: the chain steps, before commit runs */
        commit();
    }
    volatile u32 *track = TRACK;
    if (!track)
        return;
    if (gl_armed && gl_chain_state == 0) {
        if (track[0x1c / 4] != snap_mode || FI16(2) != snap_entry || AUDIO_H != snap_h ||
            PLAY_STATE != 0 || FI16(0xc) == 1 || !gl_enabled() || *(volatile u32 *)&AB_STATE)
            disarm(1);
    } else if (!gl_armed && !arm_tried && !gl_commit_pending && gl_chain_state == 0) {
        u32 why = arm_reason(track);
        if (!why) {
            arm(track);
        } else if (why != 4 && why != last_why && track[0] > track[1] &&
                   track[0] - track[1] <= 10000) {
            last_why = why;             /* in the arm window but refused: say why, once */
            gl_log(EV_ARM, 0x20 + why, FI16(2), track[0x1c / 4] << 16 | FI16(0xf2));
        }
    }
}

/* command thunk (thread), before the stock dispatcher runs the command */
void gl_chain_cmd(u32 cmd)
{
    switch (cmd) {
    case 0xef: case 0xf0: case 0xf1: case 0xf9: case 0xfa: case 0xfb: case 0xfc: case 0xfd:
    case 0xfe: case 0x110:
        if (gl_chain_state)
            gl_chain_abort_cmd();       /* stock then runs the command against the old track */
        if (gl_commit_pending)
            commit();                   /* breakpoint saving etc. must see the new entry */
        gl_stash_clear();
        disarm(2);
        break;
    case 0xed:
        disarm(3);                      /* pause; re-armed after resume */
        break;
    }
}

/* AudioStart (stock track start): forget everything chain related */
void gl_chain_track_start(void)
{
    if (gl_commit_pending) {
        int old = gl_chain_old_h();
        gl_commit_pending = 0;
        if (old >= 0 && old != (int)AUDIO_H)
            fw_close(old);
    }
    gl_stash_clear();
    disarm(4);
    arm_tried = last_why = 0;
}

int gl_chain_busy(void)
{
    return gl_armed || gl_chain_state || gl_commit_pending || gl_stash_pending();
}
