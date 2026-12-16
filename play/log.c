/*
 * Diagnostics: binary event ring at GL_LOG, written as CFWGAP.TXT to the root
 * of the storage while playback is paused (see gl_service_pre).
 */
#include "fw.h"
#include "gl.h"

struct ev { u32 t; u8 id, a; u16 b; u32 c; };
struct ring {
    u32 magic, head, count, flushed;
    u32 canary;                 /* 1: the canary range holds the pattern */
    struct ev e[(GL_LOG_SIZE - 20) / sizeof(struct ev)];
};
#define RING ((struct ring *)GL_LOG)
#define NEV  (sizeof RING->e / sizeof RING->e[0])

#define SYST_RVR (*(volatile u32 *)0xe000e014)
#define SYST_CVR (*(volatile u32 *)0xe000e018)

u32 gl_now_us(void)
{
    u32 t, c;
    do {
        t = TICKS;
        c = SYST_CVR;
    } while (t != TICKS);
    u32 rvr = SYST_RVR;
    return t * 10000 + (rvr - c) / ((rvr + 1) / 10000 ? (rvr + 1) / 10000 : 1);
}

u32 gl_irq_off(void)
{
    u32 primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask) : : "memory");
    return primask;
}

void gl_irq_restore(u32 primask)
{
    __asm volatile("msr primask, %0" : : "r"(primask) : "memory");
}

void gl_log_reset_if_bad(void)
{
    if (RING->magic != GL_MAGIC || RING->head >= NEV || RING->count > NEV) {
        RING->magic = GL_MAGIC;
        RING->head = RING->count = RING->flushed = RING->canary = 0;
    }
}

void gl_log(u32 id, u32 a, u32 b, u32 c)
{
    u32 pm = gl_irq_off();
    struct ev *e = &RING->e[RING->head];
    e->t = gl_now_us();
    e->id = id;
    e->a = a;
    e->b = b;
    e->c = c;
    RING->head = RING->head + 1 == NEV ? 0 : RING->head + 1;
    if (RING->count < NEV)
        RING->count++;
    RING->flushed = 0;
    gl_irq_restore(pm);
}

/* ---- canary over an unused range: proves nothing else writes there ----------- */
#define CANARY 0x5ca1ab1eu

void gl_canary_fill(void)
{
    for (volatile u32 *p = (u32 *)GL_CANARY; p < (u32 *)GL_CANARY_END; p++)
        *p = CANARY ^ (u32)p;
    RING->canary = 1;
}

/* number of changed words (~0 if the pattern was never written); *first = first changed */
u32 gl_canary_check(u32 *first)
{
    u32 bad = 0;
    *first = 0;
    if (!RING->canary)
        return ~0u;
    for (volatile u32 *p = (u32 *)GL_CANARY; p < (u32 *)GL_CANARY_END; p++)
        if (*p != (CANARY ^ (u32)p)) {
            if (!bad++)
                *first = (u32)p;
        }
    return bad;
}

/* ---- text output ------------------------------------------------------------- */
static char *txt;
static u32 txt_len, txt_room;

static void out(const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    u32 room = txt_room - txt_len;
    if (room > 1) {
        int n = fw_vsnprintf(txt + txt_len, room, fmt, ap);
        if (n > 0)
            txt_len += (u32)n < room - 1 ? (u32)n : room - 1;
    }
    __builtin_va_end(ap);
}

static const char *const names[] = {
    "?", "init", "cmd", "mb1", "mb2", "pcm", "wrap", "started", "eof", "eof2", "eof3",
    "stat", "under", "f3", "flush", "cue", "arm", "chain", "fail", "commit", "stash", "disarm",
    "mbox",
};

extern u32 gl_svc_n, gl_svc_min, gl_svc_max, gl_svc_sum;
extern const char *gl_wrap_tag(u32 i);

/* max = 0: everything, text may use all of GL_TEXT (playback paused, chain idle).
 * max != 0: only the newest max events, text kept inside the stash area so the
 * armed shadow file info / CUE peek / tag backup survive (flush during playback). */
static void flush(u32 max, char *buf, u32 room)
{
    u32 first, bad = gl_canary_check(&first);
    txt = buf;
    txt_len = 0;
    txt_room = room;
    out("cfw %s gapless diagnostics; canary %d bad words (first %x); service pass n %u "
        "min %u avg %u max %u us; events %u\r\n", GL_VERSION, bad, first, gl_svc_n, gl_svc_min,
        gl_svc_n ? gl_svc_sum / gl_svc_n : 0, gl_svc_max, RING->count);
    out("time_ms     event a b c\r\n");
    u32 n = RING->count;
    if (max && n > max)
        n = max;
    u32 i = RING->head + NEV - n;
    for (u32 k = 0; k < n; k++, i++) {
        struct ev *e = &RING->e[i % NEV];
        const char *nm = e->id < sizeof names / sizeof names[0] ? names[e->id] : "?";
        out("%7u.%03u %-7s %u %x %x", e->t / 1000, e->t % 1000, nm, e->a, e->b, e->c);
        if (e->id == EV_WRAP)
            out(" %s", gl_wrap_tag(e->b));
        out("\r\n");
    }
    const char *name = FS_TYPE == 3 ? "CFWGAP.TXT" : "CFWGAP  TXT";
    fw_file_delete("\\", name);
    int h = fw_file_create("\\", name);
    if (h >= 0) {
        for (u32 o = 0; o < txt_len; o += 0x1000) {
            fw_wdt();
            fw_file_write(txt + o, o, txt_len - o < 0x1000 ? txt_len - o : 0x1000, h);
        }
        fw_file_close(h);
    }
    gl_canary_fill();
    gl_log(EV_FLUSH, h >= 0, 0, txt_len);
    RING->flushed = 1;
}

void gl_log_flush_n(u32 max)
{
    flush(max, (char *)GL_TEXT, max ? GL_STASH_MAX : GL_TEXT_END - GL_TEXT);
}

/* newest ~100 events, text in the canary range: usable while the stash and the
 * shadow file info are live (diagnostic step mode, in the middle of a chain) */
void gl_log_flush_small(void)
{
    flush(100, (char *)GL_CANARY, GL_CANARY_END - GL_CANARY);
}

void gl_log_flush(void)
{
    gl_log_flush_n(0);
}

u32 gl_log_dirty(void)
{
    return RING->count && !RING->flushed;
}

void gl_copy(volatile void *dst, const volatile void *src, u32 n)
{
    volatile u8 *d = dst;
    const volatile u8 *s = src;
    if ((((u32)d | (u32)s | n) & 3) == 0)
        for (u32 i = 0; i < n; i += 4)
            *(volatile u32 *)(d + i) = *(const volatile u32 *)(s + i);
    else
        for (u32 i = 0; i < n; i++)
            d[i] = s[i];
}

int gl_same(const volatile void *a, const volatile void *b, u32 n)
{
    const volatile u8 *p = a, *q = b;
    for (u32 i = 0; i < n; i++)
        if (p[i] != q[i])
            return 0;
    return 1;
}
