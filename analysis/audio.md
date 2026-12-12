# Audio (2026-12-06)

Source: stock app decompile (`r_app1_master.c` around `FUN_0000d8d8` and the SAI IRQ handler at
~line 13900) plus a read-only live register snapshot of the running stock app
(`tools/fwread` `regs ... audio` → `logs/regs-stock-audio.txt`; RDR FIFO registers excluded).

**Codecs:** two MS1808, **no software control** (the stock app has no I2C register access at all);
their mode is set in hardware.

**SAI:** SAI1 = clock master, SAI3 = slave on the same bus (each one data line, stereo in + out),
i.e. 4 in / 4 out channels. I2S: 2 x 32-bit slots, MSB first, FS one bit early, active low.
RX synchronous to TX on both. FIFO watermark 16, FRIE + FEIE; **interrupt-driven, no DMA**
(the only DMA channels are LPUART5 = Bluetooth module). IRQs: SAI1 56 (TX+RX), SAI3_RX 58,
SAI3_TX 59. Samples are signed Q31; the stock DSP converts to float (x 2^-31) and processes
**8-frame blocks at 48 kHz**.

| reg | SAI1 | SAI3 |
|---|---|---|
| TCSR / RCSR | 0x90100500 (TE/RE, BCE, FRIE, FEIE) | same |
| TCR1 / RCR1 | 0x10 | 0x10 |
| TCR2 | 0x07000001 (MSEL1, BCP, BCD master, DIV 1 → BCLK = MCLK/4) | 0x06000001 (BCLK external) |
| RCR2 | 0x47000001 (sync to TX) | 0x46000001 |
| TCR3 / RCR3 | 0x00010000 | same |
| TCR4 / RCR4 | 0x00011F1B (FS internal) | 0x00011F1A (FS external) |
| TCR5 / RCR5 | 0x1F1F1F00 | same |
| TMR / RMR | 0 | 0 |

**Clocks:** PLL4 (audio) 24 MHz x (32 + 7644/10000) = 786.3456 MHz, post-div /1
(PLL_AUDIO 0x80102020, MISC2 audio div /1). SAI1 root = PLL4 (CSCMR1.SAI1_CLK_SEL = 2) / 4 / 16
(CS1CDR) = **12.288 MHz MCLK**; IOMUXC_GPR1 bit 19 = SAI1 MCLK pin output, bit 21 = 0 (SAI3 MCLK
input), MCLK1 select = 0. BCLK 3.072 MHz, fs 48.000 kHz. The boot program leaves PLL4 powered down.

**Pins:** already routed by the boot program (`FUN_60002c1c`): SAI1 on GPIO_B0_13, B1_00..03
(ALT3); SAI3 on GPIO_SD_B1_00, 02..04 (ALT8, 4-bit mux field) with their select-input registers.

**Output enables (confirmed on hardware 2026-12-06):** GPIO2_5 / GPIO2_6 gate the analog
outputs: **high = output on, low = muted**. They are NOT bypass relays: v2 left them low and nothing
was heard; v3 (passthrough) is audible with them high and silent with them low. The stock app
(`FUN_00007892`) drives them per setting / mode. The boot program leaves both low (muted).
**SAI1 L is the instrument input** (v2 meters).

**Outputs to jacks (full Dual Stomp, build 81 test, 2026-12-12):** `outtest` sent a different beep count to each of
the four output slots, heard on headphones in each jack: **SAI1 L = the L jack's tip, SAI1 R = the R jack's tip.**
SAI3's two outputs reached neither jack, and nothing reached either jack's ring (the right ear stayed silent), so the
jacks can't carry two signals each (they are TRS jacks, the owner looked: the ring just isn't driven). `pins` (every GPIO's PSR, polled at 10 Hz) showed no change while a cable went in
and out of the R jack three times: no jack sense the firmware can read, so no automatic mono.
**v3 on hardware (2026-12-06):** passthrough SAI1 L → all outputs sounds clean (user), measured
rate 47989..48004 Hz against the cycle counter (±1 eight-frame IRQ block): 48 kHz confirmed.

**Other:** GPIO3_13 is the chip select of the AT45DB041E (LPSPI1 on SD_B0_00/02/03), which holds the
user presets (page program 0x82, status 0xD7).

**Implementation:** `firmware/drivers/audio.c` programs exactly these values (no SEMC-style
surprises: the emulator check `tests/emu_lcd.py --audio` requires all 35 audio registers to equal
the stock snapshot).

**Knobs (stock, `FUN_0000e40c` / `FUN_0000e56e`):** ADC1 with hardware averaging, triggered through
ADC_ETC (trigger 0, chain of 3) by PIT via XBAR; inputs **ADC1 IN1, IN2, IN3**; results read from
ADC_ETC TRIG0 RESULT registers and scaled 12-bit → 8-bit (0..255), then filtered (4-sample sum,
change threshold 2). **Knob 0 (IN1) = master volume:** setting = (k+1)·100/255 (0..100), gain from a
101-entry float table at master `0x2D8C0` (0, −27.5 dB at 10%, −10.3 dB at 50%, 0 dB at 100%).
Our firmware reads ADC1 in software (no ETC/PIT/XBAR) and uses its own (x/100)^1.7 curve.

**Pop on output enable (2026-12-06):** switching GPIO2_5/6 on gives an audible pop, at start-up and
on every toggle, of varying size; the input meters also read full scale for ~1 s after the codecs
start. The **stock firmware pops at power-on as well** (user), so this is hardware behaviour, not
a bug to chase. Our start-up: codecs first on silence, outputs on once ~1 s later, then the signal
fades in through the gain glide (v4b), plus a 10 Hz DC blocker on the monitor path (v4c).
Volume: per-sample gain glide + knob hysteresis removed the knob crackle (v4b).
