#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* USB1 clocks, PHY and the TinyUSB device stack. Call usb_task() often from the main loop. */
void usb_init(void);
void usb_task(void);
int usb_connected(void);                         /* host has the serial port open (DTR) */
int usb_host_present(void);                      /* a computer is on the port (attached after a bus reset, or configured) */
void usb_write(const char *s);                   /* best effort: drops what does not fit */
int usb_read_line(char *buf, int cap);           /* 1 when a full line ('\n') is available */
int usb_read_raw(uint8_t *buf, int cap);         /* raw bytes (binary uploads), returns count */
/* USB MIDI (v41): 4-byte USB-MIDI event packets (cable 0) */
int usb_midi_mounted(void);
int usb_midi_read(uint8_t pkt[4]);               /* 1: a packet was read */
int usb_midi_write(const uint8_t pkt[4]);        /* best effort: 0 if not sent (no host, buffer full) */
/* Diagnostics for bring-up: IRQ counts on vectors 112/113 and controller state. */
struct usb_diag { uint32_t irq112, irq113, usbsts, portsc, setupstat, usbmode; int mounted;
                  uint32_t n_reset, n_setup, n_sei, n_portchg, otgsc, sbuscfg;
                  uint32_t n_devdesc, n_cfgdesc;                     /* descriptor callbacks reached */
                  uint32_t prime, stat, complete;                    /* ENDPTPRIME / STAT / COMPLETE */
                  uint32_t qh0_next, qh0_token, qh1_cur, qh1_next, qh1_token, qtd_token;
                  uint32_t ev_rst_start, ev_rst_end, ev_setup, ev_other, task_ready, task_calls;
                  uint8_t setup[8]; };
extern volatile uint32_t usb_n_devdesc, usb_n_cfgdesc;
void usb_get_diag(struct usb_diag *d);
#ifdef __cplusplus
}
#endif
