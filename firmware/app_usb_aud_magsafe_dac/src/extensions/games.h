// MagSafe hi-fi DAC, firmware 3.4: games on the 10 x 8 LED display (games.c), run by the board
// controller on tile 0 every 5 ms. Callable from C and XC.
//
// VOL+ and VOL- held together for 2 s opens the menu (and leaves it, or a game). While the menu or a
// game is up the five keys belong to it and go nowhere else (the music keeps playing):
//
//   VOL+  up        VOL-  down       PREV  left       NEXT  right       PLAY  the action
//
//   menu    left / right picks (S snake, T tetris, P pong, R rhythm), PLAY starts it
//   snake   turn with the four arrows; food makes you longer and faster; the walls and your tail end it
//   tetris  left / right move, PLAY (or up) turns, down drops faster; 8 wide, 10 tall
//   pong    left / right move your paddle (bottom row) against the DAC's (top); first to 5
//   rhythm  notes fall to the beat the DAC hears in your music (its own metronome without music) in
//           three lanes: tap PREV, PLAY or NEXT as one lands on the bottom row. 64 notes, 8 misses and
//           it's over; a run of eight doubles the points
//
// Game over shows the score (two lines of two digits) and blinks it for a new best; PLAY goes back
// to the menu. Sounds (board.h SFX_*) are played by tile 1's stereo core in the headphones.
//
// The picture: rows 0 (top) to 9, columns 0 to 7 (bit c of a row), left being column 0, the side by
// the keys. If the display reads mirrored in your case, build with -DGAME_MIRROR=1 (the picture
// flips; PREV stays left and NEXT right).
#ifndef GAMES_H_
#define GAMES_H_

#define GAME_ROWS               (10)
#define GAME_COLS               (8)
#define GAME_HOLD_MS            (2000)      /* VOL+ and VOL- together */

/* keys for game_tick (HID bit positions, hid_buttons.h) */
#define GK_UP                   (1u << 0)
#define GK_DOWN                 (1u << 1)
#define GK_LEFT                 (1u << 2)
#define GK_RIGHT                (1u << 3)
#define GK_ACT                  (1u << 4)

void     game_init(unsigned seed);
void     game_toggle(void);                 /* CMD_GAME: open the menu, or leave */
void     game_open(unsigned g);             /* P_GAME: GAME_* straight in, GAME_MENU, or 0 to leave */
int      game_active(void);                 /* the menu or a game is up */
unsigned game_id(void);                     /* GAME_*: GAME_MENU in the menu, GAME_NONE when closed */
/* every tick: ms, keys that went down and keys down (GK_*), the beat from tile 1 (DI_BEAT,
 * DI_BEAT_AGO; 0, 0xFFFF for none) and whether that beat is fresh this tick */
void     game_tick(unsigned ms, unsigned went, unsigned down, unsigned beat, unsigned beat_ago, int beat_new);
void     game_rows(unsigned char rows[GAME_ROWS]);
int      game_take_sfx(void);               /* the next sound (SFX_*), 0 none */
/* a new best score to keep: 1 with game (GAME_*) and score */
int      game_take_best(unsigned out[2]);
void     game_set_best(unsigned game, unsigned score);
unsigned game_status_word(void);            /* T0_GAME */
/* the keys (HID bits, the board's port order) as GK_* */
unsigned game_keys(unsigned hid_bits);

#endif
