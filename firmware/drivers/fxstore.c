/* v77: installed effect modules and the registry (fxstore.h) */
#include "fxstore.h"
#include "flash.h"
#include "rt.h"

extern const uint8_t fxpack_z[];       /* tools/fxmods.py: the pack, compressed ("FXPZ"; or as it is: "FXPK") */
extern uint8_t fxpack_ram[];           /* (.sdram, the pack's size) where it is unpacked */
#define PACKZ_MAGIC 0x5A505846u        /* "FXPZ" */
static const uint8_t *fxpack;          /* the pack, unpacked (0 until pack(): none if it doesn't unpack) */

#define PACK_MAGIC 0x4B505846u                             /* "FXPK" */
#define REC_MAGIC  0x54535846u                             /* "FXST" */
#define HID_MAGIC  0x44485846u                             /* "FXHD" */
#define HID_MAX    64

struct fxstore_rec {                                       /* a place's first 64 bytes */
    uint32_t magic, size, crc, num;                        /* crc: the file's own (its header's) */
    char id[OSFX_ID_LEN];
    uint32_t reserved[6];
};
struct hidden {                                            /* place 0's first sector */
    uint32_t magic, n;
    char id[HID_MAX][OSFX_ID_LEN];
    uint32_t crc;                                          /* of everything before it */
};

static __attribute__((section(".sdram"), aligned(8))) struct fxreg R[FXREG_MAX];
static __attribute__((section(".sdram"), aligned(8))) struct hidden H;
static int nreg, used;
static uint32_t gen = 1;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* tools/fxmods.py lz(): LZ4's block format. n bytes out of the zn in s, or 0 */
static uint32_t unlz(const uint8_t *s, uint32_t zn, uint8_t *d, uint32_t n)
{
    const uint8_t *e = s + zn;
    uint32_t o = 0, b;
    while (o < n && s < e) {
        uint32_t t = *s++, l = t >> 4, m = t & 15u;
        if (l == 15) do { if (s >= e) return 0; b = *s++; l += b; } while (b == 255);
        if (l > n - o || l > (uint32_t)(e - s)) return 0;
        while (l--) d[o++] = *s++;
        if (o >= n) break;
        if (e - s < 2) return 0;
        uint32_t off = s[0] | (uint32_t)s[1] << 8;
        s += 2;
        if (m == 15) do { if (s >= e) return 0; b = *s++; m += b; } while (b == 255);
        m += 4;
        if (!off || off > o || m > n - o) return 0;
        while (m--) { d[o] = d[o - off]; o++; }
    }
    return o == n ? n : 0;
}
static void pack(void)                 /* once (the first registry build, at start-up) */
{
    if (fxpack) return;
    if (rd32(fxpack_z) == PACK_MAGIC) { fxpack = fxpack_z; return; }     /* (as it is: the QEMU DSP check) */
    if (rd32(fxpack_z) != PACKZ_MAGIC) return;
    uint32_t n = rd32(fxpack_z + 4), crc = rd32(fxpack_z + 8), zn = rd32(fxpack_z + 12);
    if (unlz(fxpack_z + 16, zn, fxpack_ram, n) == n && crc32_image(fxpack_ram, n, CRC_NO_SKIP) == crc &&
        rd32(fxpack_ram) == PACK_MAGIC) fxpack = fxpack_ram;
}
static uint32_t place_off(int p) { return FXSTORE_BASE + (uint32_t)p * FXSTORE_PLACE; }
static int kind_of(uint8_t k) { static const uint8_t t[5] = {1, 5, 6, 7, 1}; return k < 5 ? t[k] : 0; }   /* osfx.py KINDS */
static void cpy(char *d, const char *s, int n) { int i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; d[i] = 0; }
static int same(const char *a, const char *b) { for (int i = 0; i < OSFX_ID_LEN; i++) { if (a[i] != b[i]) return 0; if (!a[i]) return 1; } return 1; }

int fxreg_count(void) { return nreg; }
const struct fxreg *fxreg_at(int i) { return i >= 0 && i < nreg ? &R[i] : 0; }
uint32_t fxreg_gen(void) { return gen; }
int fxstore_used(void) { return used; }

static int id_ok(const char *id)
{
    int i = 0;
    for (; i < OSFX_ID_LEN && id[i]; i++) {
        char c = id[i];
        int al = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
        if (!al && (i == 0 || (c != '.' && c != '_' && c != '-'))) return 0;
    }
    return i > 0;
}

/* an entry from a file's header and knobs (f: the file's start, in RAM or the pack) */
static void fill(struct fxreg *r, const uint8_t *f, uint32_t size)
{
    const struct osfx_header *h = (const struct osfx_header *)f;
    r->kind = (uint8_t)kind_of(h->kind);
    r->nknobs = h->nknobs > OSFX_MAX_KNOBS ? OSFX_MAX_KNOBS : h->nknobs;
    r->nlabels = h->nlabels > FXREG_LABELS ? FXREG_LABELS : h->nlabels;
    r->flags = h->flags; r->size = size; r->cost = h->cost;
    cpy(r->name, h->name, 24);
    if (h->format >= 2) { cpy(r->id, h->id, OSFX_ID_LEN); cpy(r->author, h->author, 16); r->version = h->version; }
    else { r->id[0] = r->author[0] = 0; r->version = 0; }
    r->num = r->id[0] ? osfx_number(r->id) : 0;
    const uint8_t *k = f + (h->format >= 2 ? sizeof(struct osfx_header) : 80u);   /* (format 1: an 80-byte header) */
    int left = h->nlabels;
    for (int i = 0; i < r->nknobs; i++) {
        __builtin_memcpy(&r->knob[i], k + 32u * (uint32_t)i, 32);
        r->knob[i].name[15] = 0;
        if (r->knob[i].nlabels > left) r->knob[i].nlabels = (uint8_t)left;   /* (labels it doesn't have: none) */
        left -= r->knob[i].nlabels;
    }
    const uint8_t *l = k + 32u * h->nknobs;
    for (int i = 0; i < r->nlabels; i++) { cpy(r->label[i], (const char *)l + 12 * i, 11); }
}

static int hidden(const char *id)
{
    for (uint32_t i = 0; i < H.n && i < HID_MAX; i++) if (same(H.id[i], id)) return 1;
    return 0;
}
static void read_hidden(void)
{
    H.n = 0;
    if (flash_read(FXSTORE_BASE, &H, sizeof H) || H.magic != HID_MAGIC || H.n > HID_MAX ||
        crc32_image((const uint8_t *)&H, (uint32_t)((const uint8_t *)&H.crc - (const uint8_t *)&H), CRC_NO_SKIP) != H.crc)
        { H.magic = HID_MAGIC; H.n = 0; }
}
static const char *write_hidden(void)
{
    H.magic = HID_MAGIC;
    H.crc = crc32_image((const uint8_t *)&H, (uint32_t)((const uint8_t *)&H.crc - (const uint8_t *)&H), CRC_NO_SKIP);
    if (flash_erase_4k(FXSTORE_BASE)) return "flash";
    if (H.n && flash_program(FXSTORE_BASE, &H, sizeof H)) return "flash";
    return 0;
}

static __attribute__((section(".ocram"), aligned(8))) uint8_t head[sizeof(struct osfx_header) + 32u * OSFX_MAX_KNOBS +
                                                                 12u * FXREG_LABELS];
int fxreg_build(void)
{
    nreg = 0; used = 0;
    read_hidden();
    pack();
    if (fxpack && rd32(fxpack) == PACK_MAGIC) {                      /* the factory modules, in the pack's order */
        uint32_t n = rd32(fxpack + 4);
        for (uint32_t i = 0; i < n && i < 64u && nreg < FXREG_MAX; i++) {
            const uint8_t *e = fxpack + 8 + 12u * i;
            struct fxreg *r = &R[nreg];
            fill(r, fxpack + rd32(e + 4), rd32(e + 8));
            r->kind = e[0];                                /* (the pack's own: the engine's kind) */
            r->val = e[1];
            r->at = (uint8_t)i;
            r->where = r->id[0] && hidden(r->id) ? FXR_HIDDEN : FXR_FACTORY;
            nreg++;
        }
    }
    int nf = nreg;
    for (int p = 1; p <= FXSTORE_PLACES && nreg < FXREG_MAX; p++) {
        struct fxstore_rec rec;
        if (flash_read(place_off(p), &rec, sizeof rec) || rec.magic != REC_MAGIC || rec.size > FXSTORE_FILE_MAX ||
            rec.size < sizeof(struct osfx_header)) continue;
        uint32_t want = rec.size < sizeof head ? rec.size : (uint32_t)sizeof head;
        if (flash_read(place_off(p) + 64u, head, want) || rd32(head) != OSFX_MAGIC) continue;
        used++;
        struct fxreg *r = &R[nreg];
        fill(r, head, rec.size);
        if (!r->kind || !r->id[0]) continue;
        r->where = FXR_INSTALLED;
        r->at = (uint8_t)p;
        r->val = (int32_t)r->num;
        for (int i = 0; i < nf; i++)                       /* a factory module's id: it replaces that one */
            if (same(R[i].id, r->id) && R[i].kind == r->kind) { r->val = R[i].val; R[i].where = FXR_REPLACED; }
        nreg++;
    }
    gen++;
    return nreg;
}

static const struct fxreg *lookup(int kind, int32_t val, int also_hidden)
{
    for (int pass = 0; pass < 2; pass++)                   /* (an installed one first: it may replace a factory one) */
        for (int i = 0; i < nreg; i++) {
            const struct fxreg *r = &R[i];
            if (r->kind != kind || (pass == 0) != (r->where == FXR_INSTALLED)) continue;
            if (r->val != val && !(val >= (int32_t)OSFX_NUM_BASE && r->num == (uint32_t)val)) continue;
            if (r->where == FXR_REPLACED) continue;
            if (r->where == FXR_HIDDEN && !also_hidden) continue;
            return r;
        }
    return 0;
}
const struct fxreg *fxreg_find(int kind, int32_t val) { return lookup(kind, val, 1); }
const struct fxreg *fxreg_play(int kind, int32_t val, const uint8_t **file, uint32_t *flash_off)
{
    const struct fxreg *r = lookup(kind, val, 0);
    *file = 0; *flash_off = 0;
    if (!r) return 0;
    if (r->where == FXR_INSTALLED) *flash_off = place_off(r->at) + 64u;
    else *file = fxpack + rd32(fxpack + 8 + 12u * r->at + 4);
    return r;
}
const char *fxreg_knob_label(const struct fxreg *r, int knob, int i)
{
    if (!r || knob < 0 || knob >= r->nknobs) return "?";
    int first = 0;                                         /* labels: the list knobs', in knob order */
    for (int k = 0; k < knob; k++) first += r->knob[k].nlabels;
    int j = first + i;
    return i >= 0 && i < r->knob[knob].nlabels && j < r->nlabels ? r->label[j] : "?";
}

/* ---- installing ------------------------------------------------------------------------------------------------ */
static int place_of(const char *id)
{
    for (int i = 0; i < nreg; i++) if (R[i].where == FXR_INSTALLED && same(R[i].id, id)) return R[i].at;
    return 0;
}
static int free_place(void)
{
    for (int p = 1; p <= FXSTORE_PLACES; p++) {
        struct fxstore_rec rec;
        if (!flash_read(place_off(p), &rec, sizeof rec) && rec.magic != REC_MAGIC) return p;
    }
    return 0;
}
static int same_flash(uint32_t off, const uint8_t *d, uint32_t len)
{
    uint8_t b[256];
    for (uint32_t k = 0; k < len; k += sizeof b) {
        uint32_t n = len - k < sizeof b ? len - k : (uint32_t)sizeof b;
        if (flash_read(off + k, b, n)) return 0;
        for (uint32_t i = 0; i < n; i++) if (b[i] != d[k + i]) return 0;
    }
    return 1;
}

const char *fxstore_put(const uint8_t *f, uint32_t len, const struct fxreg **got)
{
    const struct osfx_header *h = (const struct osfx_header *)f;
    *got = 0;
    if (len < sizeof *h || h->magic != OSFX_MAGIC) return "not a module";
    if (h->format != OSFX_FORMAT || h->abi != OSFX_ABI) return h->format > OSFX_FORMAT || h->abi > OSFX_ABI ?
        "made for newer firmware" : "made for older firmware";
    if (h->file_size != len) return "length";
    if (len > FXSTORE_FILE_MAX) return "too big";
    if (crc32_image(f, len, 12) != h->crc) return "damaged";
    uint32_t o = (uint32_t)sizeof *h + 32u * h->nknobs + 12u * h->nlabels;
    if (h->nknobs > OSFX_MAX_KNOBS || !kind_of(h->kind) || o + h->code_size + h->data_size + 4u * h->nreloc != len ||
        h->stack < 256u || !(h->entry & 1u) || h->entry >= h->code_size) return "damaged";
    uint32_t nl = 0;                                       /* (the list knobs' labels: as many as there are) */
    for (int i = 0; i < h->nknobs; i++) nl += f[sizeof *h + 32u * (uint32_t)i + 30];
    if (nl != h->nlabels) return "damaged";
    char id[OSFX_ID_LEN + 1];
    cpy(id, h->id, OSFX_ID_LEN);
    if (!id_ok(id)) return "bad id";
    int kind = kind_of(h->kind);
    if (h->code_size > fxmods_code_size()) return "code too big";
    uint32_t need = ((((h->stack + (uint32_t)sizeof(struct osfx_call)) + 63u) & ~63u) + h->data_size + h->bss_size + 63u) & ~63u;
    if (need + h->arena > fxmods_ram_room(kind)) return "needs too much memory";
    uint32_t num = osfx_number(id);
    for (int i = 0; i < nreg; i++)                         /* (two ids, one number: refused) */
        if (R[i].num == num && !same(R[i].id, id)) return "id clash";
    for (int i = 0; i < nreg; i++)
        if (same(R[i].id, id) && R[i].kind != kind) return "id taken by another kind";
    int old = place_of(id), p = free_place();
    if (!p) return "full";
    uint32_t a = place_off(p);
    struct fxstore_rec rec = {REC_MAGIC, len, h->crc, num, {0}, {0}};
    for (int i = 0; i < OSFX_ID_LEN && id[i]; i++) rec.id[i] = id[i];
    for (uint32_t s = 0; s < 64u + len; s += 4096u) if (flash_erase_4k(a + s)) return "flash";
    if (flash_program(a + 64u, f, len) || !same_flash(a + 64u, f, len)) return "flash";
    if (flash_program(a, &rec, sizeof rec) || !same_flash(a, (const uint8_t *)&rec, sizeof rec)) return "flash";
    if (old && flash_erase_4k(place_off(old))) return "flash";   /* (the new one is in: the old goes) */
    fxreg_build();
    for (int i = 0; i < nreg; i++) if (R[i].where == FXR_INSTALLED && R[i].at == p) *got = &R[i];
    return 0;
}

const char *fxstore_del(uint32_t num)
{
    for (int i = 0; i < nreg; i++) {
        const struct fxreg *r = &R[i];
        if (r->num != num) continue;
        if (r->where == FXR_INSTALLED) {
            if (flash_erase_4k(place_off(r->at))) return "flash";
        } else if (r->where == FXR_FACTORY) {
            if (H.n >= HID_MAX) return "full";
            for (int j = 0; j < OSFX_ID_LEN; j++) H.id[H.n][j] = r->id[j];
            H.n++;
            const char *e = write_hidden();
            if (e) return e;
        } else continue;                                   /* (hidden or replaced already: the installed one) */
        fxreg_build();
        return 0;
    }
    return "no such module";
}

const char *fxstore_restore(uint32_t num)
{
    if (num) {                                             /* one hidden factory module */
        const struct fxreg *r = 0;
        for (int i = 0; i < nreg && !r; i++) if (R[i].num == num && R[i].where == FXR_HIDDEN) r = &R[i];
        if (!r) return "no such module";
        uint32_t k = 0;
        for (uint32_t j = 0; j < H.n; j++)
            if (!same(H.id[j], r->id)) { if (k != j) __builtin_memcpy(H.id[k], H.id[j], OSFX_ID_LEN); k++; }
        H.n = k;
    } else {
        if (!H.n) return 0;
        H.n = 0;
    }
    const char *e = write_hidden();
    fxreg_build();
    return e;
}
