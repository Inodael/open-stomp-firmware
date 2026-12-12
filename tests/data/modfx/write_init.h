/* init() writes the firmware's memory (tests/modfx_check.py: a fault while starting, from the main loop) */
#pragma once
#include "os/osfx.h"
struct WriteInit : os::Effect<WriteInit> {
    static constexpr os::Info info = os::Info{"Write Init", os::Kind::Other}.id("test.write-init").author("Tests");
    void init(os::Host &)
    {
#ifdef __arm__                                          /* (the desktop build only reads its knobs) */
        *(volatile uint32_t *)0x20000104u = 0xBADu;
#endif
    }
    float sample(float x) { return x; }
};
OS_EFFECT(WriteInit)
