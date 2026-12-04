// MagSafe hi-fi DAC, firmware 3.4: snake, tetris, pong and a rhythm game (see games.h).
#include <string.h>
#include <stdint.h>
#include "board.h"
#include "hid_buttons.h"
#include "games.h"

#ifndef GAME_MIRROR
#define GAME_MIRROR             (0)
#endif

#define W                       GAME_COLS
#define H                       GAME_ROWS
#define REPEAT_FIRST_MS         (170)
#define REPEAT_MS               (60)
#define OVER_MIN_MS             (600)

static unsigned      s_game = GAME_NONE, s_sel = GAME_SNAKE;
static int           s_over = 0, s_new_best = 0, s_best_due = 0;
static unsigned      s_score = 0, s_best[GAME_COUNT + 1];
static unsigned      s_t = 0, s_over_t = 0;
static uint32_t      s_rng = 0x2545F491u;
static unsigned char s_fb[H];
static int           s_sfx[8];
static unsigned      s_sfx_w = 0, s_sfx_r = 0;
static unsigned      s_rep_key = 0, s_rep_t = 0;     /* held-key repeat (tetris, pong) */

static unsigned rnd(unsigned n)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return n ? s_rng % n : 0;
}

static void sfx(int id)
{
    if (s_sfx_w - s_sfx_r < 8)
        s_sfx[s_sfx_w++ % 8] = id;
}

static inline void px(int x, int y)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        s_fb[y] |= (unsigned char)(1u << x);
}

/* ---------------------------------------------------------------- glyphs */
static const unsigned char s_digit[10][5] = {     /* 3 x 5, bit 2 = left */
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 2, 2, 2}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}
};
static const unsigned char s_letter[4][7] = {     /* 5 x 7, bit 4 = left: S T P R */
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E},
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}
};

static void draw_digit(unsigned d, int ox, int oy)
{
    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 3; c++)
            if (s_digit[d % 10][r] & (4 >> c))
                px(ox + c, oy + r);
}

/* 0-9999 as two lines of two digits */
static void draw_number(unsigned v)
{
    if (v > 9999) v = 9999;
    draw_digit(v / 1000, 0, 0);
    draw_digit(v / 100, 4, 0);
    draw_digit(v / 10, 0, 5);
    draw_digit(v, 4, 5);
}

/* ================================================================ snake */
#define SN_MAX  (W * H)
static unsigned char sn_x[SN_MAX], sn_y[SN_MAX];
static unsigned sn_len, sn_step, sn_acc;
static int sn_dx, sn_dy, sn_ndx, sn_ndy, sn_fx, sn_fy;

static int sn_on(int x, int y, unsigned from)
{
    for (unsigned i = from; i < sn_len; i++)
        if (sn_x[i] == x && sn_y[i] == y)
            return 1;
    return 0;
}

static void sn_food(void)
{
    unsigned free_n = SN_MAX - sn_len, k;
    if (free_n == 0)
        return;
    k = rnd(free_n);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (!sn_on(x, y, 0) && k-- == 0)
            {
                sn_fx = x;
                sn_fy = y;
                return;
            }
}

static void sn_start(void)
{
    sn_len = 3;
    for (unsigned i = 0; i < 3; i++)
    {
        sn_x[i] = (unsigned char)(3 - i);       /* head first */
        sn_y[i] = 5;
    }
    sn_dx = sn_ndx = 1;
    sn_dy = sn_ndy = 0;
    sn_step = 320;
    sn_acc = 0;
    sn_food();
}

static void sn_tick(unsigned ms, unsigned went)
{
    if ((went & GK_UP) && sn_dy == 0)       { sn_ndx = 0; sn_ndy = -1; }
    if ((went & GK_DOWN) && sn_dy == 0)     { sn_ndx = 0; sn_ndy = 1; }
    if ((went & GK_LEFT) && sn_dx == 0)     { sn_ndx = -1; sn_ndy = 0; }
    if ((went & GK_RIGHT) && sn_dx == 0)    { sn_ndx = 1; sn_ndy = 0; }
    sn_acc += ms;
    if (sn_acc < sn_step)
        return;
    sn_acc = 0;
    if (sn_ndx != sn_dx || sn_ndy != sn_dy)
        sfx(SFX_TURN);
    sn_dx = sn_ndx;
    sn_dy = sn_ndy;
    {
        int nx = sn_x[0] + sn_dx, ny = sn_y[0] + sn_dy;
        int eat = (nx == sn_fx && ny == sn_fy);
        /* the tail moves on (unless this step eats), so its cell is free to enter */
        int tail = !eat && sn_x[sn_len - 1] == nx && sn_y[sn_len - 1] == ny;
        if (nx < 0 || nx >= W || ny < 0 || ny >= H || (sn_on(nx, ny, 0) && !tail))
        {
            s_over = 1;
            return;
        }
        if (eat && sn_len < SN_MAX)
            sn_len++;
        memmove(sn_x + 1, sn_x, sn_len - 1);
        memmove(sn_y + 1, sn_y, sn_len - 1);
        sn_x[0] = (unsigned char) nx;
        sn_y[0] = (unsigned char) ny;
        if (eat)
        {
            s_score++;
            sfx(SFX_EAT);
            if (sn_step > 120)
                sn_step -= 10;
            if (sn_len == SN_MAX)
                s_over = 1;                     /* the whole board: you win */
            else
                sn_food();
        }
    }
}

static void sn_draw(void)
{
    for (unsigned i = 0; i < sn_len; i++)
        px(sn_x[i], sn_y[i]);
    if ((s_t / 150) & 1)
        px(sn_fx, sn_fy);                       /* food blinks */
}

/* ================================================================ tetris */
typedef struct { unsigned char n; uint16_t m; } shape_t;   /* box size, rotation 0 (bit r * 4 + c) */
static const shape_t s_shapes[7] = {
    {4, 0x00F0},            /* I: row 1 */
    {2, 0x0033},            /* O */
    {3, 0x0072},            /* T: .X. / XXX on rows 0-1 -> 0x0072 = row0 .X. row1 XXX */
    {3, 0x0036},            /* S */
    {3, 0x0063},            /* Z */
    {3, 0x0071},            /* J */
    {3, 0x0074},            /* L */
};
static unsigned char tt_b[H];
static uint16_t tt_rot[7][4];
static int tt_p, tt_r, tt_x, tt_y;
static unsigned tt_acc, tt_lines, tt_next;

static uint16_t rot_cw(uint16_t m, unsigned n)
{
    uint16_t o = 0;
    for (unsigned r = 0; r < n; r++)
        for (unsigned c = 0; c < n; c++)
            if (m & (1u << (r * 4 + c)))
                o |= (uint16_t)(1u << (c * 4 + (n - 1 - r)));
    return o;
}

static int tt_fits(int p, int r, int x, int y)
{
    uint16_t m = tt_rot[p][r];
    for (int i = 0; i < 16; i++)
        if (m & (1u << i))
        {
            int cx = x + (i & 3), cy = y + (i >> 2);
            if (cx < 0 || cx >= W || cy >= H)
                return 0;
            if (cy >= 0 && (tt_b[cy] & (1u << cx)))
                return 0;
        }
    return 1;
}

static void tt_spawn(void)
{
    tt_p = (int) tt_next;
    tt_next = rnd(7);
    tt_r = 0;
    tt_x = (W - s_shapes[tt_p].n) / 2;
    tt_y = (tt_p == 0) ? -1 : 0;
    if (!tt_fits(tt_p, tt_r, tt_x, tt_y))
        s_over = 1;
}

static void tt_start(void)
{
    for (int p = 0; p < 7; p++)
    {
        tt_rot[p][0] = s_shapes[p].m;
        for (int r = 1; r < 4; r++)
            tt_rot[p][r] = rot_cw(tt_rot[p][r - 1], s_shapes[p].n);
    }
    memset(tt_b, 0, sizeof tt_b);
    tt_lines = 0;
    tt_acc = 0;
    tt_next = rnd(7);
    tt_spawn();
}

static void tt_lock(void)
{
    static const unsigned pts[5] = {0, 1, 3, 5, 8};
    uint16_t m = tt_rot[tt_p][tt_r];
    unsigned cleared = 0;
    for (int i = 0; i < 16; i++)
        if (m & (1u << i))
        {
            int cy = tt_y + (i >> 2);
            if (cy < 0)
            {
                s_over = 1;                     /* locked above the top */
                return;
            }
            tt_b[cy] |= (unsigned char)(1u << (tt_x + (i & 3)));
        }
    for (int y = H - 1; y >= 0; y--)
        if (tt_b[y] == 0xFF)
        {
            memmove(tt_b + 1, tt_b, (size_t) y);
            tt_b[0] = 0;
            cleared++;
            y++;
        }
    if (cleared)
    {
        tt_lines += cleared;
        s_score += pts[cleared > 4 ? 4 : cleared];
        sfx(SFX_LINE);
    }
    else
        sfx(SFX_DROP);
    tt_spawn();
}

static void tt_tick(unsigned ms, unsigned went, unsigned rep)
{
    unsigned level = tt_lines / 4, grav = (level * 50 < 560) ? 650 - level * 50 : 90;
    if ((went | rep) & GK_LEFT && tt_fits(tt_p, tt_r, tt_x - 1, tt_y)) { tt_x--; sfx(SFX_TICK); }
    if ((went | rep) & GK_RIGHT && tt_fits(tt_p, tt_r, tt_x + 1, tt_y)) { tt_x++; sfx(SFX_TICK); }
    if (went & (GK_ACT | GK_UP))
    {
        int r = (tt_r + 1) & 3;
        static const int kick[3] = {0, -1, 1};
        for (int k = 0; k < 3; k++)
            if (tt_fits(tt_p, r, tt_x + kick[k], tt_y))
            {
                tt_r = r;
                tt_x += kick[k];
                sfx(SFX_TURN);
                break;
            }
    }
    if (rep & GK_DOWN)
        grav = 45;
    tt_acc += ms;
    if (tt_acc < grav)
        return;
    tt_acc = 0;
    if (tt_fits(tt_p, tt_r, tt_x, tt_y + 1))
        tt_y++;
    else
        tt_lock();
}

static void tt_draw(void)
{
    uint16_t m = tt_rot[tt_p][tt_r];
    for (int y = 0; y < H; y++)
        s_fb[y] |= tt_b[y];
    for (int i = 0; i < 16; i++)
        if (m & (1u << i))
            px(tt_x + (i & 3), tt_y + (i >> 2));
}

/* ================================================================ pong */
#define PAD     (3)
static int pg_p, pg_a, pg_bx, pg_by, pg_dx, pg_dy, pg_me, pg_dac;
static unsigned pg_ball_ms, pg_acc, pg_ai_acc, pg_serve;

static void pg_serve_ball(int towards_player)
{
    pg_bx = 2 + (int) rnd(4);
    pg_by = towards_player ? 3 : 6;
    pg_dx = rnd(2) ? 1 : -1;
    pg_dy = towards_player ? 1 : -1;
    pg_ball_ms = 190;
    pg_serve = 700;                             /* a pause before it moves */
}

static void pg_start(void)
{
    pg_p = pg_a = (W - PAD) / 2;
    pg_me = pg_dac = 0;
    pg_acc = pg_ai_acc = 0;
    pg_serve_ball(1);
}

static void pg_tick(unsigned ms, unsigned went, unsigned rep)
{
    if (((went | rep) & GK_LEFT) && pg_p > 0) pg_p--;
    if (((went | rep) & GK_RIGHT) && pg_p < W - PAD) pg_p++;
    /* the DAC: follows the ball, a little slower than it, and now and then hesitates */
    pg_ai_acc += ms;
    if (pg_ai_acc >= pg_ball_ms + 40)
    {
        int target = pg_bx - 1;
        pg_ai_acc = 0;
        if (rnd(10) >= 2 && pg_dy < 0)
        {
            if (target > pg_a && pg_a < W - PAD) pg_a++;
            else if (target < pg_a && pg_a > 0) pg_a--;
        }
    }
    if (pg_serve)
    {
        pg_serve = (pg_serve > ms) ? pg_serve - ms : 0;
        return;
    }
    pg_acc += ms;
    if (pg_acc < pg_ball_ms)
        return;
    pg_acc = 0;
    {
        int nx = pg_bx + pg_dx, ny = pg_by + pg_dy;
        if (nx < 0 || nx >= W)
        {
            pg_dx = -pg_dx;
            nx = pg_bx + pg_dx;
            sfx(SFX_BOUNCE);
        }
        if (ny == H - 1)
        {
            if (nx >= pg_p && nx < pg_p + PAD)
            {
                pg_dy = -1;
                if (nx == pg_p) pg_dx = -1;     /* the paddle's edges steer it */
                else if (nx == pg_p + PAD - 1) pg_dx = 1;
                ny = pg_by;                     /* it turns round where it is */
                s_score++;
                if (pg_ball_ms > 80) pg_ball_ms -= 8;
                sfx(SFX_BOUNCE);
            }
            else
            {
                pg_dac++;
                sfx(SFX_MISS);
                if (pg_dac >= 5) s_over = 1;
                else pg_serve_ball(1);
                return;
            }
        }
        else if (ny == 0)
        {
            if (nx >= pg_a && nx < pg_a + PAD)
            {
                pg_dy = 1;
                ny = pg_by;
                sfx(SFX_BOUNCE);
            }
            else
            {
                pg_me++;
                s_score += 5;
                sfx(SFX_POINT);
                if (pg_me >= 5) s_over = 1;
                else pg_serve_ball(0);
                return;
            }
        }
        pg_bx = nx;
        pg_by = ny;
    }
}

static void pg_draw(void)
{
    for (int i = 0; i < PAD; i++)
    {
        px(pg_p + i, H - 1);
        px(pg_a + i, 0);
    }
    if (!pg_serve || ((s_t / 120) & 1))
        px(pg_bx, pg_by);
}

/* ================================================================ rhythm */
#define RH_NOTES        (64)
#define RH_MISSES       (8)
#define RH_PERFECT_MS   (55)
#define RH_GOOD_MS      (140)
#define RH_Q            (8)
typedef struct { unsigned t; unsigned char lane, done; } note_t;
static note_t rh_q[RH_Q];
static unsigned rh_n, rh_period, rh_beat_t, rh_next_t, rh_made, rh_judged, rh_miss, rh_combo;
static unsigned rh_flash_t, rh_flash_kind, rh_flash_lane;
static int rh_internal;

static unsigned rh_fall(void)
{
    unsigned f = 2 * rh_period;
    return (f < 700) ? 700 : (f > 1600) ? 1600 : f;
}

static void rh_start(void)
{
    rh_n = rh_made = rh_judged = rh_miss = rh_combo = 0;
    rh_period = 600;                            /* 100 BPM until the music says otherwise */
    rh_internal = 1;
    rh_beat_t = s_t + 600;
    rh_next_t = s_t + 1200;
    rh_flash_t = 0;
}

static void rh_follow(unsigned beat, unsigned ago, int fresh)
{
    unsigned per = beat & 0xFFFF, conf = (beat >> 16) & 0xFF;
    if (!fresh)
        return;
    if (per >= 300 && per <= 1000 && conf >= 30 && ago != 0xFFFF)
    {
        unsigned pred = s_t + per - (ago % per);    /* the next beat the music has */
        int d = (int)(pred - rh_beat_t);
        rh_internal = 0;
        rh_period = per;
        while (d > (int) per / 2) d -= (int) per;
        while (d < -(int) per / 2) d += (int) per;
        rh_beat_t += d / 2;                     /* half way towards it each time */
        rh_next_t += d / 2;
    }
    else
        rh_internal = 1;
}

static void rh_judge(unsigned lane)
{
    int best = -1;
    unsigned bd = 0xFFFFFFFFu;
    for (unsigned i = 0; i < rh_n; i++)
        if (!rh_q[i].done && rh_q[i].lane == lane)
        {
            unsigned d = (rh_q[i].t > s_t) ? rh_q[i].t - s_t : s_t - rh_q[i].t;
            if (d < bd) { bd = d; best = (int) i; }
        }
    if (best < 0 || bd > RH_GOOD_MS)
        return;                                 /* nothing near: no penalty */
    rh_q[best].done = 1;
    rh_judged++;
    rh_combo++;
    rh_flash_t = s_t;
    rh_flash_lane = lane;
    if (bd <= RH_PERFECT_MS)
    {
        s_score += (rh_combo >= 8) ? 6 : 3;
        rh_flash_kind = 2;
        sfx(SFX_PERFECT);
    }
    else
    {
        s_score += (rh_combo >= 8) ? 2 : 1;
        rh_flash_kind = 1;
        sfx(SFX_GOOD);
    }
}

static void rh_tick(unsigned went, unsigned beat, unsigned ago, int fresh)
{
    unsigned fall;
    rh_follow(beat, ago, fresh);
    fall = rh_fall();
    /* the beat clock (and the metronome without music) */
    while ((int)(s_t - rh_beat_t) >= 0)
    {
        rh_beat_t += rh_period;
        if (rh_internal)
            sfx(SFX_TICK);
    }
    /* new notes, one per beat, a fall ahead of when they land */
    while (rh_made < RH_NOTES && (int)(rh_next_t - (s_t + fall)) <= 0)
    {
        if (rh_n < RH_Q)
        {
            unsigned r = rnd(10);
            rh_q[rh_n].t = rh_next_t;
            rh_q[rh_n].lane = (unsigned char)((r < 6) ? 1 : (r < 8) ? 0 : 2);
            rh_q[rh_n].done = 0;
            rh_n++;
            rh_made++;
        }
        rh_next_t += rh_period;
    }
    if (went & GK_LEFT)  rh_judge(0);
    if (went & GK_ACT)   rh_judge(1);
    if (went & GK_RIGHT) rh_judge(2);
    /* the ones that went past */
    for (unsigned i = 0; i < rh_n; i++)
        if (!rh_q[i].done && (int)(s_t - rh_q[i].t) > RH_GOOD_MS)
        {
            rh_q[i].done = 1;
            rh_judged++;
            rh_miss++;
            rh_combo = 0;
            rh_flash_t = s_t;
            rh_flash_kind = 0;
            sfx(SFX_MISS);
        }
    /* drop the judged ones from the front */
    {
        unsigned k = 0;
        for (unsigned i = 0; i < rh_n; i++)
            if (!rh_q[i].done || (int)(s_t - rh_q[i].t) < 0)
                rh_q[k++] = rh_q[i];
        rh_n = k;
    }
    if (rh_miss >= RH_MISSES || rh_judged >= RH_NOTES)
        s_over = 1;
}

static void rh_draw(void)
{
    unsigned fall = rh_fall();
    for (unsigned i = 0; i < rh_n; i++)
    {
        int dt = (int)(rh_q[i].t - s_t), y;
        if (rh_q[i].done || dt > (int) fall)
            continue;
        y = (H - 1) - (dt * (H - 1)) / (int) fall;
        if (y > H - 1) y = H - 1;
        px(1 + 2 * rh_q[i].lane, y);
        px(2 + 2 * rh_q[i].lane, y);
    }
    if (rh_flash_t && s_t - rh_flash_t < 140)
    {
        if (rh_flash_kind == 2)
            s_fb[H - 1] = 0xFF;
        else if (rh_flash_kind == 1)
        {
            px(1 + 2 * (int) rh_flash_lane, H - 1);
            px(2 + 2 * (int) rh_flash_lane, H - 1);
        }
        else
            for (int y = 0; y < H; y++)
                px(7, y);                       /* the red column */
    }
    /* the beat itself: a dot in the corner */
    if ((int)(rh_beat_t - s_t) > (int) rh_period - 80)
        px(0, 0);
}

/* ================================================================ the frame */
void game_init(unsigned seed)
{
    s_rng = seed ? seed : 0x2545F491u;
    s_game = GAME_NONE;
    s_sel = GAME_SNAKE;
    memset(s_best, 0, sizeof s_best);
}

static void start(unsigned g)
{
    s_game = g;
    s_over = 0;
    s_new_best = 0;
    s_score = 0;
    switch (g)
    {
        case GAME_SNAKE:  sn_start(); break;
        case GAME_TETRIS: tt_start(); break;
        case GAME_PONG:   pg_start(); break;
        case GAME_RHYTHM: rh_start(); break;
        default: break;
    }
    sfx(SFX_START);
}

void game_toggle(void)
{
    if (s_game == GAME_NONE)
    {
        s_game = GAME_MENU;
        s_over = 0;
    }
    else
        s_game = GAME_NONE;
}

void game_open(unsigned g)
{
    if (g >= 1 && g <= GAME_COUNT)
    {
        s_sel = g;
        start(g);
    }
    else if (g == GAME_MENU)
    {
        s_game = GAME_MENU;
        s_over = 0;
    }
    else
        s_game = GAME_NONE;
}

int game_active(void)       { return s_game != GAME_NONE; }
unsigned game_id(void)      { return s_game; }

void game_tick(unsigned ms, unsigned went, unsigned down, unsigned beat, unsigned beat_ago, int beat_new)
{
    unsigned rep = 0;
    s_t += ms;
    /* held left / right / down repeat (after the first press) */
    if (down & (GK_LEFT | GK_RIGHT | GK_DOWN))
    {
        unsigned k = down & (GK_LEFT | GK_RIGHT | GK_DOWN);
        if (went & k)
        {
            s_rep_key = k;
            s_rep_t = s_t + REPEAT_FIRST_MS;
        }
        else if (k == s_rep_key && (int)(s_t - s_rep_t) >= 0)
        {
            rep = k;
            s_rep_t = s_t + REPEAT_MS;
        }
        if (k & GK_DOWN)
            rep |= GK_DOWN;                     /* tetris: soft drop while held */
    }
    else
        s_rep_key = 0;

    if (s_game == GAME_NONE)
        return;
    if (s_game == GAME_MENU)
    {
        if (went & GK_LEFT)  { s_sel = (s_sel == 1) ? GAME_COUNT : s_sel - 1; sfx(SFX_TICK); }
        if (went & GK_RIGHT) { s_sel = (s_sel == GAME_COUNT) ? 1 : s_sel + 1; sfx(SFX_TICK); }
        if (went & GK_ACT)
            start(s_sel);
        return;
    }
    if (s_over)
    {
        if ((went & GK_ACT) && s_t - s_over_t >= OVER_MIN_MS)
            s_game = GAME_MENU;
        return;
    }
    switch (s_game)
    {
        case GAME_SNAKE:  sn_tick(ms, went); break;
        case GAME_TETRIS: tt_tick(ms, went, rep); break;
        case GAME_PONG:   pg_tick(ms, went, rep & ~GK_DOWN); break;
        case GAME_RHYTHM: rh_tick(went, beat, beat_ago, beat_new); break;
        default: break;
    }
    if (s_over)
    {
        s_over_t = s_t;
        sfx(SFX_OVER);
        if (s_score > s_best[s_game])
        {
            s_best[s_game] = s_score;
            s_new_best = 1;
            s_best_due = 1;
        }
    }
}

void game_rows(unsigned char rows[GAME_ROWS])
{
    memset(s_fb, 0, sizeof s_fb);
    if (s_game == GAME_MENU)
    {
        const unsigned char *g = s_letter[(s_sel - 1) & 3];
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++)
                if (g[r] & (0x10 >> c))
                    px(1 + c, r);
        for (unsigned i = 1; i <= GAME_COUNT; i++)      /* which one of four, along the bottom */
            if (i == s_sel || ((s_t / 400) & 1))
                px(2 * (int) i - 1, H - 1);
    }
    else if (s_over)
    {
        if (!s_new_best || ((s_t - s_over_t) / 250) % 2 == 0)
            draw_number(s_score);
    }
    else
        switch (s_game)
        {
            case GAME_SNAKE:  sn_draw(); break;
            case GAME_TETRIS: tt_draw(); break;
            case GAME_PONG:   pg_draw(); break;
            case GAME_RHYTHM: rh_draw(); break;
            default: break;
        }
    for (int y = 0; y < H; y++)
    {
        unsigned char v = s_fb[y];
        if (GAME_MIRROR)
        {
            unsigned char m = 0;
            for (int x = 0; x < W; x++)
                if (v & (1u << x))
                    m |= (unsigned char)(1u << (W - 1 - x));
            v = m;
        }
        rows[y] = v;
    }
}

int game_take_sfx(void)
{
    if (s_sfx_r == s_sfx_w)
        return 0;
    return s_sfx[s_sfx_r++ % 8];
}

int game_take_best(unsigned out[2])
{
    if (!s_best_due)
        return 0;
    s_best_due = 0;
    out[0] = s_game;
    out[1] = s_best[s_game <= GAME_COUNT ? s_game : 0];
    return 1;
}

void game_set_best(unsigned game, unsigned score)
{
    if (game >= 1 && game <= GAME_COUNT)
        s_best[game] = score;
}

unsigned game_status_word(void)
{
    unsigned g = (s_game == GAME_MENU) ? GAME_MENU : s_game;
    unsigned best = (s_game >= 1 && s_game <= GAME_COUNT) ? s_best[s_game] : 0;
    return (g & 0xF) | ((unsigned) s_over << 4) | ((unsigned) s_new_best << 5) | ((s_score & 0xFFF) << 8)
         | ((best & 0xFFF) << 20);
}

unsigned game_keys(unsigned hid)
{
    unsigned k = 0;
    if (hid & (1u << HID_BIT_VOLUP)) k |= GK_UP;
    if (hid & (1u << HID_BIT_VOLDN)) k |= GK_DOWN;
    if (hid & (1u << HID_BIT_PREV))  k |= GK_LEFT;
    if (hid & (1u << HID_BIT_NEXT))  k |= GK_RIGHT;
    if (hid & (1u << HID_BIT_PLAY))  k |= GK_ACT;
    return k;
}
