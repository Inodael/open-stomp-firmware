/* init() never returns (tests/modfx_check.py: START's time limit, from the main loop, the DSP running meanwhile) */
#pragma once
#include "os/osfx.h"
struct StuckInit : os::Effect<StuckInit> {
    static constexpr os::Info info = os::Info{"Stuck Init", os::Kind::Other}.id("test.stuck-init").author("Tests");
    void init(os::Host &)
    {
#ifdef __arm__                                          /* (the desktop build only reads its knobs) */
        for (;;) __asm volatile("");
#endif
    }
    float sample(float x) { return x; }
};
OS_EFFECT(StuckInit)
