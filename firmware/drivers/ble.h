/* Bluetooth module (v47, analysis/bluetooth.md): a BLE-MIDI module on LPUART5 (GPIO_B1_12 TX, GPIO_B1_13 RX), 115200
 * 8N1, powered while GPIO2_10 is high, as the stock app drives it. In its MIDI mode the module is a bridge: BLE-MIDI from
 * a phone / computer arrives as a plain MIDI byte stream; MIDI bytes sent go out as BLE-MIDI. Byte 0xFF switches it to
 * AT commands ("AT+...\r\n"), 0xFE back to MIDI; its own messages come as 0xF5 0xF4, text, "\r\n" (+IND=BLECONNECTED, ...).
 * Received bytes go into a ring from the UART interrupt; the main loop parses them (ble_midi). Sending goes through a
 * ring the interrupt empties (v48). */
#pragma once
#include <stdint.h>

enum { BLE_OFF, BLE_START, BLE_READY, BLE_LINKED };   /* off / setting the module up / waiting / a device connected */
struct ble_stats { uint32_t rx, tx, overruns, errors, dropped, msgs, tx_drop, resent, lost, bad_in, dup_in, ack_late; };
                                                /* resent: frames sent again (v50), lost: asked for one no longer kept;
                                                   build 135: bad_in: host frames damaged, dup_in: sent again;
                                                   build 137: ack_late: frames sent on without the host's 0E */
extern struct ble_stats ble_st;

void ble_set_power_pin(uint32_t port, uint32_t bit);   /* v61: the module's power pin, before ble_init (default GPIO2_10) */
void ble_init(void);                         /* clocks, pins, LPUART5, the receive interrupt (the module stays off) */
void ble_power(int on, uint32_t ms);         /* module on (set up again: name, ...) / off */
int ble_state(void);
/* Every main-loop pass: runs the module's set-up, then parses what has come. 1: a MIDI message in p as a USB-MIDI
 * packet (p[1..3]: status, data; system real-time: p[1] only). SysEx: the tunnel's frames (v48), others skipped. */
int ble_midi(uint8_t p[4], uint32_t ms);
void ble_send(const uint8_t *p, int n);      /* MIDI bytes out, while a device is connected */
/* The tunnel (v48, ble.c): the USB serial channel over BLE-MIDI SysEx, for the Manager. ble_host: a device has sent
 * through it since connecting. ble_read_line / ble_read_raw read its bytes as usb_read_line / usb_read_raw do; ble_text
 * sends text (0: not linked, or no room within 50 ms); ble_room: bytes free to send (the status line waits for it). */
int ble_host(void);
extern volatile uint32_t ble_syncs;          /* build 134: syncs (09) taken: each a host starting afresh (a Manager
                                                started again on a link still up: the pedal saw no new connection) */
int ble_read_line(char *buf, int cap);
int ble_read_raw(uint8_t *buf, int cap);
int ble_text(const char *s);
int ble_status_text(const char *s);          /* build 135: a status line (queued behind replies, see ble_room) */
uint32_t ble_room(void);
uint32_t ble_text_max(void);                 /* build 132: the most ble_text takes room for at once */
void ble_tick(void);                         /* v51: the send allowance, from the audio tick */
extern volatile uint32_t ble_beat;          /* v51b: counts while waiting for the module (the hang watch) */
/* For bring-up over USB: ble_at sends one AT command (0xFF, the text, 0xFE; blocks ~0.5 s); ble_log writes the
 * module's last 4 lines (oldest first, " | " between) into o (at most max - 1 chars and a 0). */
void ble_at(const char *cmd);
int ble_raw(char *o);                         /* the last 64 bytes read, in hex (o: 193 chars) */
/* v49c: the pace of sending to the module (bytes a second; 0: unchanged), returned. 300..11000; 1500 at start. */
uint32_t ble_rate(uint32_t bps);   /* (v50c: 3000 at start) */
int ble_burst(int n);                          /* v49d: bytes sent at once after a pause (0: unchanged), returned */
int ble_log(char *o, int max);                /* (returns the length) */
