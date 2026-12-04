// MagSafe hi-fi DAC, firmware 3.4: impulse responses in flash (tile 0, ir_store.c). C and XC.
//
// Four slots in the data partition, after the settings rings: each slot is 17 sectors (68 KB),
// a header page then up to 32768 16-bit samples, tap-major (tap 0 of every path, then tap 1 ...).
// The console (DC_IR) uploads one in 64-byte pieces: BEGIN (the header), DATA in order, END with
// a CRC-32 of the samples. Each sector is erased just before its first page is written; the header
// is written last, after the data has been read back and checked, so a slot is either complete
// or empty. The board controller streams the slot in use to the convolution engine on tile 1.
//
//   kind   conv.h CONV_KIND_*: 1 EQ2 (left, right), 2 symmetric room (ipsilateral, contralateral),
//          3 four-path room (LL, LR, RL, RR; first letter the speaker)
//   rate   the IR's sample rate (tile 1 resamples it to the stream's)
//   gain   0.01 dB: the true IR is samples / 32768 * 10^(gain / 2000)
#ifndef IR_STORE_H_
#define IR_STORE_H_

#define IR_SLOTS                (4)
#define IR_FIRST_SECTOR         (16)
#define IR_SLOT_SECTORS         (17)
#define IR_MAX_SAMPLES          (32768)     /* taps x paths */
#define IR_MAX_TAPS             (16384)
#define IR_NAME_BYTES           (12)
#define IR_BLOCK_WORDS          (8 * IR_SLOTS)  /* BLK_IR */

/* upload state and results (T0_IR) */
#define IRU_IDLE                (0)
#define IRU_RX                  (1)

#define IRR_NONE                (0)
#define IRR_OK                  (1)
#define IRR_HEADER              (2)         /* BEGIN refused: bad kind, paths, size, rate or slot */
#define IRR_ORDER               (3)         /* DATA out of order or past the end */
#define IRR_SHORT               (4)         /* END before all the samples came */
#define IRR_CRC                 (5)         /* the samples didn't match the CRC */
#define IRR_FLASH               (6)         /* a flash write or the read-back failed */
#define IRR_BUSY                (7)         /* a firmware update has the flash */
#define IRR_ABORTED             (8)
#define IRR_NO_PARTITION        (9)

void     ir_init(void);                     /* after store_init() */

/* DC_IR from the console queue (devcon.h DIR_*): returns an IR_CH_* mask */
#define IR_CH_SLOTS             (1u << 0)   /* a slot changed (republish BLK_IR) */
#define IR_CH_SELECT            (1u << 1)   /* the selection changed */
#define IR_CH_UPLOAD_SEL        (1u << 2)   /* an upload began into the slot in use: stop using it */
unsigned ir_cmd(unsigned op, unsigned arg, const unsigned char d[64], unsigned n);

int      ir_selected(void);                 /* slot in use, -1 none */
void     ir_set_selected(int slot);         /* from the settings store at power-up (no checks saved) */
int      ir_valid(unsigned slot);
/* the slot's header: kind, paths, taps per path, rate, gain (0.01 dB); 0 if the slot is empty */
int      ir_header(unsigned slot, unsigned h[5]);
/* samples [first, first + 2n) of a slot as n words, two samples each (low half first);
   returns the words read, 0 on a flash error or a busy flash */
unsigned ir_read(unsigned slot, unsigned first, unsigned w[], unsigned n);
unsigned ir_status_word(void);              /* T0_IR */
unsigned ir_block(unsigned w[IR_BLOCK_WORDS]);  /* BLK_IR: per slot kind | paths << 8 | valid << 16,
                                               taps, rate, gain, name (3 words), CRC */

#endif
