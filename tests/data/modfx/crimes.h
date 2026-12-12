/* A module that misbehaves on purpose, for tests/modfx_check.py (the sandbox in drivers/modfx.c). The Crime knob
 * picks what it does at the start of a block. The addresses are the QEMU test's (firmware/harness/qemu_modfx):
 * its firmware's memory at 0x20000100, a firmware function at 0x1000, the module RAM 0x60100000 (1 MB). */
#pragma once
#include "os/osfx.h"

static const char *const CRIMES[] = {"None", "Write", "Loop", "Udf", "Peek", "Stack", "NaN", "Call", "Cpsid",
                                     "Own code", "Past RAM", "Svc"};

struct Crimes : os::Effect<Crimes> {
    static constexpr os::Info info = os::Info{"Crimes", os::Kind::Other}.id("test.crimes").author("Tests");
    os::Knob crime{"Crime", CRIMES, 12, 0};
    bool nan = false;

    __attribute__((noinline)) void block()
    {
#ifdef __arm__                                          /* (the desktop build only reads its knobs) */
        uintptr_t own = (uintptr_t)&CRIMES;
        switch (crime.index()) {
        case 1: *(volatile uint32_t *)0x20000100u = 0xBADu; break;                      /* the firmware's memory */
        case 2: for (;;) __asm volatile(""); break;                                       /* never returns */
        case 3: __asm volatile("udf #0"); break;                                          /* undefined */
        case 4: (void)*(volatile uint32_t *)0x40004004u; break;                           /* a peripheral */
        case 5: __asm volatile("mov sp, %0\n push {r0-r7}" :: "r"(0x20000200u) : "memory"); break;   /* a stack there */
        case 6: nan = true; break;                                                        /* NaN out */
        case 7: ((void (*)(void))0x00001001u)(); break;                                   /* firmware code */
        case 8: __asm volatile("cpsid i\n msr basepri, %0\n msr control, %0" :: "r"(0u)); for (;;) __asm volatile(""); break;
        case 9: *(volatile uint32_t *)own = 0u; break;                                    /* its own code (read-only) */
        case 10: *(volatile uint32_t *)0x60200010u = 1u; break;                          /* past its RAM */
        case 11: __asm volatile("svc #0"); break;                                         /* an early SVC */
        default: break;
        }
#endif
    }
    float sample(float x) { return nan ? __builtin_nanf("") : x * 0.5f; }
};
OS_EFFECT(Crimes)
