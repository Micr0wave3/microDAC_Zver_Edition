// MagSafe hi-fi DAC, firmware 3.4: the five media keys (see buttons.h).
//
//   tap PLAY                     Play/Pause (sent on release)
//   VOL+ / VOL- / NEXT / PREV    as labelled, sent on press, held while held
//   hold PLAY, then VOL+ / VOL-  DAC trim up / down 1 dB
//   hold PLAY, then NEXT / PREV  next / previous EQ preset
//   hold PLAY and let go after   1 s: crossfeed cycle, 2.5 s: loudness, 5 s: commute compressor,
//                                10 s: reset the listening dose. The LED blinks as each stage is
//                                reached, so you know what letting go will do.
//   hold NEXT + PREV 5 s         spectrum display on / off (rev 2.5), while still held. NEXT and
//                                PREV wait 100 ms before going to the phone, so pressing the pair
//                                never skips a track first.
//   hold NEXT + PREV 0.5-5 s     next display mode (firmware 3.2), when let go
//   hold VOL+ + VOL- 2 s         the game menu, or leave it (firmware 3.4, games.h). VOL+ and VOL-
//                                wait 100 ms too, so the pair never changes the volume first.
// Pocket-squeeze guard: two non-PLAY keys at once, or PLAY plus a key within 250 ms of each
// other, locks the buttons out until every key is released.
#include "board.h"
#include "hid_buttons.h"
#include "buttons.h"

#define DEBOUNCE_POLLS      (4)                     /* 20 ms */
#define P_PLAY              (1u << HID_BIT_PLAY)
#define GUARD_POLLS         (250 / BTN_POLL_MS)
#define P_PAIR              ((1u << HID_BIT_NEXT) | (1u << HID_BIT_PREV))
#define P_VPAIR             ((1u << HID_BIT_VOLUP) | (1u << HID_BIT_VOLDN))
#define P_WAIT              (P_PAIR | P_VPAIR)              /* keys held back for their partner */
#define PAIR_WINDOW_POLLS   (BTN_PAIR_WINDOW_MS / BTN_POLL_MS)

static unsigned s_last_raw, s_same, s_debounced, s_prev;
static int      s_locked, s_play_used;
static unsigned s_play_polls, s_suppress;
static unsigned s_pend, s_pend_polls, s_pair_polls;    /* NEXT / PREV held back; the pair hold */
static unsigned s_pair_max;                             /* longest pair hold since all keys were up */
static int      s_pair_done;
static unsigned s_vpair_polls;
static int      s_vpair_done;

static unsigned count_bits(unsigned v)
{
    unsigned n = 0;
    while (v) { v &= v - 1; n++; }
    return n;
}

void btn_init(void)
{
    s_last_raw = s_same = s_debounced = s_prev = 0;
    s_locked = s_play_used = 0;
    s_play_polls = s_suppress = 0;
    s_pend = s_pend_polls = s_pair_polls = 0;
    s_pair_max = 0;
    s_pair_done = 0;
    s_vpair_polls = 0;
    s_vpair_done = 0;
}

static unsigned stage_of(unsigned polls)
{
    unsigned ms = polls * BTN_POLL_MS;
    if (ms >= BTN_HOLD_4_MS) return 4;
    if (ms >= BTN_HOLD_3_MS) return 3;
    if (ms >= BTN_HOLD_2_MS) return 2;
    if (ms >= BTN_HOLD_1_MS) return 1;
    return 0;
}

void btn_step(unsigned raw, unsigned out[BTN_OUT_N])
{
    unsigned down, went, rel, nonplay;
    unsigned held = 0, wentout = 0, cmd = 0, cue = 0;

    if (raw == s_last_raw) { if (s_same < DEBOUNCE_POLLS) s_same++; }
    else { s_last_raw = raw; s_same = 1; }
    if (s_same == DEBOUNCE_POLLS)
        s_debounced = raw;
    down = s_debounced;
    went = down & ~s_prev;
    rel = s_prev & ~down;
    nonplay = down & ~P_PLAY;

    if (down & P_PLAY)
    {
        unsigned before = stage_of(s_play_polls);
        s_play_polls++;
        if (!s_locked && !s_play_used && stage_of(s_play_polls) != before)
            cue = stage_of(s_play_polls);
    }

    /* NEXT + PREV and nothing else: no media keys, and after 5 s the display toggles */
    if (down == P_PAIR)
    {
        s_pend = 0;
        if (++s_pair_polls * BTN_POLL_MS >= BTN_PAIR_MS && !s_pair_done)
        {
            cmd = CMD_DISP_TOGGLE;
            cue = 5;
            s_pair_done = 1;
        }
    }
    else
    {
        if (s_pair_polls > s_pair_max)
            s_pair_max = s_pair_polls;
        s_pair_polls = 0;
    }
    /* VOL+ + VOL- and nothing else: after 2 s, the game menu */
    if (down == P_VPAIR)
    {
        s_pend = 0;
        if (++s_vpair_polls * BTN_POLL_MS >= BTN_GAME_MS && !s_vpair_done)
        {
            cmd = CMD_GAME;
            cue = 6;
            s_vpair_done = 1;
        }
    }
    else
        s_vpair_polls = 0;
    if (count_bits(nonplay) > 1)
        s_locked = 1;                                       /* two keys squeezed */
    if ((went & P_PLAY) && nonplay)
        s_locked = 1;                                       /* PLAY joined a held key */
    if ((down & P_PLAY) && (went & ~P_PLAY) && s_play_polls < GUARD_POLLS)
        s_locked = 1;                                       /* both within 250 ms */
    if (s_locked && down == 0)
    {
        if (!s_pair_done && s_pair_max * BTN_POLL_MS >= BTN_PAIR_SHORT_MS && s_pair_max * BTN_POLL_MS < BTN_PAIR_MS)
            cmd = CMD_DISP_MODE;
        s_pair_max = 0;
        s_locked = 0;
        s_play_used = 0;
        s_play_polls = 0;
        s_pend = 0;
        s_pair_done = 0;
        s_vpair_done = 0;
        rel = 0;
        if (cue != 5 && cue != 6)
            cue = 0;
    }
    if (!s_locked)
    {
        if (went & P_PLAY)
        {
            s_play_used = 0;
            s_play_polls = 1;
        }
        if (down & P_PLAY)
        {
            unsigned combo = went & ~P_PLAY;
            if (combo & (1u << HID_BIT_VOLUP))      { cmd = CMD_TRIM_UP; s_play_used = 1; }
            else if (combo & (1u << HID_BIT_VOLDN)) { cmd = CMD_TRIM_DOWN; s_play_used = 1; }
            else if (combo & (1u << HID_BIT_NEXT))  { cmd = CMD_EQ_NEXT; s_play_used = 1; }
            else if (combo & (1u << HID_BIT_PREV))  { cmd = CMD_EQ_PREV; s_play_used = 1; }
            if (s_play_used)
                cue = 0;
        }
        else
        {
            if (rel & P_PLAY)
            {
                if (!s_play_used)
                {
                    switch (stage_of(s_play_polls))
                    {
                        case 0:  wentout |= P_PLAY; break;  /* tap -> Play/Pause */
                        case 1:  cmd = CMD_XFEED_CYCLE; break;
                        case 2:  cmd = CMD_LOUD_TOGGLE; break;
                        case 3:  cmd = CMD_COMP_TOGGLE; break;
                        default: cmd = CMD_DOSE_RESET; break;
                    }
                }
                else
                    s_suppress = nonplay;                   /* keep the combo key quiet */
                s_play_polls = 0;
            }
            s_suppress &= down;
            /* NEXT / PREV and VOL+ / VOL-: held back for PAIR_WINDOW_POLLS in case the other one
             * follows */
            if (went & P_WAIT & ~s_suppress)
            {
                if (!s_pend)
                    s_pend_polls = 0;
                s_pend |= went & P_WAIT & ~s_suppress;
            }
            if (s_pend)
            {
                unsigned gone = s_pend & ~down;
                wentout |= gone;                            /* a short press: tap it now */
                s_pend &= ~gone;
                if (++s_pend_polls >= PAIR_WINDOW_POLLS)
                {
                    wentout |= s_pend;                      /* still alone: send it */
                    s_pend = 0;
                }
            }
            held = nonplay & ~s_suppress & ~s_pend;
            wentout |= went & nonplay & ~s_suppress & ~P_WAIT;
        }
    }
    s_prev = down;
    out[BTN_OUT_HELD] = held;
    out[BTN_OUT_WENT] = wentout;
    out[BTN_OUT_CMD] = cmd;
    out[BTN_OUT_CUE] = cue;
    out[BTN_OUT_DOWN] = down;
}
