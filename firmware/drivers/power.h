/* Battery level, USB power and the charger, following stock (analysis/charging_report.md,
 * analysis/battery.md):
 *   battery: ADC1 IN2, 8-bit samples averaged, stock's level table (include/battery.h); the level shown
 *            starts at the first full average, then moves 1 % toward the measured level every 3 s (build 130: by
 *            default, on battery, the 12-bit average's level every 3 s instead: power_set_exact); while
 *            charging (which reads high) it only rises, by at most 1 % a minute.
 *   USB power: USB1 VBUS_VALID (USB_ANALOG), or a computer on the port.
 *   charger: GPIO2_15, an output the boot program leaves high; low = charging. Low only when USB power
 *            has been present for 3 s and no computer is connected, unless charging from a computer is
 *            allowed (a setting). */
#pragma once
#include <stdint.h>

struct power_status {
    int pct;                  /* level shown, 0..100; -1 until the first average */
    int pct_now;              /* level of the latest average (what pct moves toward) */
    int mv;                   /* battery voltage of the latest average, from stock's table */
    int adc10;                /* latest average x10, 8-bit units (stock's scale) */
    int raw10;                /* build 129: the same samples at the ADC's full 12 bits, averaged, x10 */
    int mv_fine;              /* build 129: the battery voltage from raw10 (about 1 mV a step: sag under a load shows) */
    uint8_t vbus;             /* USB power present */
    uint8_t host;             /* a computer is connected (USB data) */
    uint8_t charging;         /* charger enabled (GPIO2_15 low) */
    uint8_t paused;           /* USB power present, charger off because a computer is connected */
    uint8_t gpio2_20;         /* raw GPIO2_20 (stock's power-good input), for checking on hardware */
};

/* Call at 100 Hz. host: a computer is connected; allow_host: charge while one is. */
void power_set_bat_ch(unsigned ch);  /* v61b: the battery's ADC1 input (default IN2; the Tiny Stomp: IN7) */
void power_update(uint32_t ms, int host, int allow_host);
/* build 130: 1 (default): on battery the level shown is the 12-bit average's, every 3 s; 0: stock's (8-bit samples, the
 * level shown moving 1 % every 3 s toward theirs) */
void power_set_exact(int on);
const struct power_status *power_get(void);
