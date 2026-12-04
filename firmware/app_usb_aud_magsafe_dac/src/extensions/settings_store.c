// MagSafe hi-fi DAC, firmware 3.4: the settings store (tile 0). See settings_store.h.
//
// Image version 2 (firmware 3.2, 252 bytes): the header, an options word, the personal EQ, ten
// custom bands, the profiles and a CRC. Version 1 images (firmware 2.5-3.1, six bands) are read
// and rewritten as version 2 on the next save.
//
// Log-structured: every save writes the whole state (about 250 bytes) to the next 256-byte page
// of a ring over four 4 KB sectors of the flash data partition, with an increasing sequence
// number and a CRC. At power-up the valid page with the highest sequence number wins. A sector
// is erased just before the ring enters it, so the newest copy is never the one being erased,
// and a write cut short by power loss only costs that one page. 64 pages and 100k erase cycles
// per sector come to millions of saves.
//
// Firmware 3.4: the main image is full, so the newer settings (character, noise suppression,
// awareness, game sounds, the IR in use) and the games' best scores get a second, smaller image
// (64 bytes) in a ring of their own over sectors 5-6, kept exactly the same way.
#include <string.h>
#include "board.h"
#include "profile.h"
#include "settings_store.h"

#define STORE_MAGIC     (0x5344534Du)       /* "MSDS" */
#define STORE_VERSION   (2)
#define V1_BANDS        (6)
#define IMG_BYTES_V1    (36 + 6 * V1_BANDS + PROFILE_BYTES * STORE_PROFILES + 4)
#define OFS_OPTS        (36)
#define OFS_PERS        (40)                /* PERS_BYTES + 2 spare */
#define OFS_BANDS       (60)
#define IMG_BYTES       (OFS_BANDS + 6 * CUSTOM_BANDS + PROFILE_BYTES * STORE_PROFILES + 4)

static profile_t    s_prof[STORE_PROFILES];
static int          s_used[STORE_PROFILES];
static unsigned     s_cur = 0;
static unsigned     s_age = 1;
static custom_eq_t  s_ceq;
static unsigned     s_boot = 0, s_dose = 0, s_play = 0;
static unsigned     s_ui = 0;               /* display settings (display.h), bytes 32-35 */
static unsigned     s_opts = 0;             /* firmware 3.2 global options, bytes 36-39 (0 = defaults) */
static pers_eq_t    s_pers;                 /* bytes 40-57 */
static unsigned     s_seq = 0;
static unsigned     s_next = 0;             /* ring index of the next write */
static unsigned     s_ring = 0, s_pps = 16;
static int          s_ok = 0;               /* flash usable */
static int          s_dirty = 0, s_dose_dirty = 0;
static unsigned     s_quiet_ms = 0, s_dose_ms = 0;
static unsigned     s_writes = 0, s_errors = 0, s_busy = 0;
static uint8_t      s_buf[STORE_PAGE_BYTES];

#define EXT_MAGIC       (0x5845534Du)       /* "MSEX" */
#define EXT_VERSION     (1)
#define EXT_BYTES       (12 + 2 * SX_N + 4)
static int16_t      s_ext[SX_N];
static unsigned     s_ext_seq = 0, s_ext_next = 0, s_ext_ring = 0;
static int          s_ext_ok = 0, s_ext_dirty = 0;
static unsigned     s_ext_quiet_ms = 0;

/* ---------------------------------------------------------------- serialisation */
static uint32_t crc32(const uint8_t *p, unsigned n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned i = 0; i < n; i++)
    {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put16(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }
static uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
static uint32_t get16(const uint8_t *p) { return p[0] | (p[1] << 8); }

static void serialise(uint8_t *b)
{
    uint8_t *p;
    memset(b, 0xFF, STORE_PAGE_BYTES);
    put32(b + 0, STORE_MAGIC);
    put32(b + 4, s_seq);
    put16(b + 8, STORE_VERSION);
    put16(b + 10, IMG_BYTES);
    put32(b + 12, s_boot);
    put32(b + 16, s_play);
    put32(b + 20, s_dose);
    b[24] = (uint8_t) s_cur;
    b[25] = 0;
    for (unsigned i = 0; i < STORE_PROFILES; i++)
        if (s_used[i])
            b[25] |= (uint8_t)(1u << i);
    put16(b + 26, s_age);
    put16(b + 28, (uint16_t) s_ceq.preamp_ddb);
    b[30] = s_ceq.count;
    b[31] = 0;
    put32(b + 32, s_ui);                    /* zero in images from 2.5.0: display off, defaults */
    put32(b + OFS_OPTS, s_opts);
    pers_to_bytes(&s_pers, b + OFS_PERS);
    b[OFS_PERS + PERS_BYTES] = b[OFS_PERS + PERS_BYTES + 1] = 0;
    p = b + OFS_BANDS;
    for (unsigned i = 0; i < CUSTOM_BANDS; i++, p += 6)
    {
        const custom_band_t *c = &s_ceq.band[i];
        p[0] = c->type;
        p[1] = c->q20;
        put16(p + 2, c->freq);
        put16(p + 4, (uint16_t) c->gain_ddb);
    }
    for (unsigned i = 0; i < STORE_PROFILES; i++, p += PROFILE_BYTES)
    {
        if (s_used[i])
            profile_to_bytes(&s_prof[i], p);
        else
            memset(p, 0, PROFILE_BYTES);
    }
    put32(p, crc32(b, (unsigned)(p - b)));
}

/* 1 if b holds a valid image (state is then loaded from it) */
static int deserialise(const uint8_t *b, int load)
{
    const uint8_t *p;
    unsigned used, ver = get16(b + 8), size = get16(b + 10), nb;
    if (get32(b) != STORE_MAGIC)
        return 0;
    if (!((ver == STORE_VERSION && size == IMG_BYTES) || (ver == 1 && size == IMG_BYTES_V1)))
        return 0;
    if (get32(b + size - 4) != crc32(b, size - 4))
        return 0;
    if (!load)
        return 1;
    s_seq = get32(b + 4);
    s_boot = get32(b + 12);
    s_play = get32(b + 16);
    s_dose = get32(b + 20);
    s_cur = b[24] < STORE_PROFILES ? b[24] : 0;
    used = b[25];
    s_age = get16(b + 26);
    s_ceq.preamp_ddb = (int16_t) get16(b + 28);
    nb = (ver == 1) ? V1_BANDS : CUSTOM_BANDS;
    s_ceq.count = b[30] > nb ? nb : b[30];
    s_ui = get32(b + 32);
    if (ver == 1)
    {
        s_opts = 0;
        pers_default(&s_pers);
        p = b + 36;
    }
    else
    {
        s_opts = get32(b + OFS_OPTS);
        pers_from_bytes(&s_pers, b + OFS_PERS);
        p = b + OFS_BANDS;
    }
    memset(s_ceq.band, 0, sizeof s_ceq.band);
    for (unsigned i = 0; i < nb; i++, p += 6)
    {
        custom_band_t *c = &s_ceq.band[i];
        c->type = p[0];
        c->q20 = p[1];
        c->freq = (uint16_t) get16(p + 2);
        c->gain_ddb = (int16_t) get16(p + 4);
    }
    for (unsigned i = 0; i < STORE_PROFILES; i++, p += PROFILE_BYTES)
    {
        s_used[i] = ((used >> i) & 1) && profile_from_bytes(&s_prof[i], p);
        if (!s_used[i])
            profile_default(&s_prof[i]);
    }
    if (!s_used[0])
    {
        profile_default(&s_prof[0]);
        s_used[0] = 1;
    }
    s_prof[0].ohm = 0;
    if (!s_used[s_cur])
        s_cur = 0;
    return 1;
}

/* ---------------------------------------------------------------- the ring */
static unsigned data_page(unsigned ring_idx)
{
    return (STORE_FIRST_SECTOR + ring_idx / s_pps) * s_pps + ring_idx % s_pps;
}

static void defaults(void)
{
    for (unsigned i = 0; i < STORE_PROFILES; i++)
    {
        profile_default(&s_prof[i]);
        s_used[i] = 0;
    }
    s_used[0] = 1;
    s_cur = 0;
    s_age = 1;
    custom_eq_default(&s_ceq);
    pers_default(&s_pers);
    s_boot = s_dose = s_play = 0;
    s_seq = 0;
    s_ui = 0;
    s_opts = 0;
}

static void ext_defaults(void)
{
    memset(s_ext, 0, sizeof s_ext);
    s_ext[SX_CHAR] = CHAR_OFF;
    s_ext[SX_CHAR_DRIVE] = CHAR_DRIVE_DEFAULT;
    s_ext[SX_CHAR_NOISE] = CHAR_NOISE_DEFAULT;
    s_ext[SX_CHAR_WOW] = CHAR_WOW_DEFAULT;
    s_ext[SX_CONV] = -1;
    s_ext[SX_NS] = NS_DEFAULT;
    s_ext[SX_AWARE] = AWARE_DEFAULT;
    s_ext[SX_DUCK_DB] = DUCK_DB_DEFAULT;
    s_ext[SX_TALK_DB] = TALK_DB_DEFAULT;
    s_ext[SX_SIDETONE] = SIDETONE_DEFAULT;
    s_ext[SX_SFX_DB] = SFX_DB_DEFAULT;
    s_ext_seq = 0;
}

static unsigned ext_page(unsigned ring_idx)
{
    return (EXT_FIRST_SECTOR + ring_idx / s_pps) * s_pps + ring_idx % s_pps;
}

static void ext_serialise(uint8_t *b)
{
    memset(b, 0xFF, STORE_PAGE_BYTES);
    put32(b + 0, EXT_MAGIC);
    put32(b + 4, s_ext_seq);
    put16(b + 8, EXT_VERSION);
    put16(b + 10, SX_N);
    for (unsigned i = 0; i < SX_N; i++)
        put16(b + 12 + 2 * i, (uint16_t) s_ext[i]);
    put32(b + 12 + 2 * SX_N, crc32(b, 12 + 2 * SX_N));
}

static int ext_valid(const uint8_t *b)
{
    unsigned n = get16(b + 10);
    if (get32(b) != EXT_MAGIC || get16(b + 8) != EXT_VERSION || n == 0 || n > 100)
        return 0;
    return get32(b + 12 + 2 * n) == crc32(b, 12 + 2 * n);
}

/* the ext ring, with the flash already open */
static void ext_init(void)
{
    unsigned best = 0, found = 0;
    ext_defaults();
    s_ext_ok = 0;
    if (fp_num_sectors() < EXT_FIRST_SECTOR + EXT_SECTORS)
        return;
    s_ext_ring = s_pps * EXT_SECTORS;
    for (unsigned i = 0; i < s_ext_ring; i++)
    {
        if (fp_read_page(ext_page(i), s_buf) != 0 || !ext_valid(s_buf))
            continue;
        if (!found || (int)(get32(s_buf + 4) - best) > 0)
        {
            best = get32(s_buf + 4);
            s_ext_next = i;
            found = 1;
        }
    }
    if (found)
    {
        unsigned n;
        (void) fp_read_page(ext_page(s_ext_next), s_buf);
        n = get16(s_buf + 10);
        s_ext_seq = get32(s_buf + 4);
        for (unsigned i = 0; i < n && i < SX_N; i++)
            s_ext[i] = (int16_t) get16(s_buf + 12 + 2 * i);
        s_ext_next = (s_ext_next + 1) % s_ext_ring;
    }
    else
        s_ext_next = 0;
    s_ext_ok = 1;
}

static int write_ext(void)
{
    if (!s_ext_ok)
        return 0;
    if (fp_open() != 0)
    {
        s_busy++;
        return -1;
    }
    s_ext_seq++;
    ext_serialise(s_buf);
    for (int tries = 0; tries < 3; tries++)
    {
        unsigned idx = s_ext_next;
        uint8_t chk[STORE_PAGE_BYTES];
        s_ext_next = (s_ext_next + 1) % s_ext_ring;
        if (idx % s_pps == 0)
            (void) fp_erase_sector(EXT_FIRST_SECTOR + idx / s_pps);
        if (fp_write_page(ext_page(idx), s_buf) == 0 && fp_read_page(ext_page(idx), chk) == 0
            && memcmp(chk, s_buf, EXT_BYTES) == 0)
        {
            s_writes++;
            fp_close();
            return 1;
        }
        s_errors++;
    }
    fp_close();
    return 0;
}

void store_init(void)
{
    unsigned best = 0, found = 0;
    defaults();
    ext_defaults();
    s_ok = 0;
    s_ext_ok = 0;
    if (fp_open() != 0)
        return;
    if (fp_num_sectors() < STORE_FIRST_SECTOR + STORE_SECTORS)
    {
        fp_close();                             /* no data partition (see flash_port.c) */
        return;
    }
    s_pps = fp_pages_per_sector(STORE_FIRST_SECTOR);
    if (s_pps == 0 || s_pps > 64)
    {
        fp_close();
        return;
    }
    s_ring = s_pps * STORE_SECTORS;
    for (unsigned i = 0; i < s_ring; i++)
    {
        if (fp_read_page(data_page(i), s_buf) != 0)
            continue;
        if (deserialise(s_buf, 0))
        {
            unsigned seq = get32(s_buf + 4);
            if (!found || (int)(seq - best) > 0)
            {
                best = seq;
                s_next = i;
                found = 1;
            }
        }
    }
    if (found)
    {
        (void) fp_read_page(data_page(s_next), s_buf);
        (void) deserialise(s_buf, 1);
        if (get16(s_buf + 8) != STORE_VERSION)
            s_dirty = 1;                        /* an older image: rewrite it as version 2 */
        s_next = (s_next + 1) % s_ring;
    }
    else
        s_next = 0;
    ext_init();
    fp_close();
    s_ok = 1;
    s_boot++;
    s_dirty = 1;                                /* the boot count is written 5 s after power-up */
    s_quiet_ms = 0;
}

static int write_image(void)
{
    int tries;
    if (!s_ok)
        return 0;
    if (fp_open() != 0)
    {
        s_busy++;
        return -1;                              /* try again next tick */
    }
    s_seq++;
    serialise(s_buf);
    for (tries = 0; tries < 3; tries++)
    {
        unsigned idx = s_next;
        uint8_t chk[STORE_PAGE_BYTES];
        s_next = (s_next + 1) % s_ring;
        if (idx % s_pps == 0)
            (void) fp_erase_sector(STORE_FIRST_SECTOR + idx / s_pps);
        if (fp_write_page(data_page(idx), s_buf) == 0
            && fp_read_page(data_page(idx), chk) == 0
            && memcmp(chk, s_buf, IMG_BYTES) == 0)
        {
            s_writes++;
            fp_close();
            return 1;
        }
        s_errors++;                             /* bad or half-written page: use the next one */
    }
    fp_close();
    return 0;
}

int store_tick(unsigned ms)
{
    int r = 0;
    if (!s_ok)
        return 0;
    if (s_ext_dirty)
    {
        s_ext_quiet_ms += ms;
        if (s_ext_quiet_ms >= STORE_SAVE_DELAY_MS)
        {
            int e = write_ext();
            if (e >= 0)
                s_ext_dirty = 0;
            if (e > 0)
                return 1;                       /* one flash write per tick */
        }
    }
    if (s_dirty)
    {
        s_quiet_ms += ms;
        if (s_quiet_ms >= STORE_SAVE_DELAY_MS)
        {
            r = write_image();
            if (r >= 0)
            {
                s_dirty = s_dose_dirty = 0;
                s_dose_ms = 0;
            }
        }
    }
    else if (s_dose_dirty)
    {
        s_dose_ms += ms;
        if (s_dose_ms >= STORE_DOSE_DELAY_MS)
        {
            r = write_image();
            if (r >= 0)
            {
                s_dose_dirty = 0;
                s_dose_ms = 0;
            }
        }
    }
    return r > 0;
}

void store_save_now(void)
{
    if (s_dirty || s_dose_dirty)
    {
        s_quiet_ms = STORE_SAVE_DELAY_MS;
        s_dirty = 1;
    }
    if (s_ext_dirty)
        s_ext_quiet_ms = STORE_SAVE_DELAY_MS;
}

/* ---------------------------------------------------------------- firmware 3.4 */
int store_ext(unsigned sx)
{
    return (sx < SX_N) ? s_ext[sx] : 0;
}

void store_set_ext(unsigned sx, int v)
{
    if (sx >= SX_N || s_ext[sx] == (int16_t) v)
        return;
    s_ext[sx] = (int16_t) v;
    s_ext_dirty = 1;
    s_ext_quiet_ms = 0;
}

int store_ext_key(unsigned p)
{
    switch (p)
    {
        case P_CHAR:        return SX_CHAR;
        case P_CHAR_DRIVE:  return SX_CHAR_DRIVE;
        case P_CHAR_NOISE:  return SX_CHAR_NOISE;
        case P_CHAR_WOW:    return SX_CHAR_WOW;
        case P_CONV:        return SX_CONV;
        case P_NS:          return SX_NS;
        case P_AWARE:       return SX_AWARE;
        case P_DUCK_DB:     return SX_DUCK_DB;
        case P_TALK_DB:     return SX_TALK_DB;
        case P_SIDETONE:    return SX_SIDETONE;
        case P_SFX_DB:      return SX_SFX_DB;
        default:            return -1;
    }
}

static void mark(void)
{
    s_dirty = 1;
    s_quiet_ms = 0;
}

/* ---------------------------------------------------------------- profiles */
int store_boot_profile(unsigned w[PROFILE_WORDS])
{
    profile_pack(&s_prof[s_cur], w);
    return 1;
}

int store_profile_for(int ohm, unsigned w[PROFILE_WORDS])
{
    unsigned slot = 0, oldest = 1, i;
    int known = 1;

    if (ohm <= 0)
        slot = 0;                               /* measurement failed: the default profile */
    else
    {
        for (i = 1; i < STORE_PROFILES; i++)
            if (s_used[i] && profile_ohm_match(s_prof[i].ohm, (unsigned) ohm))
                break;
        if (i < STORE_PROFILES)
            slot = i;
        else
        {
            /* a new pair: a free slot, or the one used longest ago; it starts from the default */
            for (i = 1; i < STORE_PROFILES; i++)
            {
                if (!s_used[i]) { oldest = i; break; }
                if ((s_prof[i].age & 0xFFFF) < (s_prof[oldest].age & 0xFFFF)) oldest = i;
            }
            slot = oldest;
            s_prof[slot] = s_prof[0];
            s_prof[slot].ohm = (unsigned) ohm;
            s_used[slot] = 1;
            known = 0;
        }
    }
    s_cur = slot;
    s_age = (s_age + 1) & 0xFFFF;
    if (s_age == 0)
    {
        for (i = 0; i < STORE_PROFILES; i++)
            s_prof[i].age = 0;
        s_age = 1;
    }
    s_prof[slot].age = s_age;
    mark();
    profile_pack(&s_prof[slot], w);
    return known;
}

void store_update_current(const unsigned w[PROFILE_WORDS])
{
    profile_t p;
    unsigned a[PROFILE_WORDS], b[PROFILE_WORDS];
    if (!profile_valid(w))
        return;
    profile_unpack(&p, w);
    p.ohm = (s_cur == 0) ? 0 : s_prof[s_cur].ohm;      /* the slot keeps its key */
    p.age = s_prof[s_cur].age;
    profile_pack(&p, a);
    profile_pack(&s_prof[s_cur], b);
    if (memcmp(a, b, sizeof a) == 0)
        return;
    s_prof[s_cur] = p;
    mark();
}

void store_forget_profiles(void)
{
    for (unsigned i = 1; i < STORE_PROFILES; i++)
        s_used[i] = 0;
    s_cur = 0;
    mark();
}

/* ---------------------------------------------------------------- custom EQ */
unsigned store_custom_count(void)   { return s_ceq.count; }
int      store_custom_preamp(void)  { return s_ceq.preamp_ddb; }

int store_custom_band(unsigned idx, unsigned b[4])
{
    const custom_band_t *c;
    if (idx >= CUSTOM_BANDS)
        return 0;
    c = &s_ceq.band[idx];
    b[0] = c->type;
    b[1] = c->freq;
    b[2] = (unsigned)(int) c->gain_ddb;
    b[3] = (unsigned) c->q20 * 50;
    return 1;
}

void store_set_custom_band(unsigned idx, unsigned type, unsigned freq, int gain_ddb, unsigned q_milli)
{
    custom_band_t *c;
    if (idx >= CUSTOM_BANDS)
        return;
    c = &s_ceq.band[idx];
    c->type = (uint8_t)((type > BAND_HP) ? BAND_OFF : type);
    c->freq = (uint16_t)((freq < 10) ? 10 : (freq > 24000) ? 24000 : freq);
    c->gain_ddb = (int16_t)((gain_ddb > 120) ? 120 : (gain_ddb < -240) ? -240 : gain_ddb);
    {
        unsigned q = (q_milli * 20 + 500) / 1000;
        c->q20 = (uint8_t)((q < 1) ? 1 : (q > 255) ? 255 : q);
    }
    if (idx + 1 > s_ceq.count)
        s_ceq.count = (uint8_t)(idx + 1);
    mark();
}

void store_set_custom_preamp(int ddb)
{
    s_ceq.preamp_ddb = (int16_t)((ddb > 0) ? 0 : (ddb < -300) ? -300 : ddb);
    mark();
}

void store_set_custom_count(unsigned n)
{
    s_ceq.count = (uint8_t)((n > CUSTOM_BANDS) ? CUSTOM_BANDS : n);
    mark();
}

/* ---------------------------------------------------------------- display (rev 2.5) */
unsigned store_ui(void) { return s_ui; }

void store_set_ui(unsigned w)
{
    if (w != s_ui)
    {
        s_ui = w;
        mark();
    }
}

/* ---------------------------------------------------------------- firmware 3.2 */
unsigned store_opts(void) { return s_opts; }

void store_set_opts(unsigned w)
{
    if (w != s_opts)
    {
        s_opts = w;
        mark();
    }
}

void store_pers(unsigned w[PERS_WORDS])
{
    pers_pack(&s_pers, w);
}

void store_set_pers(const unsigned w[PERS_WORDS])
{
    pers_eq_t e;
    unsigned a[PERS_WORDS], b[PERS_WORDS];
    if (!pers_unpack(&e, w))
        return;
    pers_pack(&e, a);
    pers_pack(&s_pers, b);
    if (memcmp(a, b, sizeof a) == 0)
        return;
    s_pers = e;
    mark();
}

/* ---------------------------------------------------------------- dose */
unsigned store_dose(void)   { return s_dose; }
unsigned store_play_s(void) { return s_play; }

void store_set_dose(unsigned mpa2s, unsigned play_s)
{
    int reset = (mpa2s < s_dose);
    if (mpa2s == s_dose && play_s == s_play)
        return;
    s_dose = mpa2s;
    s_play = play_s;
    if (reset)
        mark();                                 /* a reset is written straight away */
    else
        s_dose_dirty = 1;
}

void store_stats(unsigned s[6])
{
    unsigned n = 0;
    for (unsigned i = 0; i < STORE_PROFILES; i++)
        n += s_used[i] ? 1 : 0;
    s[0] = s_boot;
    s[1] = s_seq;
    s[2] = s_writes;
    s[3] = s_errors;
    s[4] = s_busy | (s_ok ? 0 : 0x80000000u);
    s[5] = n;
}
