// Extra tasks placed in lib_xua's main() par statement (firmware 3.2).
// Tile 0: XUD, endpoint 0, the endpoint buffer and decouple (lib_xua), the I2C master and the
// board controller: 6 threads. Tile 1: the audio hub (lib_xua), the DAC controller, three DSP
// cores, the analyser, and the set-up branch, which stays on as the upsampler: 7 threads. The
// upsampler waits on its channel whenever upsampling is off, so it takes no time from the others.

/* I2C master, two clients: 0 = CS43131 (tile 1), 1 = TPS25751 + TCA6408A (tile 0) */
on tile[0]: board_i2c_master(i2c);

/* Buttons -> HID, phone volume, settings store, dev console, USB-C PD controller, status LED
 * (same tile as lib_xua's endpoint 0 and the endpoint buffer that sends the HID reports) */
on tile[0]: board_ctrl_task(i2c[1], i_dac);

/* Hand the CS43131's I2C client and the hub's DSP channel ends to the audio thread, then run
 * the upsampler (dsp_ups.c makes its channel to the hub itself) */
on tile[1]: {
                unsafe
                {
                    i_i2c_client = i2c[0];
                }
                dsp_hub_register(c_dsp_l, c_dsp_r, c_dsp_ret);
                dsp_ups_start();
            }

/* Plug detect, load sense, volume, trim, DoP, idle power, DSP control, safety, dose */
on tile[1]: dac_ctrl_task(i_dac);

/* DSP cores: EQ left, EQ right, stereo (crossfeed, compressor, generator, limiters), analyser */
on tile[1]: dsp_eq_task(c_dsp_l, c_dsp_mid_l, 0);
on tile[1]: dsp_eq_task(c_dsp_r, c_dsp_mid_r, 1);
on tile[1]: dsp_stereo_task(c_dsp_mid_l, c_dsp_mid_r, c_dsp_ret);
on tile[1]: dsp_analysis_task();
