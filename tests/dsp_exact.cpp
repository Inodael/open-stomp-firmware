/* The DSP chain's output for a fixed session, written to out.bin, for tests/dsp_exact.sh: mono and stereo output;
 * the default chain, a new order, and a free chain with copies, an extra EQ and the Split (rows A and B); every Mod,
 * Delay, Reverb, OD/FX and EQ type in turn (type-change fades), blocks switching on and off, a preset change (cut),
 * the Mono switch and the three tails settings; the tap, the right output and the meters too. */
#include <cstdio>
#include <cmath>
#include <cstring>
#include "os_dsp.h"
static float xb[64], ob[64], orr[64], tp[64], tpr[64], mt[DSP_METERS];
int main()
{
    FILE *f = fopen("out.bin", "wb");
    for (int stereo = 0; stereo < 2; stereo++)
    for (int scen = 0; scen < 4; scen++) {
        dsp_init(48000.0f);
        dsp_params p; memset(&p, 0, sizeof p);
        p.level = 0.8f; p.gate_on = 1; p.gate_thresh_db = -70; p.drive_on = 1; p.drive = 0.4f; p.tone = 0.6f; p.mix = 1;
        p.eq_on = 1; p.eq_type = 1; for (int k = 0; k < 16; k++) p.eq_k[k] = (k % 3) ? 3.0f : 1000.0f;
        p.mod_on = 1; p.delay_on = 1; p.delay_ms = 250; p.rev_on = 1;
        for (int k = 0; k < 5; k++) p.mod_k[k] = 0.5f;
        p.delay_k[0] = 0.4f; p.delay_k[1] = 0.4f; p.delay_k[2] = 0.5f; p.delay_k[3] = 0.5f;
        for (int k = 0; k < 4; k++) p.rev_k[k] = 0.5f;
        p.geq_on = 1; for (int k = 0; k < 16; k++) p.geq_k[k] = (k % 3) ? -2.0f : 3000.0f;
        p.out_stereo = (float)stereo; p.out_r = orr; p.tap = tp; p.tap_r = tpr; p.meter = mt;
        for (int i = 0; i < DSP_BLOCKS; i++) p.order[i] = (int8_t)i;
        if (scen >= 2) {                                   /* free chain with copies, an extra EQ, the Split */
            const int8_t ch[] = {0, 1, DSP_X0 + 2, DSP_X0 + DSP_SPLIT, 5, DSP_X0 + 4, DSP_X0 + 6, 4, 6, 7};
            p.chain_n = sizeof ch; memcpy(p.chain, ch, sizeof ch);
            p.row[5] = 1; p.row[DSP_X0 + 4] = 1; p.row[DSP_X0 + 6] = 2;
            for (int i = 0; i < DSP_NX; i++) { p.x[i].on = 1; for (int k = 0; k < DSP_XK; k++) p.x[i].k[k] = 0.5f; p.x[i].k[4] = 300; }
            p.x[2].type = 2; for (int k = 0; k < 16; k++) p.x[2].k[k] = (k % 3) ? -4.0f : 500.0f;
            p.x[DSP_SPLIT].k[0] = -3; p.x[DSP_SPLIT].k[1] = -6; p.x[DSP_SPLIT].k[2] = -0.7f; p.x[DSP_SPLIT].k[3] = 0.8f;
        }
        for (int b = 0; b < 4000; b++) {
            for (int i = 0; i < 32; i++) { float t = (float)(b * 32 + i) / 48000.0f; xb[i] = (b % 500 < 300) ? 0.3f * sinf(6.2831853f * 146.8f * t) + 0.05f * sinf(6.2831853f * 2200.0f * t) : 0.0f; }
            p.mod_type = (float)((b / 600 + scen) % 9);      /* type changes (fades) */
            p.delay_type = (float)((b / 900) % 5);
            p.rev_type = (float)((b / 1100 + scen) % 5);
            p.x[0].type = (float)((b / 700) % 10); p.x[4].type = (float)((b / 800) % 9); p.x[6].type = (float)((b / 1000) % 5);
            p.eq_type = (float)((b / 1300) % 3);
            p.mod_on = (b % 1500) < 1200; p.x[DSP_SPLIT].on = (b % 1700) < 1400;
            if (scen & 1) { p.out_stereo = (float)(((b / 1000) + stereo) & 1); p.cut = (b % 1900) == 5; }
            if (scen == 1 && b == 2500) { const int8_t o[8] = {0, 2, 1, 3, 5, 4, 6, 7}; memcpy(p.order, o, 8); }
            if (scen == 3) { p.st_mono[5] = (b / 1200) & 1; p.tails = (uint8_t)((b / 1300) % 3); }
            memset(mt, 0, sizeof mt);
            dsp_process(xb, ob, 32, &p);
            fwrite(ob, 4, 32, f); fwrite(orr, 4, 32, f); fwrite(tp, 4, 32, f); fwrite(tpr, 4, 32, f); fwrite(mt, 4, DSP_METERS, f);
        }
    }
    fclose(f);
}
