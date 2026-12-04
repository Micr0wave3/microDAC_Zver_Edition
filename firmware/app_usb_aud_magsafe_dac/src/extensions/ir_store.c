// MagSafe hi-fi DAC, firmware 3.4: impulse responses in flash (see ir_store.h).
#include <string.h>
#include <stdint.h>
#include "board.h"
#include "devcon.h"
#include "settings_store.h"
#include "ir_store.h"

#define IR_MAGIC        (0x5249534Du)       /* "MSIR" */
#define IR_VERSION      (1)
#define HDR_BYTES       (48)

typedef struct {
    int      valid;
    unsigned kind, paths, taps, fs;
    int      gain;
    uint8_t  name[IR_NAME_BYTES];
    uint32_t crc;
} ir_hdr_t;

static ir_hdr_t s_h[IR_SLOTS];
static int      s_sel = -1;
static int      s_ok = 0;                   /* the partition has room for the slots */
static unsigned s_pps = 16;
/* the upload */
static unsigned s_up = IRU_IDLE, s_res = IRR_NONE;
static ir_hdr_t s_uh;
static unsigned s_uslot = 0, s_rx = 0, s_total = 0, s_pg = 0, s_pfill = 0;
static uint32_t s_ucrc = 0;
static uint32_t s_erased = 0;               /* sectors of the slot erased in this upload */
static uint8_t  s_page[STORE_PAGE_BYTES];

static const uint32_t s_crc_nib[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

/* running CRC-32 (IEEE, reflected): start from 0xFFFFFFFF, finish with ~ */
static uint32_t crc_add(uint32_t c, const uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
    {
        c ^= p[i];
        c = (c >> 4) ^ s_crc_nib[c & 15];
        c = (c >> 4) ^ s_crc_nib[c & 15];
    }
    return c;
}

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static uint32_t get32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }

static unsigned slot_page(unsigned slot)
{
    return (IR_FIRST_SECTOR + slot * IR_SLOT_SECTORS) * s_pps;
}

static void hdr_to_page(const ir_hdr_t *h, uint8_t *b)
{
    memset(b, 0xFF, STORE_PAGE_BYTES);
    put32(b + 0, IR_MAGIC);
    put32(b + 4, IR_VERSION);
    put32(b + 8, h->kind | (h->paths << 8));
    put32(b + 12, h->taps);
    put32(b + 16, h->fs);
    put32(b + 20, (uint32_t) h->gain);
    memcpy(b + 24, h->name, IR_NAME_BYTES);
    put32(b + 36, h->crc);
    put32(b + 40, 0);
    put32(b + 44, ~crc_add(0xFFFFFFFFu, b, 44));
}

static int hdr_from_page(ir_hdr_t *h, const uint8_t *b)
{
    memset(h, 0, sizeof *h);
    if (get32(b) != IR_MAGIC || get32(b + 4) != IR_VERSION || get32(b + 44) != ~crc_add(0xFFFFFFFFu, b, 44))
        return 0;
    h->kind = get32(b + 8) & 0xFF;
    h->paths = (get32(b + 8) >> 8) & 0xFF;
    h->taps = get32(b + 12);
    h->fs = get32(b + 16);
    h->gain = (int) get32(b + 20);
    memcpy(h->name, b + 24, IR_NAME_BYTES);
    h->crc = get32(b + 36);
    h->valid = (h->kind >= 1 && h->kind <= 3 && h->taps && h->paths * h->taps <= IR_MAX_SAMPLES);
    return h->valid;
}

void ir_init(void)
{
    uint8_t b[STORE_PAGE_BYTES];
    memset(s_h, 0, sizeof s_h);
    s_ok = 0;
    s_up = IRU_IDLE;
    if (fp_open() != 0)
        return;
    s_pps = fp_pages_per_sector(IR_FIRST_SECTOR);
    if (s_pps && s_pps <= 64 && fp_num_sectors() >= IR_FIRST_SECTOR + IR_SLOTS * IR_SLOT_SECTORS
        && (IR_MAX_SAMPLES * 2) / STORE_PAGE_BYTES + 1 <= IR_SLOT_SECTORS * s_pps)
    {
        s_ok = 1;
        for (unsigned i = 0; i < IR_SLOTS; i++)
            if (fp_read_page(slot_page(i), b) == 0)
                (void) hdr_from_page(&s_h[i], b);
    }
    fp_close();
    if (s_sel >= 0 && (s_sel >= IR_SLOTS || !s_h[s_sel].valid))
        s_sel = -1;
}

static unsigned paths_for(unsigned kind)
{
    return (kind == 3) ? 4 : (kind == 1 || kind == 2) ? 2 : 0;
}

/* the page buffer out to flash, erasing its sector first if this upload hasn't yet */
static int flush_page(void)
{
    unsigned page = slot_page(s_uslot) + 1 + s_pg, sec = (1 + s_pg) / s_pps;
    int e = 0;
    if (fp_open() != 0)
        return IRR_BUSY;
    if (!(s_erased & (1u << sec)))
    {
        e |= fp_erase_sector(IR_FIRST_SECTOR + s_uslot * IR_SLOT_SECTORS + sec);
        s_erased |= 1u << sec;
    }
    e |= fp_write_page(page, s_page);
    fp_close();
    s_pg++;
    s_pfill = 0;
    memset(s_page, 0xFF, sizeof s_page);
    return e ? IRR_FLASH : IRR_OK;
}

static unsigned finish(void)
{
    uint8_t b[STORE_PAGE_BYTES];
    uint32_t c = 0xFFFFFFFFu;
    unsigned bytes = 2 * s_total, pages = (bytes + STORE_PAGE_BYTES - 1) / STORE_PAGE_BYTES, ch = IR_CH_SLOTS;
    int r;

    s_up = IRU_IDLE;
    if (s_pfill && (r = flush_page()) != IRR_OK)
    {
        s_res = (unsigned) r;
        return ch;
    }
    if (fp_open() != 0)
    {
        s_res = IRR_BUSY;
        return ch;
    }
    /* read back every page: what's in the flash is what came */
    for (unsigned p = 0; p < pages; p++)
    {
        unsigned n = (bytes - p * STORE_PAGE_BYTES > STORE_PAGE_BYTES) ? STORE_PAGE_BYTES : bytes - p * STORE_PAGE_BYTES;
        if (fp_read_page(slot_page(s_uslot) + 1 + p, b) != 0)
        {
            c = ~s_uh.crc;                      /* force a mismatch */
            break;
        }
        c = crc_add(c, b, n);
    }
    if (~c != s_uh.crc)
    {
        fp_close();
        s_res = IRR_FLASH;
        return ch;
    }
    /* the header last: page 0 of the slot (its sector was erased with the first data page) */
    if (!(s_erased & 1u))
        (void) fp_erase_sector(IR_FIRST_SECTOR + s_uslot * IR_SLOT_SECTORS);
    hdr_to_page(&s_uh, b);
    r = fp_write_page(slot_page(s_uslot), b);
    if (r == 0)
        r = fp_read_page(slot_page(s_uslot), b);
    fp_close();
    if (r != 0 || !hdr_from_page(&s_h[s_uslot], b))
    {
        s_h[s_uslot].valid = 0;
        s_res = IRR_FLASH;
        return ch;
    }
    s_res = IRR_OK;
    if ((int) s_uslot == s_sel)
        ch |= IR_CH_SELECT;                     /* new contents for the slot in use */
    return ch;
}

unsigned ir_cmd(unsigned op, unsigned arg, const unsigned char d[64], unsigned n)
{
    switch (op)
    {
        case DIR_BEGIN:
        {
            ir_hdr_t h;
            unsigned ch = 0;
            if (!s_ok)
            {
                s_res = IRR_NO_PARTITION;
                return 0;
            }
            memset(&h, 0, sizeof h);
            h.kind = d[0];
            h.paths = d[1];
            h.taps = d[4] | (d[5] << 8);
            h.gain = (int16_t)(d[6] | (d[7] << 8));
            h.fs = d[8] | (d[9] << 8) | (d[10] << 16) | ((unsigned) d[11] << 24);
            memcpy(h.name, d + 12, IR_NAME_BYTES);
            if (n < 24 || arg >= IR_SLOTS || paths_for(h.kind) == 0 || h.paths != paths_for(h.kind)
                || h.taps == 0 || h.taps > IR_MAX_TAPS || h.taps * h.paths > IR_MAX_SAMPLES
                || h.fs < 8000 || h.fs > 384000)
            {
                s_res = IRR_HEADER;
                s_up = IRU_IDLE;
                return 0;
            }
            if ((int) arg == s_sel)
                ch |= IR_CH_UPLOAD_SEL;
            s_uh = h;
            s_uslot = arg;
            s_total = h.taps * h.paths;
            s_rx = 0;
            s_pg = 0;
            s_pfill = 0;
            s_erased = 0;
            s_ucrc = 0xFFFFFFFFu;
            memset(s_page, 0xFF, sizeof s_page);
            s_h[arg].valid = 0;                 /* its old contents go with the first erase */
            s_up = IRU_RX;
            s_res = IRR_NONE;
            return ch | IR_CH_SLOTS;
        }
        case DIR_DATA:
        {
            unsigned k = n / 2;
            if (s_up != IRU_RX)
                return 0;
            if (arg != (s_rx & 0xFFFF) || s_rx + k > s_total)
            {
                s_res = IRR_ORDER;
                s_up = IRU_IDLE;
                return IR_CH_SLOTS;
            }
            s_ucrc = crc_add(s_ucrc, d, 2 * k);
            for (unsigned i = 0; i < 2 * k; i++)
            {
                s_page[s_pfill++] = d[i];
                if (s_pfill == STORE_PAGE_BYTES)
                {
                    int r = flush_page();
                    if (r != IRR_OK)
                    {
                        s_res = (unsigned) r;
                        s_up = IRU_IDLE;
                        return IR_CH_SLOTS;
                    }
                }
            }
            s_rx += k;
            return 0;
        }
        case DIR_END:
            if (s_up != IRU_RX)
                return 0;
            if (s_rx != s_total)
            {
                s_res = IRR_SHORT;
                s_up = IRU_IDLE;
                return IR_CH_SLOTS;
            }
            if (n < 4 || ~s_ucrc != get32(d))
            {
                s_res = IRR_CRC;
                s_up = IRU_IDLE;
                return IR_CH_SLOTS;
            }
            s_uh.crc = ~s_ucrc;
            return finish();
        case DIR_ABORT:
            if (s_up == IRU_RX)
            {
                s_up = IRU_IDLE;
                s_res = IRR_ABORTED;
            }
            return IR_CH_SLOTS;
        case DIR_SELECT:
        {
            int want = (arg >= IR_SLOTS) ? -1 : (int) arg;
            if (want >= 0 && !s_h[want].valid)
                return 0;
            if (want == s_sel)
                return 0;
            s_sel = want;
            return IR_CH_SELECT;
        }
        case DIR_DELETE:
        {
            unsigned ch = IR_CH_SLOTS;
            if (arg >= IR_SLOTS || !s_ok)
                return 0;
            if (s_up == IRU_RX && s_uslot == arg)
            {
                s_up = IRU_IDLE;
                s_res = IRR_ABORTED;
            }
            if (fp_open() == 0)
            {
                (void) fp_erase_sector(IR_FIRST_SECTOR + arg * IR_SLOT_SECTORS);
                fp_close();
            }
            s_h[arg].valid = 0;
            if ((int) arg == s_sel)
            {
                s_sel = -1;
                ch |= IR_CH_SELECT;
            }
            return ch;
        }
        default:
            return 0;
    }
}

int ir_selected(void)
{
    return s_sel;
}

void ir_set_selected(int slot)
{
    s_sel = (slot >= 0 && slot < IR_SLOTS && s_h[slot].valid) ? slot : -1;
}

int ir_valid(unsigned slot)
{
    return slot < IR_SLOTS && s_h[slot].valid;
}

int ir_header(unsigned slot, unsigned h[5])
{
    if (!ir_valid(slot))
        return 0;
    h[0] = s_h[slot].kind;
    h[1] = s_h[slot].paths;
    h[2] = s_h[slot].taps;
    h[3] = s_h[slot].fs;
    h[4] = (unsigned) s_h[slot].gain;
    return 1;
}

unsigned ir_read(unsigned slot, unsigned first, unsigned w[], unsigned n)
{
    uint8_t b[STORE_PAGE_BYTES];
    unsigned total, got = 0, cur_pg = 0xFFFFFFFFu;
    if (!ir_valid(slot) || (first & 1))
        return 0;
    total = s_h[slot].taps * s_h[slot].paths;
    if (fp_open() != 0)
        return 0;
    while (got < n && first + 2 * got < total)
    {
        unsigned byte = 2 * (first + 2 * got), pg = byte / STORE_PAGE_BYTES, o = byte % STORE_PAGE_BYTES;
        unsigned lo, hi;
        if (pg != cur_pg)
        {
            if (fp_read_page(slot_page(slot) + 1 + pg, b) != 0)
                break;
            cur_pg = pg;
        }
        lo = b[o] | (b[o + 1] << 8);
        hi = (first + 2 * got + 1 < total) ? (unsigned)(b[o + 2] | (b[o + 3] << 8)) : 0;
        w[got++] = lo | (hi << 16);
    }
    fp_close();
    return got;
}

unsigned ir_status_word(void)
{
    unsigned used = 0, pct = s_total ? (s_rx * 100) / s_total : 0;
    for (unsigned i = 0; i < IR_SLOTS; i++)
        if (s_h[i].valid)
            used |= 1u << i;
    return used | ((s_sel < 0 ? 0xFu : (unsigned) s_sel) << 4) | (s_up << 8) | ((s_res & 0xF) << 12)
         | ((s_up == IRU_RX ? pct : 0) << 16) | ((s_up == IRU_RX ? s_uslot : 0) << 24) | ((unsigned) s_ok << 28);
}

unsigned ir_block(unsigned w[IR_BLOCK_WORDS])
{
    for (unsigned i = 0; i < IR_SLOTS; i++)
    {
        const ir_hdr_t *h = &s_h[i];
        unsigned *o = &w[8 * i];
        o[0] = h->kind | (h->paths << 8) | ((unsigned) h->valid << 16);
        o[1] = h->valid ? h->taps : 0;
        o[2] = h->valid ? h->fs : 0;
        o[3] = h->valid ? (unsigned) h->gain : 0;
        for (unsigned k = 0; k < 3; k++)
            o[4 + k] = h->valid ? get32(h->name + 4 * k) : 0;
        o[7] = h->valid ? h->crc : 0;
    }
    return IR_BLOCK_WORDS;
}
