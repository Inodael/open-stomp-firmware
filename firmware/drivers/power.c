#include "power.h"
#include "adc.h"
#include "battery.h"
#include "rt.h"

/* ADC1 IN2: stock's ADC_ETC chain 1 (master FUN_0000e40c). The Tiny Stomp: IN7 (v61b: its stock app's chain is IN1, IN2,
 * IN7, IN12, and its battery routine FUN_00007fd0, with the same level table, takes result 2) */
static unsigned bat_ch = 2u;
void power_set_bat_ch(unsigned ch) { bat_ch = ch; }
#define VBUS_DETECT_STAT  REG32(0x400D81C0u)  /* USB_ANALOG_USB1_VBUS_DETECT_STAT, bit 3 VBUS_VALID */
#define CHG_PORT          GPIO2_BASE
#define CHG_BIT           15u                 /* low = charge (stock master FUN_00007892) */
#define PWR_GOOD_BIT      20u                 /* GPIO2_20 */
#define NAVG              128u                /* 1.28 s of 100 Hz samples */
#define PLUG_DELAY_MS     3000u               /* stock: 144000 samples at 48 kHz */
#define STEP_MS           3000u               /* stock: the level shown moves 1 % per 3 s */
#define CHG_STEP_MS       60000u              /* while charging: up at most 1 % per minute, never down */
#define RELAX_MS          120000u             /* after charging: the voltage settles back for a while; no rises */

static struct power_status st = {.pct = -1};
static uint8_t samples[NAVG];
static uint16_t samples12[NAVG];                      /* build 129: the full 12 bits (the level keeps stock's 8) */
static uint32_t nsamp, sum, sum12, plug_ms, step_ms, relax_ms;
static int ext_was, chg_was;
static int exact = 1;                                 /* build 130: the level from the 12-bit average (0: stock's way) */
void power_set_exact(int on) { exact = on ? 1 : 0; }

void power_update(uint32_t ms, int host, int allow_host)
{
    /* Charging current raises the cell's voltage at once (~0.13 V measured on v19b: 35 % read as 65 %), and it
     * drops back when charging stops. So when charging starts or stops the average starts again from fresh
     * samples, and while charging the level shown only creeps up (CHG_STEP_MS), never jumps. */
    if (st.charging != chg_was) {
        if (chg_was) relax_ms = ms;
        chg_was = st.charging; nsamp = 0; sum = 0; sum12 = 0; step_ms = ms;
    }
    int relaxing = relax_ms && ms - relax_ms < RELAX_MS;

    /* battery: 8-bit samples (12-bit >> 4) like stock, summed over a ring */
    int a = adc_read(bat_ch);
    if (a >= 0) {
        uint32_t i = nsamp % NAVG;
        if (nsamp >= NAVG) { sum -= samples[i]; sum12 -= samples12[i]; }
        samples[i] = (uint8_t)(a >> 4);
        samples12[i] = (uint16_t)a;
        sum += samples[i];
        sum12 += samples12[i];
        nsamp++;
        if (nsamp >= NAVG) {
            float avg = (float)sum / (float)NAVG;
            st.adc10 = (int)(avg * 10.0f + 0.5f);
            st.mv = bat_millivolts(avg);
            float a12 = (float)sum12 / (float)NAVG;
            st.raw10 = (int)(a12 * 10.0f + 0.5f);
            st.mv_fine = bat_millivolts(a12 * (1.0f / 16.0f));   /* (the same table, between its 8-bit steps) */
            /* build 130: stock's 8-bit samples are about 5 % a step mid-range; near a step's edge their average
             * swung the level 5 % back and forth, and the level shown chased it 1 % at a time. The 12-bit average holds
             * to about 0.1 %: on battery the level shown is it, rounded, every 3 s, changing only once it is a whole
             * percent away (no flicker on an edge). Charging and the 2 minutes after: as before. */
            float f12 = bat_interp(a12 * (1.0f / 16.0f), 1);
            st.pct_now = exact ? (int)(f12 + 0.5f) : bat_percent(avg);
            if (st.pct < 0) { st.pct = st.pct_now; step_ms = ms; }
            else if (ms - step_ms >= (st.charging ? CHG_STEP_MS : STEP_MS)) {
                step_ms = ms;
                float d = f12 - (float)st.pct;
                if (exact && !st.charging) { if (d <= -1.0f || (d >= 1.0f && !relaxing)) st.pct = st.pct_now; }
                else if (st.pct < st.pct_now && !relaxing) st.pct++;
                else if (st.pct > st.pct_now && !st.charging) st.pct--;
            }
        }
    }

    /* power and the charger */
    st.vbus = (VBUS_DETECT_STAT >> 3) & 1u;
    st.host = host ? 1 : 0;
    st.gpio2_20 = (GPIO_DR(GPIO2_BASE) >> PWR_GOOD_BIT) & 1u;
    int ext = st.vbus || st.host;
    if (ext && !ext_was) plug_ms = ms;               /* give a computer time to enumerate first */
    ext_was = ext;
    int settled = ext && ms - plug_ms >= PLUG_DELAY_MS;
    int charge = settled && (!st.host || allow_host);
    st.charging = (uint8_t)charge;
    st.paused = (uint8_t)(settled && !charge);
    if (charge) GPIO_DR_CLEAR(CHG_PORT) = 1u << CHG_BIT;
    else        GPIO_DR_SET(CHG_PORT) = 1u << CHG_BIT;
}

const struct power_status *power_get(void) { return &st; }
