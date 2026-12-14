/* Minimal i.MX RT1040 register definitions used by the selector and the bring-up apps. */
#pragma once
#include <stdint.h>

#ifdef OS_SIM                     /* the browser demo (sim/): the registers are the simulator's */
volatile uint32_t *sim_reg(uint32_t a);
const volatile char *sim_xip(uint32_t a);
#define REG32(a) (*sim_reg((uint32_t)(a)))
#define FLASH_XIP(a) sim_xip((uint32_t)(a))
static inline void irq_off(void) {}
static inline void irq_on(void) {}
static inline void irq_start(void) {}
static inline uint32_t irq_save(void) { return 0; }
static inline void irq_restore(uint32_t pm) { (void)pm; }
#else
#define REG32(a) (*(volatile uint32_t *)(a))
#define FLASH_XIP(a) ((const volatile char *)(a))           /* flash, read in place */
static inline void irq_off(void) { __asm volatile("cpsid i" ::: "memory"); }
static inline void irq_on(void) { __asm volatile("cpsie i" ::: "memory"); }
static inline void irq_start(void) { __asm volatile("cpsie i"); }   /* (interrupts on, once, at start) */
static inline uint32_t irq_save(void) { uint32_t pm; __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm) :: "memory"); return pm; }
static inline void irq_restore(uint32_t pm) { __asm volatile("msr primask, %0" :: "r"(pm) : "memory"); }
#endif

/* GPIO (DR reads the pin level for inputs; DR_SET/DR_CLEAR change only the given bits). */
#define GPIO1_BASE 0x401B8000u
#define GPIO2_BASE 0x401BC000u
#define GPIO3_BASE 0x401C0000u
#define GPIO_DR(b)       REG32((b) + 0x00)
#define GPIO_DR_SET(b)   REG32((b) + 0x84)
#define GPIO_DR_CLEAR(b) REG32((b) + 0x88)

/* Cortex-M7 core */
#define SCB_VTOR   REG32(0xE000ED08u)
#define DBG_DEMCR      REG32(0xE000EDFCu)
#define DWT_CTRL   REG32(0xE0001000u)
#define DWT_CYCCNT REG32(0xE0001004u)

/* Dual Stomp Lite board (mapped 2026-12-06, see analysis/selector-checks.md).
 * Inputs are active low; the boot program already muxes and configures every pin. */
#define FS_LEFT_PORT   GPIO1_BASE
#define FS_LEFT_BIT    20u
#define FS_RIGHT_PORT  GPIO1_BASE
#define FS_RIGHT_BIT   19u
#define KEY_SYS_PORT   GPIO3_BASE
#define KEY_SYS_BIT    26u
/* Footswitch lights: active high, outputs (off) after boot. */
#define LED_LEFT_PORT  GPIO2_BASE
#define LED_LEFT_BIT   4u
#define LED_RIGHT_PORT GPIO2_BASE
#define LED_RIGHT_BIT  11u

static inline int pin_low(uint32_t port, uint32_t bit) { return !(GPIO_DR(port) & (1u << bit)); }
static inline void led(uint32_t port, uint32_t bit, int on)
{
    if (on) GPIO_DR_SET(port) = 1u << bit;
    else    GPIO_DR_CLEAR(port) = 1u << bit;
}

/* Flash: only 0x60000000..0x60400000 is mapped after the boot program (FCFB declares 4 MB);
 * apps that need more must reconfigure FlexSPI (the stock app does). */
#define FLASH_MAPPED_END 0x60400000u

/* Core clock is set by the boot program (600 MHz expected); delays only need to be roughly right. */
#define CYCLES_PER_MS 600000u
static inline void delay_ms(uint32_t ms)
{
    DBG_DEMCR |= 1u << 24;          /* TRCENA (the boot program already enables the cycle counter) */
    DWT_CTRL |= 1u;
    uint32_t start = DWT_CYCCNT;
    while ((uint32_t)(DWT_CYCCNT - start) < ms * CYCLES_PER_MS) { }
}

/* Core clock from the CCM (ARM PLL -> ARM_PODF -> AHB_PODF), for measurements. */
static inline uint32_t core_hz(void)
{
    uint32_t div = REG32(0x400D8000u) & 0x7Fu;              /* CCM_ANALOG_PLL_ARM DIV_SELECT */
    uint32_t arm_podf = (REG32(0x400FC010u) & 7u) + 1u;     /* CCM_CACRR */
    uint32_t ahb_podf = ((REG32(0x400FC014u) >> 10) & 7u) + 1u;  /* CCM_CBCDR */
    return (uint32_t)(12000000ull * div / arm_podf / ahb_podf);  /* 24 MHz * DIV / 2 */
}

/* Image header in the reserved vector-table words 7..9 of a custom app (see tools/mkupdate.py). */
#define APP_MAGIC 0x5746534Fu   /* "OSFW" */
#define VEC_MAGIC 7
#define VEC_SIZE  8
#define VEC_CRC   9
/* v63: the version, in two more reserved words (10 and 13; the core never vectors through them):
 * word 10 = MAJOR << 16 | MINOR << 8 | PATCH, word 13 = the build number (firmware/version.mk). */
#define VEC_VERSION 10
#define VEC_BUILD   13
#if defined(FW_VER_MAJOR)
#define FW_VER_PACKED ((uint32_t)(FW_VER_MAJOR) << 16 | (uint32_t)(FW_VER_MINOR) << 8 | (uint32_t)(FW_VER_PATCH))
#else                                       /* the early test apps (v0..v6) carry no version */
#define FW_VER_PACKED 0u
#define FW_BUILD      0u
#endif

/* a little-endian 32-bit word at any alignment (file headers, received data) */
static inline uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void wr32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* CRC-32 (IEEE, reflected), bitwise: no tables, ~10 ms for 252 KB. `skip` (byte offset of a
 * 4-byte field hashed as zero) lets an image carry its own CRC. Pass CRC_NO_SKIP for none. */
#define CRC_NO_SKIP 0xFFFFFFFFu
static inline uint32_t crc32_image(const volatile uint8_t *p, uint32_t len, uint32_t skip)
{
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        uint8_t b = (skip != CRC_NO_SKIP && i >= skip && i < skip + 4u) ? 0 : p[i];
        c ^= b;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u));
    }
    return ~c;
}
