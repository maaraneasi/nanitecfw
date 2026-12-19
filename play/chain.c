/*
 * Phase 2: FLAC file-to-file chain (docs/GAPLESS_PLAN.md section 2.3).
 *
 * Thread context (service pass): arm = open the next playlist entry's file
 * ahead of time; commit = switch the file info / titles once the old file's
 * audio has been handed to the decode handler.
 * IRQ context (mailbox ISRs): at B's EOF reply, stash the final decoded block
 * (B reports EOF instead of publishing it), then walk B from the old file to
 * the new one without rebooting it: close -> 0x74 -> 0x65 -> open -> decode.
 * Each step sends one mailbox command; the next runs when B's reply arrives.
 * Decode handler (PendSV): gl_getpcm hands out the stash before the glue's
 * chunks of the new file, so the audio stays sample-continuous.
 */
#include "fw.h"
#include "gl.h"

#define mb_cmd       FW(0x03071bac, void, u32 cmd, u32 z, u32 ch)
#define mb_data      FW(0x03071b80, void, u32 data, u32 z, u32 ch)
#define pend_decode  FW(0x0306ae1e, void, void)
#define fw_close     FW(0x0305c388, int, int h)
#define PCM_BUF      0x0302309c                         /* two 0x9000-byte A buffers */
#define PCM_TOGGLE   (*(volatile u8 *)0x0303509c)
#define FD           ((volatile u8 *)0x03039c30)        /* file info for B (mailbox 0x65) */

enum { C_IDLE, C_EOFWAIT, C_CLOSING, C_DEINIT, C_FILEINFO, C_OPENING };
enum { F_OPEN = 1, F_FORMAT, F_TIMEOUT, F_CMD, F_EOFSTASH, F_STALE };

volatile u32 gl_chain_state;
volatile u32 gl_armed;
volatile int gl_next_h = -1;
volatile u32 gl_next_size;
volatile u32 gl_commit_pending;
volatile int gl_close_pending_h = -1;
static volatile int old_h = -1;
static volatile u32 chain_t0;
static u32 save_rate, save_bits, save_ch;
u32 gl_chain_n, gl_fail_n;

/* final block of the old file, packed as B delivers it */
static volatile u32 stash_bytes, stash_pos, stash_bits;

int gl_stash_pending(void)
{
    return stash_pos < stash_bytes;
}

void gl_stash_clear(void)
{
    stash_bytes = stash_pos = 0;
}

/* glue cmd 0xA contract (mod54 case 10): copy at most 0x1200 frames into the
 * next A buffer, return its address and frame count, flip the toggle */
int gl_stash_take(u32 *ptr, u32 *len)
{
    u32 n = stash_bytes - stash_pos, max = 0x1200 * stash_bits / 4;
    if (n > max)
        n = max;
    u32 tog = PCM_TOGGLE & 1, dst = PCM_BUF + tog * 0x9000;
    gl_copy((volatile u8 *)dst, (volatile u8 *)(GL_STASH + stash_pos), n);
    *ptr = dst;
    *len = n * 4 / stash_bits;
    PCM_TOGGLE = tog ^ 1;
    stash_pos += n;
    gl_log(EV_STASH, 1, n, stash_bytes - stash_pos);
    return 1;
}

/* ---- trigger: B's reply 6 (EOF), IRQ context ------------------------------------- */

/* stash the final block if it is complete and fits; 0 = not possible */
static int stash_final(void)
{
    u32 idx = B_OUTIDX, frames = B_FRAMES, bits = CINFO[3];
    extern u32 gl_cur_total;
    u32 decoded = B_INFO[10], total = gl_cur_total;
    if (B_INFO[11] || B_INFO[7] || idx > 1 || !frames || frames > 0x2000 || !bits)
        return 0;
    u32 first = decoded - frames;               /* sample index of the block's first frame */
    if (decoded < frames || total < first || total > decoded)
        return 0;
    u32 valid = total - first;                  /* B may pad the last block: cut at the stream total */
    u32 src = B_OUTTAB[idx] + B_OUTOFF, bytes = valid * bits / 4;
    if (src < B_OUT_LO || src + frames * bits / 4 > B_OUT_HI || bytes > GL_STASH_MAX)
        return 0;
    gl_copy((volatile u8 *)GL_STASH, (volatile u8 *)src, bytes);
    stash_bits = bits;
    stash_pos = 0;
    stash_bytes = bytes;
    gl_log(EV_STASH, 0, frames - valid, valid);
    return 1;
}

#if GL_STEP_DIAG || GL_DEFER
/* Each chain command is sent from the next service pass (thread), not from the
 * IRQ / decode handler that saw B's previous reply: 7.1.4 / 7.1.5 (sent from
 * the IRQs) froze in folder lists, 7.1.6 (deferred) did not. Step mode also
 * writes the log before each send, so a freeze leaves "about to send X" on
 * the card (the gap is then long). */
static volatile u32 step_cmd, step_data, step_ch, step_pending;

static void send(u32 cmd, u32 data, u32 ch)
{
    step_cmd = cmd;
    step_data = data;
    step_ch = ch;
    step_pending = 1;
}

void gl_chain_step_service(void)
{
    if (!step_pending)
        return;
    gl_log(EV_CHAIN, 0x10 + gl_chain_state, step_cmd, step_ch << 16 | (step_data & 0xffff));
#if GL_STEP_DIAG
    gl_log_flush_small();
#endif
    u32 pm = gl_irq_off();
    if (step_pending) {
        step_pending = 0;
        mb_cmd(step_cmd, 0, step_ch);
        mb_data(step_data, 0, step_ch);
    }
    gl_irq_restore(pm);
}
#define CHAIN_TIMEOUT_US (GL_STEP_DIAG ? 5000000 : 1000000)
#else
static void send(u32 cmd, u32 data, u32 ch)
{
    mb_cmd(cmd, 0, ch);
    mb_data(data, 0, ch);
}

void gl_chain_step_service(void)
{
}
#define CHAIN_TIMEOUT_US 300000
#endif

/* IRQ: reply 6 while armed. 1 = swallow. B is idle from here until we send it
 * something, so its RAM (the final block) stays valid. The decode handler may
 * be preempted in the middle of copying the previous block, so the chain is
 * started from the next get-PCM call, once every slice has been handed out. */
int gl_chain_eof(void)
{
    if (!gl_armed || gl_chain_state != C_IDLE || PLAY_STATE != 0 || DEC_STATE != 0 ||
        CODEC_TYPE != 6 || B_CTX[0x54 / 4] != 0)
        return 0;
    gl_chain_state = C_EOFWAIT;
    chain_t0 = gl_now_us();
    if (STARVED == 1)                           /* as stock case 6: wake the decode handler */
        pend_decode();
    STARVED = 0;
    gl_log(EV_CHAIN, C_EOFWAIT, 0, 0);
    return 1;
}

static void stock_eof(void)
{
    CINFO[9] = 1;                               /* what the swallowed reply 6 would have set */
    CINFO[11] = 1;
    if (STARVED == 1)
        pend_decode();
}

/* decode handler (get-PCM): 1 = the chain owns this call (stash delivered) */
int gl_chain_getpcm(u32 *ptr, u32 *len)
{
    if (gl_chain_state != C_EOFWAIT || FLAC_SLICE[1] < FLAC_SLICE[2])
        return 0;                               /* glue still has slices of the last block */
    u32 pm = gl_irq_off();
    if (gl_chain_state != C_EOFWAIT) {
        gl_irq_restore(pm);
        return 0;
    }
    if (!stash_final()) {
        gl_chain_state = C_IDLE;
        gl_irq_restore(pm);
        gl_close_pending_h = gl_next_h;
        gl_next_h = -1;
        gl_armed = 0;
        gl_fail_n++;
        gl_log(EV_FAIL, 5, C_EOFWAIT, 0);
        stock_eof();
        return 0;                               /* the glue now returns 0: stock end of track */
    }
    save_rate = CINFO[4];
    save_bits = CINFO[3];
    save_ch = CINFO[5];
    CTL[0x74 / 4] = 0;                          /* close-done flag */
    FLAC_SLICE[1] = FLAC_SLICE[2] = 0;           /* as glue cmd 0xF */
    send(0xd, 0, 1);                            /* codec close */
    gl_chain_state = C_CLOSING;
    gl_irq_restore(pm);
    gl_log(EV_CHAIN, C_CLOSING, 0, gl_now_us() - chain_t0);
    return gl_stash_take(ptr, len);
}

/* mailbox registers and B's command state, for a step B never answered.
 * Only registers stock A code reads itself (mod00 0x03071a12..0x03071aca):
 * the enables and the B->A command / data words. 7.1.3 also read the status
 * words and the A->B command / data words (never read on A) and the player
 * froze at that track end. B RAM words: same page as B_OUTIDX. */
#define MBOX(o)      (*(volatile u32 *)(0x40110000 + (o)))
static void mbox_dump(void)
{
    gl_log(EV_MBOX, 1, MBOX(0x00), MBOX(0x28));                 /* A2B / B2A enable */
    gl_log(EV_MBOX, 3, MBOX(0x40), MBOX(0x44));                 /* B2A ch2 cmd / data */
    gl_log(EV_MBOX, 5, MBOX(0x38), MBOX(0x3c));                 /* B2A ch1 cmd / data */
    gl_log(EV_MBOX, 6, *(volatile u8 *)0x01022290 | *(volatile u8 *)0x0102222c << 8,
           *(volatile u32 *)0x0102221c);                        /* B: file request, flag; codec cmd */
}

/* IRQ or thread (interrupts off): give up, let stock end the track */
static void chain_fail(u32 why)
{
    u32 st = gl_chain_state;
    if (st == C_IDLE)
        return;
    if (why == F_TIMEOUT)
        mbox_dump();
    if (st >= C_FILEINFO)
        AUDIO_H = old_h;                        /* stock closes the old file at track end */
    gl_close_pending_h = gl_next_h;
    gl_next_h = -1;
    gl_armed = 0;
    gl_chain_state = C_IDLE;
#if GL_STEP_DIAG || GL_DEFER
    step_pending = 0;
#endif
    gl_fail_n++;
    stock_eof();
    gl_log(EV_FAIL, why, st, gl_now_us() - chain_t0);
}

void gl_chain_timeout(void)
{
    u32 pm = gl_irq_off();
    /* a working chain takes ~50 ms (stock open ~40 ms); a failure costs this
       plus stock's own restart, so keep it short */
    if (gl_chain_state != C_IDLE && gl_now_us() - chain_t0 > CHAIN_TIMEOUT_US)
        chain_fail(F_TIMEOUT);
    gl_irq_restore(pm);
}

void gl_chain_abort_cmd(void)
{
    u32 pm = gl_irq_off();
    chain_fail(F_CMD);
    gl_irq_restore(pm);
}

/* ---- chain steps, in the ISR that sees B's reply ---------------------------------- */

void gl_fd_fill(int h, u32 size);              /* arm.c: fd struct exactly as AudioStart */
int gl_track_info_fill(void);                  /* arm.c: track info like 0x030819b2 */

/* channel 1 (codec). 1 = swallow */
int gl_chain_ev1(u32 cmd, u32 data)
{
    switch (gl_chain_state) {
    case C_CLOSING:
        if (cmd != 0xe)
            return 0;
        /* No 0x74 "deinit": in the FLAC B image (mod78 0x01001876) it only
         * replies 0x75. 7.1.2 sent 0x65 from the channel-2 IRQ that saw that
         * 0x75 and B's 0x66 never arrived; send it from here (channel 1). */
        old_h = AUDIO_H;
        AUDIO_H = gl_next_h;
        gl_fd_fill(gl_next_h, gl_next_size);
        CTL[0x7c / 4] = 0;
        send(0x65, (u32)FD, 2);                 /* B: new file handle / size */
        gl_chain_state = C_FILEINFO;
        gl_log(EV_CHAIN, C_FILEINFO, 0, gl_now_us() - chain_t0);
        return 0;                               /* stock only sets the close-done flag */
    case C_OPENING:
        if (cmd == 2) {
            chain_fail(F_OPEN);
            return 1;
        }
        if (cmd != 3)
            return 0;
        {
            volatile u32 *info = (volatile u32 *)data;
            for (u32 i = 0; i < 12; i++)
                if (i != 9)
                    CINFO[i] = info[i];
        }
        CINFO[9] = 0;                           /* no "chunk 0": AudioStart alone handles it */
        CINFO[11] = 0;
        CTL[0x78 / 4] = 0;                      /* as stock case 3 */
        if (CINFO[4] != save_rate || CINFO[3] != save_bits || CINFO[5] != save_ch) {
            chain_fail(F_FORMAT);
            return 1;
        }
        {
            /* B parsed the new file, not the old one's leftovers: its length
               must match the STREAMINFO read at arm (B reports ~5 ms less) */
            extern u32 gl_next_ms;
            u32 ms = CINFO[1], want = gl_next_ms;
            if ((ms > want ? ms - want : want - ms) > 100) {
                gl_log(EV_FAIL, F_STALE, ms, want);
                chain_fail(F_STALE);
                return 1;
            }
        }
        if (!gl_track_info_fill()) {
            chain_fail(F_FORMAT);
            return 1;
        }
        CINFO[10] = 1;                          /* decode pending */
        send(4, 0, 1);                          /* first block of the new file */
        gl_armed = 0;
        gl_commit_pending = 1;
        gl_chain_state = C_IDLE;
        gl_chain_n++;
        gl_log(EV_CHAIN, 9, 0, gl_now_us() - chain_t0);
        return 1;
    }
    return 0;
}

/* channel 2 (file services); never swallows (stock only acks) */
void gl_chain_ev2(u32 cmd, u32 data)
{
    (void)data;
    if (gl_chain_state == C_FILEINFO && cmd == 0x66) {
        CTL[0x68 / 4] = 0;                      /* open-done */
        CTL[0x78 / 4] = 0;                      /* open-error */
        send(1, 0, 1);                          /* codec open */
        gl_chain_state = C_OPENING;
        gl_log(EV_CHAIN, C_OPENING, 0, gl_now_us() - chain_t0);
    }
}

int gl_chain_old_h(void)
{
    return old_h;
}
