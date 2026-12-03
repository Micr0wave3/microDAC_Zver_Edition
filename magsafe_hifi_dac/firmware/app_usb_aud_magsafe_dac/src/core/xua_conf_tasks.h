// Extra tasks placed in lib_xua's main() par statement (firmware 2.5).
// Tile 0: XUD, endpoint 0, the endpoint buffer and decouple (lib_xua), the I2C master and the
// board controller: 6 threads. Tile 1: the audio hub (lib_xua), the DAC controller, three DSP
// cores and the analyser: 6 threads, plus one set-up branch that finishes straight away.

/* I2C master, two clients: 0 = CS43131 (tile 1), 1 = TPS25751 + TCA6408A (tile 0) */
on tile[0]: board_i2c_master(i2c);

/* Buttons -> HID, phone volume, settings store, dev console, USB-C PD controller, status LED
 * (same tile as lib_xua's endpoint 0 and the endpoint buffer that sends the HID reports) */
on tile[0]: board_ctrl_task(i2c[1], i_dac);

/* Hand the CS43131's I2C client and the hub's DSP channel ends to the audio thread */
on tile[1]: {
                unsafe
                {
                    i_i2c_client = i2c[0];
                }
                dsp_hub_register(c_dsp_l, c_dsp_r, c_dsp_ret);
            }

/* Plug detect, load sense, volume, trim, DoP, idle power, DSP control, safety, dose */
on tile[1]: dac_ctrl_task(i_dac);

/* DSP cores: EQ left, EQ right, stereo (crossfeed, compressor, generator, limiters), analyser */
on tile[1]: dsp_eq_task(c_dsp_l, c_dsp_mid_l, 0);
on tile[1]: dsp_eq_task(c_dsp_r, c_dsp_mid_r, 1);
on tile[1]: dsp_stereo_task(c_dsp_mid_l, c_dsp_mid_r, c_dsp_ret);
on tile[1]: dsp_analysis_task();
