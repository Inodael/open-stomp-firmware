/* Startup for custom apps. Entered from the selector's trampoline with IRQs off, clocks, SDRAM,
 * pins and FlexRAM already set up by the boot program, and watchdogs disabled. */
#include <stdint.h>
#include "rt.h"

extern uint32_t __stack_top, __data_start, __data_end, __data_load, __bss_start, __bss_end, __usbram_start, __usbram_end,
                __ocram_start, __ocram_end;
extern void (*__init_array_start[])(void), (*__init_array_end[])(void);
extern int main(void);

/* MPU: the boot program sets NXP's layout for a 128 KB ITCM / 128 KB DTCM FlexRAM split (decoded from the boot
 * region: region 3 = 1 GB Device at 0, regions 4 and 5 = 128 KB Normal at 0x0 and 0x20000000, 6 = OCRAM), but
 * configures FlexRAM as 256 + 256 KB. The upper halves were Device memory, where unaligned accesses always fault:
 * v20 crashed (UsageFault UNALIGNED, an unaligned str to the stack at 0x2003xxxx in usb_audio.c's sample-rate
 * reply). Regions 4 and 5 are widened to 256 KB, only if they are exactly as expected. */
#define MPU_CTRL REG32(0xE000ED94u)
#define MPU_RNR  REG32(0xE000ED98u)
#define MPU_RBAR REG32(0xE000ED9Cu)
#define MPU_RASR REG32(0xE000EDA0u)
__attribute__((noinline, used)) void mpu_fix_tcm(void)      /* not static: tests/emu_mpu.py calls it */
{
    static const uint32_t base[2] = {0x00000000u, 0x20000000u};
    __asm volatile("dsb\n isb");
    uint32_t ctrl = MPU_CTRL;
    MPU_CTRL = ctrl & ~1u;
    for (uint32_t i = 0; i < 2; i++) {
        MPU_RNR = 4u + i;
        uint32_t rasr = MPU_RASR;
        if ((MPU_RBAR & ~0x1Fu) == base[i] && (rasr & 1u) && ((rasr >> 1) & 0x1Fu) == 16u)   /* 2^(16+1) = 128 KB */
            MPU_RASR = (rasr & ~(0x1Fu << 1)) | (17u << 1);                                   /* 256 KB */
    }
    /* The code (ITCM 0..256 KB: vectors, code, constants, the .data image) read-only from here on: a stray write
     * faults at the writer (MemManage, MMFAR = the address) instead of corrupting code that crashes later
     * (seen once: an undefined instruction in the SAI handler). Region 7: free after the boot program's 0..6,
     * and the highest number wins. Normal memory, AP 110 = read-only, executable. */
    MPU_RNR = 7u;
    if (!(MPU_RASR & 1u)) {
        MPU_RBAR = 0x00000000u;
        MPU_RASR = (6u << 24) | (1u << 17) | (1u << 16) | (17u << 1) | 1u;
    }
    MPU_CTRL = ctrl;
    __asm volatile("dsb\n isb");
}

void __attribute__((noreturn)) app_start(void)
{
    mpu_fix_tcm();
    SCB_VTOR = 0;
    REG32(0xE000ED88u) |= 0xFu << 20;   /* CPACR: full FPU access (boot did this too) */
    __asm volatile("dsb\n isb");
    const uint32_t *s = &__data_load;
    for (uint32_t *d = &__data_start; d < &__data_end; ) *d++ = *s++;
    for (uint32_t *d = &__bss_start; d < &__bss_end; ) *d++ = 0;
    for (uint32_t *d = &__usbram_start; d < &__usbram_end; ) *d++ = 0;   /* OCRAM USB buffers */
    for (uint32_t *d = &__ocram_start; d < &__ocram_end; ) *d++ = 0;     /* build 109: the rest, like .bss (cold data
                                                                             moved out of DTCM relies on it) */
    for (void (**f)(void) = __init_array_start; f < __init_array_end; f++) (*f)();   /* C++ statics */
    main();
    for (;;) { }
}

__attribute__((naked, noreturn)) void reset_handler(void)
{
    __asm volatile(
        "cpsid i\n"
        "ldr r0, =__stack_top\n"
        "msr msp, r0\n"
        "b app_start\n");
}

/* A crash: an app may report it (e.g. on its screen) before the lights start flashing. frame = the stacked
 * r0, r1, r2, r3, r12, lr, pc, xpsr; exc = the exception number (IPSR: 3 HardFault, 4..6 MemManage/BusFault/
 * UsageFault, 16 + n = IRQ n without a handler). Weak default: nothing. */
void __attribute__((weak)) app_fault_report(const uint32_t *frame, uint32_t exc) { (void)frame; (void)exc; }

static void __attribute__((noreturn, used)) fault_c(const uint32_t *frame)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    app_fault_report(frame, ipsr & 0x1FFu);
    for (;;) {                              /* both lights fast flash = crashed */
        led(LED_LEFT_PORT, LED_LEFT_BIT, 1); led(LED_RIGHT_PORT, LED_RIGHT_BIT, 1);
        delay_ms(60);
        led(LED_LEFT_PORT, LED_LEFT_BIT, 0); led(LED_RIGHT_PORT, LED_RIGHT_BIT, 0);
        delay_ms(60);
    }
}

/* every fault and every IRQ without a handler: find the stacked frame, then fault_c */
__attribute__((naked, noreturn)) void fault_handler(void)
{
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "b fault_c\n");
}

/* Peripheral interrupts: apps override the weak handlers they need. Unused IRQs stay disabled in
 * the NVIC, so the default only runs if something is enabled without a handler. */
__attribute__((naked)) void default_irq(void)
{
    __asm volatile("b fault_handler\n");               /* a tail branch: LR still holds EXC_RETURN */
}
#define WEAK_IRQ(name) void name(void) __attribute__((weak, alias("default_irq")))
/* v75: an app that links the module sandbox (drivers/modfx.c) gets its own: a module's fault ends that module's call
 * (else: fault_handler), and the SVC is how a module returns */
WEAK_IRQ(fault_entry);                                     /* (default_irq: on to fault_handler, LR kept) */
WEAK_IRQ(SVC_Handler);
WEAK_IRQ(LPUART5_IRQHandler);
WEAK_IRQ(GPR_IRQ_IRQHandler);
WEAK_IRQ(SAI1_IRQHandler);
WEAK_IRQ(SAI2_IRQHandler);
WEAK_IRQ(SAI3_RX_IRQHandler);
WEAK_IRQ(SAI3_TX_IRQHandler);
WEAK_IRQ(USB_OTG1_IRQHandler);
WEAK_IRQ(USB_OTG2_IRQHandler);

#define NUM_IRQ 160
/* Words 7..9 are the image header: magic, size, CRC (size and CRC patched by tools/mkupdate.py); words 10 and 13
 * the version and build number (rt.h). All reserved words: the core never vectors through them. */
__attribute__((section(".vectors"), used))
const void *const vectors[16 + NUM_IRQ] = {
    [0] = &__stack_top, [1] = (void *)reset_handler,
    [2] = (void *)fault_handler,
    [3 ... 6] = (void *)fault_entry,
    [7] = (void *)APP_MAGIC, [8] = 0, [9] = 0,
    [10] = (void *)FW_VER_PACKED,
    [11] = (void *)SVC_Handler,
    [12] = (void *)fault_handler,
    [13] = (void *)FW_BUILD,
    [14 ... 15] = (void *)fault_handler,
    [16 ... 16 + 23] = (void *)default_irq,
    [16 + 24] = (void *)LPUART5_IRQHandler,
    [16 + 25 ... 16 + 40] = (void *)default_irq,
    [16 + 41] = (void *)GPR_IRQ_IRQHandler,
    [16 + 42 ... 16 + 55] = (void *)default_irq,
    [16 + 56] = (void *)SAI1_IRQHandler,
    [16 + 57] = (void *)SAI2_IRQHandler,
    [16 + 58] = (void *)SAI3_RX_IRQHandler,
    [16 + 59] = (void *)SAI3_TX_IRQHandler,
    [16 + 60 ... 16 + 111] = (void *)default_irq,
    [16 + 112] = (void *)USB_OTG2_IRQHandler,
    [16 + 113] = (void *)USB_OTG1_IRQHandler,
    [16 + 114 ... 16 + NUM_IRQ - 1] = (void *)default_irq,
};
