/*
 * Minimal mode (make MINIMAL=1), hooks in minimal/artist_*.S:
 *  - a library song plays on in Artists order (artist, album, disc, track,
 *    file name): the playlist is moved to that list at the same song;
 *  - double press on the button acting as left / right: previous / next artist;
 *  - the song being played is saved on every change and resumed at boot;
 *  - play/pause: double press steps through the play modes.
 * Always built into module 35; unused without the hooks.
 *
 * Untouched: folder browsing, and songs not found in the Artists list (not
 * refreshed yet).
 */
#include "fw.h"

#define PL16(o)      (*(volatile u16 *)(0x0300c834 + (o)))
#define PL32(o)      (*(volatile u32 *)(0x0300c834 + (o)))
#define PL_COUNT     PL16(0)
#define PL_INDEX     PL16(2)                 /* 1-based */
#define PL_SHUFFLE   PL16(12)
#define PL_TYPE      PL16(242)
#define PL_LEVEL     PL16(244)
#define PL_OFFSET    PL16(272 + 2 * PL_LEVEL) /* start of the group in the list */
#define PL_RECORDS   PL32(248)               /* sector of the song records */
#define PL_LIST      PL32(252)               /* sector of the u16 record list */
#define SONG_COUNT   (*(volatile u16 *)0x0300c1be)
#define CHUNK        64                      /* list entries per read */
#define NAME_CHARS   64

#define music_cmd    FW(0x0308178c, void, int cmd, int arg)
#define CMD_MOVE     0x110                   /* move arg tracks */

#define flag_take    FW(0x03050494, int, u32 id)    /* test and clear a UI flag */
#define msg_post     FW(0x0306b9a0, void, u32 id)
#define SETTINGS     ((volatile u8 *)0x0300c190)    /* +0x6d play mode, +0x6f shuffle */

static union {
    u16 names[2][NAME_CHARS];
    u32 sector[128];                         /* SEC_RESUME: magic, record, hash */
} buf;
#define names buf.names
#define RESUME_MAGIC 0x454d5352
static u32 saved_index, saved_list;          /* playlist position already saved */
static u32 miss_list, miss_index;            /* last song not found */

static void db_read(u32 sector, u32 off, u32 len, void *buf)
{
    fw_read(DEV_DB, sector * 512 + off, len, buf);
}

static u32 entry(u32 sector, u32 pos)
{
    u16 r;
    db_read(sector, pos * 2, 2, &r);
    return r;
}

/* position of record rec in the Artists list, or -1 */
static int find(u32 rec)
{
    u32 songs = SONG_COUNT;
    u16 chunk[CHUNK];
    for (u32 i = 0; i < songs; i++) {
        if (i % CHUNK == 0)
            db_read(DB_BASE + SEC_ARTIST_SONGS, i * 2,
                    (songs - i < CHUNK ? songs - i : CHUNK) * 2, chunk);
        if (chunk[i % CHUNK] == rec)
            return i;
    }
    return -1;
}

/* 1: the playlist is (now) the whole Artists list, at the current song */
static int adopt(void)
{
    u32 type = PL_TYPE, base = DB_BASE, songs = SONG_COUNT, index = PL_INDEX;
    u32 list = base + SEC_ARTIST_SONGS, old = PL_LIST;

    if (type == 8 || type == 9 || type == 10 || type == 99)
        return 0;                            /* not a library list */
    if (PL_RECORDS != base || !index || index > PL_COUNT || !songs)
        return 0;
    if (old == list && PL_COUNT == songs && !PL_OFFSET)
        return 1;
    if (old == miss_list && index == miss_index)
        return 0;

    int i = find(entry(old, PL_OFFSET + index - 1));
    if (i < 0) {
        miss_list = old;
        miss_index = index;
        return 0;
    }
    PL_OFFSET = 0;
    PL_LIST = list;
    PL_COUNT = songs;
    PL_INDEX = i + 1;
    return 1;
}

static u32 fold(u32 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* does the song at list position pos have the artist in names[0]? */
static int same_artist(u32 pos)
{
    u32 rec = entry(PL_LIST, pos);
    db_read(DB_BASE, rec * 0x800 + REC_TRACK_ARTIST, sizeof names[1], names[1]);
    fw_wdt();                                /* long artists mean many reads */
    for (u32 i = 0; i < NAME_CHARS; i++) {
        if (fold(names[0][i]) != fold(names[1][i]))
            return 0;
        if (!names[0][i])
            break;
    }
    return 1;
}

/* the state changes of the stock next / previous path (mod27), for any step */
static void move(int step)
{
    *(volatile u16 *)0x030394ec = 0;
    *(volatile u32 *)0x030394f0 = 1;
    *(volatile u32 *)0x0300e6d0 = 0;
    *(volatile int *)0x03022fac = step;
    music_cmd(CMD_MOVE, step);
}

/* play list entry pos (0-based), also when shuffle is on */
static void play_entry(u32 pos)
{
    u32 shuffle = PL_SHUFFLE;
    PL_SHUFFLE = 0;
    PL_INDEX = pos;                          /* one before it, then step */
    move(1);
    PL_SHUFFLE = shuffle;
}

static void artist_jump(int dir)
{
    if (!adopt()) {
        move(dir);                           /* plain previous / next track */
        return;
    }
    u32 n = PL_COUNT, here = PL_INDEX - 1, pos = here;
    db_read(DB_BASE, entry(PL_LIST, here) * 0x800 + REC_TRACK_ARTIST, sizeof names[0], names[0]);

    do {
        pos = (pos + n + dir) % n;
        if (pos == here)
            return;                          /* only one artist */
    } while (same_artist(pos));

    if (dir < 0) {                           /* last song of that artist: find the first */
        for (u32 i = 0; i < NAME_CHARS; i++)
            names[0][i] = names[1][i];
        while (pos && same_artist(pos - 1))
            pos--;
    }
    play_entry(pos);
}

/* ---- resume -------------------------------------------------------------- */

/* what identifies a song across library refreshes: file name, artist, album,
 * disc and track */
static u32 song_hash(u32 rec)
{
    static const u16 field[4][2] = {
        { 0x300, 64 }, { REC_TRACK_ARTIST, 64 }, { 0x600, 64 }, { 0x14, 8 }
    };
    u32 h = 0x811c9dc5;
    u16 text[64];
    for (u32 f = 0; f < 4; f++) {
        db_read(DB_BASE, rec * 0x800 + field[f][0], field[f][1] * 2, text);
        for (u32 i = 0; i < field[f][1] && text[i]; i++)
            h = (h ^ text[i]) * 0x01000193;
        h = (h ^ 0xffff) * 0x01000193;       /* field separator */
    }
    fw_wdt();
    return h;
}

/* list position of the saved song, or 0 (the first song) */
static u32 resume_position(void)
{
    u32 songs = SONG_COUNT;
    db_read(DB_BASE + SEC_RESUME, 0, sizeof buf.sector, buf.sector);
    u32 magic = buf.sector[0], rec = buf.sector[1], hash = buf.sector[2];
    if (magic != RESUME_MAGIC)
        return 0;
    if (rec < songs && song_hash(rec) == hash) {
        int i = find(rec);
        if (i >= 0)
            return i;
    }
    for (u32 i = 0; i < songs; i++)          /* renumbered by a refresh */
        if (song_hash(entry(DB_BASE + SEC_ARTIST_SONGS, i)) == hash)
            return i;
    return 0;                                /* the song is gone */
}

/* one sector write per song change */
static void save(void)
{
    if (PL_INDEX == saved_index && PL_LIST == saved_list)
        return;
    saved_index = PL_INDEX;
    saved_list = PL_LIST;
    u32 rec = entry(PL_LIST, PL_INDEX - 1), hash = song_hash(rec);
    for (u32 i = 0; i < 128; i++)
        buf.sector[i] = 0;
    buf.sector[0] = RESUME_MAGIC;
    buf.sector[1] = rec;
    buf.sector[2] = hash;
    fw_lock();
    fw_write(DEV_DB, DB_BASE + SEC_RESUME, 1, buf.sector);
    fw_unlock();
}

/* ---- called from play/art_entry.S --------------------------------------- */

/* marks of the boot hook (minimal/boot_player.patch): it has run / playback
 * still has to be moved to the song to resume */
#define BOOTED       (*(volatile u32 *)0x030963fc)
#define GOTO_SONG    (*(volatile u32 *)0x030963f8)
#define BOOT_MAGIC   0x59414c50

void gl_art_jump(int dir) { artist_jump(dir); }

#define MODE_SHUFFLE 3
#define UI_MODE_ICON 67                      /* Now Playing redraws the icon */

/*
 * Sequential -> repeat all -> repeat one -> shuffle -> sequential. The stock
 * settings: +0x6d & 3 is 0 repeat all, 1 repeat one, 2 sequential, 3 with
 * shuffle (+0x6f); bit 2 is folder jumping. Same messages as the stock menu.
 */
static void set_mode(u32 mode)
{
    SETTINGS[0x6f] = mode == MODE_SHUFFLE;
    SETTINGS[0x6d] = (SETTINGS[0x6d] & 4) | mode;
    msg_post(0x113);
    msg_post(0x114);
    msg_post(UI_MODE_ICON);
}

static void cycle_mode(void)
{
    static const u8 next[4] = { 1, MODE_SHUFFLE, 0, 2 };
    set_mode(next[SETTINGS[0x6f] ? MODE_SHUFFLE : SETTINGS[0x6d] & 3]);
}

/* set by the boot hook when it switched shuffle off */
#define BOOT_SHUFFLE (*(volatile u32 *)0x030963f4)

void gl_art_adopt(void)
{
    static u32 resumed;                      /* 1-based index of the resumed song */
    if (!adopt())
        return;
    if (GOTO_SONG == BOOT_MAGIC) {
        GOTO_SONG = 0;
        u32 pos = resume_position();
        resumed = pos + 1;
        if (PL_INDEX != pos + 1)
            play_entry(pos);
    } else if (BOOTED == BOOT_MAGIC) {       /* never before the resume */
        if (BOOT_SHUFFLE == BOOT_MAGIC && PL_INDEX == resumed) {
            BOOT_SHUFFLE = 0;
            set_mode(MODE_SHUFFLE);          /* shuffles from this song */
        }
        save();
    }
}

#define flag_test    FW(0x03050460, int, u32 id)      /* leaves the flag set */
#define get_key      FW(0x03063322, u32, void)
#define draw_image   FW(0x030697a8, void, int id)         /* at the image's own position */
#define IMG_BLANK    71                              /* 128x32, all background */

/* Now Playing's key read. get_key() draws the padlock animation (flags 3, 4)
 * over whatever is on screen: blank it before the first frame, with the image
 * the stock lock sequence starts with. */
u32 gl_art_key(void)
{
    static u32 animating;
    u32 now = flag_test(3) || flag_test(4);
    if (now && !animating)
        draw_image(IMG_BLANK);
    animating = now;
    return get_key();
}

/* Now Playing's test for flag 9 (play/pause double press), which opens a menu:
 * step the play mode instead and report the flag as not set */
int gl_art_msg9(u32 id)
{
    if (flag_take(id))
        cycle_mode();
    return 0;
}
