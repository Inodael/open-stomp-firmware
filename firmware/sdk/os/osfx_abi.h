/* Open Stomp effect modules: what the pedal and a loaded module share (C and C++). An effect author never uses
 * this: tools/osfx.py build wraps the effect and writes the file.
 *
 * The file (.osfx, little-endian):
 *   struct osfx_header                     128 bytes
 *   struct osfx_knob     [nknobs]          32 bytes each
 *   char                 [nlabels][12]     the list knobs' labels, in knob order
 *   code                 code_size bytes   linked at 0: loaded into the pedal's module area (ITCM), run there
 *   data                 data_size bytes   linked at OSFX_DATA_BASE (64-byte aligned): copied into the module's RAM,
 *                                          then bss_size zeroes
 *   relocations          nreloc x u32      words holding an address, to move by where it was loaded:
 *                                            bit 31: the word is in data (else code); bit 30: the address points
 *                                            into data (else code); bits 0..29: the word's byte offset
 * crc: CRC-32 (IEEE) of the whole file with the crc field as zero.
 *
 * The module's RAM, from its start (64-byte aligned): stack (stack bytes, growing down to the start), struct
 * osfx_call, then from the next 64-byte boundary data and bss, then from the next one the arena (arena bytes:
 * Host::alloc). The pedal calls entry(&call) unprivileged (drivers/modfx.c): the module can
 * read and run its code, and write its RAM; anything else faults, and the pedal switches it off. */
#ifndef OSFX_ABI_H
#define OSFX_ABI_H
#include <stdint.h>

#define OSFX_MAGIC      0x5846534Fu     /* "OSFX" */
#define OSFX_FORMAT     2u              /* 2: the header's identity (id, author, version) */
#define OSFX_ABI        2u              /* struct osfx_call, and what START / PROCESS do (os::Slot's behaviour);
                                           2: stereo (y, chans) */
#define OSFX_DATA_BASE  0x10000000u     /* where data is linked (code is linked at 0) */
#define OSFX_MAX_KNOBS  8
#define OSFX_MAX_BLOCK  64

enum { OSFX_OP_START = 1, OSFX_OP_PROCESS = 2 };
enum { OSFX_FLAG_RING_OUT = 1u,         /* its output rings on after its input stops (a delay, a reverb) */
       OSFX_FLAG_STEREO = 2u };         /* it plays left and right (x, y); without it, the pedal gives it mono */
#define OSFX_ID_LEN     24              /* the id: [a-z0-9] then [a-z0-9._-], e.g. "jane.fuzz-face": a preset
                                           finds its module by it (by its number, osfx_number) */

#define OSFX_F_CUT      1u              /* a silent preset change: an effect that is off is off at once (no fade) */
struct osfx_call {                      /* in the module's RAM: the pedal fills it, entry() reads and answers */
    uint32_t op;
    int32_t result;                     /* START: 1 started, 0 refused (memory, knobs) */
    int32_t n, on;                      /* PROCESS: samples in x (<= OSFX_MAX_BLOCK); the switch */
    float k_ctl, bpm, fs;               /* the knobs' glide this block; tempo; START: the sample rate */
    uint32_t arena_floats;              /* START: the arena (Host::alloc's memory) */
    float *arena;
    uint32_t flags;                     /* PROCESS: OSFX_F_* (SDK effects ignore them) */
    int32_t chans;                      /* PROCESS: 1 a mono block: x in, only x out is used (y unset; a stereo
                                           effect may skip its right side); 2 stereo: x left, y right, in and out
                                           (only for OSFX_FLAG_STEREO: the host copies x into y when the chain is
                                           still mono there) */
    uint32_t reserved;
    float kn[OSFX_MAX_KNOBS];           /* PROCESS: the knobs, in the effect's order */
    float x[OSFX_MAX_BLOCK];            /* PROCESS: the block, processed in place (a mono effect: only x) */
    float y[OSFX_MAX_BLOCK];            /* PROCESS, chans 2: the right side, in place */
};

struct osfx_header {
    uint32_t magic;
    uint16_t format, abi;
    uint32_t file_size, crc;
    uint32_t code_size, data_size, bss_size;
    uint32_t entry;                     /* offset in code (Thumb: odd) */
    uint32_t nreloc;
    uint32_t stack, arena;              /* bytes */
    uint32_t cost;                      /* instructions per 32-sample block (tools/osfx.py bench), 0: not measured */
    uint32_t flags;
    uint8_t kind, nknobs, nlabels, reserved;
    char name[24];
    /* format 2 */
    char id[OSFX_ID_LEN];               /* zero-padded; see OSFX_ID_LEN */
    char author[16];                    /* zero-padded */
    uint16_t version;                   /* the module's own (1, 2, ...): a newer one replaces an older one */
    uint16_t reserved2;
    uint32_t reserved3;
};
struct osfx_knob {
    char name[16];
    float lo, hi, def;
    uint8_t unit, taper, nlabels, reserved;
};

#ifdef __cplusplus
static_assert(sizeof(osfx_header) == 128 && sizeof(osfx_knob) == 32, "osfx: file layout");
#endif

/* A module's number: how a preset stores it (a block's type value; exact in a float). The firmware's own types keep
 * their small numbers (0, 1, ...) in presets; every other module is OSFX_NUM_BASE and up: FNV-1a of the id. */
#define OSFX_NUM_BASE   0x800000u
static inline uint32_t osfx_number(const char *id)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < OSFX_ID_LEN && id[i]; i++) { h ^= (uint8_t)id[i]; h *= 16777619u; }
    return OSFX_NUM_BASE | (h & 0x7FFFFFu);
}
#endif
