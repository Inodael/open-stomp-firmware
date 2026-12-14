/* Audio bring-up for the Dual Stomp family. Every register value mirrors the running stock app
 * (read-only snapshot logs/regs-stock-audio.txt, analysis/audio.md):
 *   PLL4 (audio): 24 MHz x (32 + 7644/10000) = 786.3456 MHz, post-div /1
 *   SAI1 clock root: PLL4 / 4 / 16 = 12.288 MHz MCLK (output on the SAI1_MCLK pin)
 *   SAI1: master, BCLK = MCLK/4 = 3.072 MHz, I2S 2 x 32-bit, 48 kHz. RX synchronous to TX.
 *   SAI3: slave on the same bus, RX synchronous to TX.
 *   FIFO watermark 16, request + error interrupts; samples are signed Q31.
 * Pins are already routed by the boot program. */
#include "audio.h"
#include "rt.h"

#define PLL_AUDIO       REG32(0x400D8070u)
#define PLL_AUDIO_NUM   REG32(0x400D8080u)
#define PLL_AUDIO_DENOM REG32(0x400D8090u)
#define MISC2_CLR       REG32(0x400D8178u)
#define CCM_CSCMR1      REG32(0x400FC01Cu)
#define CCM_CS1CDR      REG32(0x400FC028u)
#define CCM_CCGR5       REG32(0x400FC07Cu)
#define IOMUXC_GPR1     REG32(0x400AC004u)
#define NVIC_ISER1      REG32(0xE000E104u)
#define NVIC_ISPR1      REG32(0xE000E204u)
#define NVIC_IPR(n)     (*(volatile uint8_t *)(0xE000E400u + (n)))
#define IRQ_DSP         41u        /* GPR_IRQ: used as a software interrupt */
#define IRQ_SAI1        56u
#define IRQ_SAI3_RX     58u
#define IRQ_SAI3_TX     59u

#define SAI1 0x40384000u
#define SAI3 0x4038C000u
#define TCSR(b) REG32((b) + 0x08)
#define TCR1(b) REG32((b) + 0x0C)
#define TCR2(b) REG32((b) + 0x10)
#define TCR3(b) REG32((b) + 0x14)
#define TCR4(b) REG32((b) + 0x18)
#define TCR5(b) REG32((b) + 0x1C)
#define TDR0(b) REG32((b) + 0x20)
#define TMR(b)  REG32((b) + 0x60)
#define RCSR(b) REG32((b) + 0x88)
#define RCR1(b) REG32((b) + 0x8C)
#define RCR2(b) REG32((b) + 0x90)
#define RCR3(b) REG32((b) + 0x94)
#define RCR4(b) REG32((b) + 0x98)
#define RCR5(b) REG32((b) + 0x9C)
#define RDR0(b) REG32((b) + 0xA0)
#define RMR(b)  REG32((b) + 0xE0)

#define CSR_E    (1u << 31)   /* TE / RE */
#define CSR_BCE  (1u << 28)
#define CSR_FR   (1u << 25)
#define CSR_SR   (1u << 24)
#define CSR_W1C  ((1u << 20) | (1u << 19) | (1u << 18))   /* WSF SEF FEF */
#define CSR_FEF  (1u << 18)
#define CSR_FRF  (1u << 16)
#define CSR_FEIE (1u << 10)
#define CSR_FRIE (1u << 8)
#define WATERMARK 16u

static volatile struct audio_stats st;

/* ---- rings ------------------------------------------------------------------------------- */
#define IN_RING  256u
#define OUT_RING 256u
static int32_t in_ring[IN_RING];
static volatile uint32_t in_wr, in_rd;
static int32_t out_ring[OUT_RING], out_ring_r[OUT_RING];   /* left (all L slots), right (all R slots) */
static volatile uint32_t out_wr, out_rd[2];
static uint32_t block = 32;
/* v48c: SAI3's inputs (the second codec: the Bluetooth module's audio) for the processor, a block at a time
 * (audio_aux). Same clock as SAI1, so no drift: a reader kept ~16 frames behind, put back if it strays. */
#define AUX_RING 256u
static int32_t aux_ring[AUX_RING][2];
static volatile uint32_t aux_wr;
static uint32_t aux_rd;
static float faux_l[AUDIO_BLOCK_MAX], faux_r[AUDIO_BLOCK_MAX];
void audio_aux(const float **l, const float **r) { *l = faux_l; *r = faux_r; }

/* ---- built-in monitor processor (used by v2..v4) ------------------------------------------ */
static volatile int mon = -1;
static volatile float gain = 0.0f;
static float mon_g, dc_x1, dc_y1;
#define DC_R 0.99869f
#define GAIN_SLEW (1.0f / 480.0f)

void audio_monitor(int ch) { mon = ch; }
void audio_set_gain(float g) { gain = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g; }

static void monitor_proc(const float *in, float *out, int n)
{
    float g = mon_g, t = mon == 0 ? gain : 0.0f;
    for (int i = 0; i < n; i++) {
        float y = in[i] - dc_x1 + DC_R * dc_y1;
        dc_x1 = in[i]; dc_y1 = y;
        g += (t - g) * GAIN_SLEW;
        out[i] = y * g;
    }
    mon_g = g;
}

static volatile audio_proc_fn proc = monitor_proc;
static volatile audio_proc2_fn proc2;
void audio_set_processor(audio_proc_fn fn) { proc = fn ? fn : monitor_proc; proc2 = 0; }
void audio_set_processor2(audio_proc2_fn fn) { proc2 = fn; }
static void (*volatile tick)(void);
static volatile int paused;
void audio_dsp_pause(int on) { paused = on; }
void audio_set_tick(void (*fn)(void)) { tick = fn; }

static int pll_init(void)
{
    PLL_AUDIO = (PLL_AUDIO & ~(3u << 14)) | (1u << 16);        /* bypass on the 24 MHz ref */
    PLL_AUDIO_NUM = 7644u;
    PLL_AUDIO_DENOM = 10000u;
    MISC2_CLR = (1u << 15) | (1u << 23);                       /* AUDIO_DIV = /1 */
    uint32_t v = PLL_AUDIO & ~(0x7Fu | (1u << 12) | (3u << 19)); /* DIV, POWERDOWN, POST_DIV */
    PLL_AUDIO = v | 32u | (1u << 13) | (2u << 19);              /* DIV 32, ENABLE, POST_DIV /1 */
    for (uint32_t t = 0; !(PLL_AUDIO & (1u << 31)); t++)        /* LOCK */
        if (t > 10000000u) return 1;
    PLL_AUDIO &= ~(1u << 16);                                   /* leave bypass */
    return 0;
}

static void clocks_init(void)
{
    CCM_CCGR5 &= ~(3u << 18);                                   /* gate SAI1 while switching */
    CCM_CSCMR1 = (CCM_CSCMR1 & ~(3u << 10)) | (2u << 10);       /* SAI1 root = PLL4 */
    CCM_CS1CDR = (CCM_CS1CDR & ~((7u << 6) | 0x3Fu)) | (3u << 6) | 15u;   /* /4, /16 */
    CCM_CCGR5 |= (3u << 18) | (3u << 22);                       /* SAI1, SAI3 clocks on */
    IOMUXC_GPR1 = (IOMUXC_GPR1 & ~(7u | (1u << 21))) | (1u << 19);  /* MCLK1 = root, SAI1 MCLK out */
}

static void sai_setup(uint32_t b, uint32_t tcr2, uint32_t rcr2, uint32_t cr4)
{
    TCSR(b) = 0;
    RCSR(b) = 0;
    for (uint32_t t = 0; ((TCSR(b) | RCSR(b)) & CSR_E) && t < 1000000u; t++) { }
    TCSR(b) = CSR_SR; TCSR(b) = 0;
    RCSR(b) = CSR_SR; RCSR(b) = 0;
    TCR1(b) = WATERMARK; TCR2(b) = tcr2; TCR3(b) = 1u << 16; TCR4(b) = cr4; TCR5(b) = 0x1F1F1F00u;
    TMR(b) = 0;
    RCR1(b) = WATERMARK; RCR2(b) = rcr2; RCR3(b) = 1u << 16; RCR4(b) = cr4; RCR5(b) = 0x1F1F1F00u;
    RMR(b) = 0;
    TCSR(b) = CSR_FR;
    RCSR(b) = CSR_FR;
    for (int i = 0; i < 32; i++) TDR0(b) = 0;                  /* start with a full FIFO of silence */
}

int audio_init(void)
{
    if (pll_init()) return 1;
    clocks_init();
    sai_setup(SAI1, 0x07000001u, 0x47000001u, 0x00011F1Bu);    /* master: BCLK/FS generated */
    sai_setup(SAI3, 0x06000001u, 0x46000001u, 0x00011F1Au);    /* slave: BCLK/FS from the bus */
    return 0;
}

void audio_start_block(int b)
{
    block = (b < 8 || b > AUDIO_BLOCK_MAX) ? 32u : (uint32_t)(b & ~7);
    /* Output pre-roll: TX starts block + 16 frames behind the DSP, so it never drains between
     * blocks. Latency ~ 2 x block + 16 frames + FIFO. */
    in_wr = in_rd = 0;
    out_rd[0] = out_rd[1] = 0;
    out_wr = block + 16u;
    NVIC_IPR(IRQ_SAI1) = 0x40; NVIC_IPR(IRQ_SAI3_RX) = 0x40; NVIC_IPR(IRQ_SAI3_TX) = 0x40;
    NVIC_IPR(IRQ_DSP) = 0xC0;
    /* Slave first, then the master, whose transmitter starts the clocks. */
    RCSR(SAI3) = CSR_E | CSR_BCE | CSR_FRIE | CSR_FEIE;
    TCSR(SAI3) = CSR_E | CSR_BCE | CSR_FRIE | CSR_FEIE;
    RCSR(SAI1) = CSR_E | CSR_BCE | CSR_FRIE | CSR_FEIE;
    TCSR(SAI1) = CSR_E | CSR_BCE | CSR_FRIE | CSR_FEIE;
    NVIC_ISER1 = (1u << (IRQ_SAI1 - 32)) | (1u << (IRQ_SAI3_RX - 32)) | (1u << (IRQ_SAI3_TX - 32)) |
                 (1u << (IRQ_DSP - 32));
}

static inline uint32_t mag(uint32_t v) { return (v & 0x80000000u) ? (uint32_t)(-(int32_t)v) : v; }

static void rx(uint32_t b, int s)
{
    uint32_t r = RCSR(b);
    if (r & CSR_FEF) { RCSR(b) = (r & ~CSR_W1C) | CSR_FEF; st.errors[s]++; }
    if (r & CSR_FRF) {
        uint32_t pl = st.peak[2 * s], pr = st.peak[2 * s + 1], w = in_wr, wa = aux_wr;
        for (unsigned i = 0; i < WATERMARK / 2; i++) {
            uint32_t l = RDR0(b), rr = RDR0(b);
            if (s == 0) in_ring[w++ & (IN_RING - 1)] = (int32_t)l;
            else { aux_ring[wa & (AUX_RING - 1)][0] = (int32_t)l; aux_ring[wa & (AUX_RING - 1)][1] = (int32_t)rr; wa++; }
            l = mag(l); rr = mag(rr);
            if (l > pl) pl = l;
            if (rr > pr) pr = rr;
        }
        st.peak[2 * s] = pl;
        st.peak[2 * s + 1] = pr;
        st.frames[s] += WATERMARK / 2;
        if (s) aux_wr = wa;
        if (s == 0) {
            in_wr = w;
            if (w - in_rd >= block) NVIC_ISPR1 = 1u << (IRQ_DSP - 32);
        }
    }
}

static void tx(uint32_t b, int s)
{
    uint32_t t = TCSR(b);
    if (t & CSR_FEF) { TCSR(b) = (t & ~CSR_W1C) | CSR_FEF; st.errors[s]++; }
    if (t & CSR_FRF) {
        uint32_t r = out_rd[s], w = out_wr;
        if (w - r > OUT_RING - WATERMARK) r = w - (block + 16u);   /* fell far behind: resync */
        for (unsigned i = 0; i < WATERMARK / 2; i++) {
            int32_t v = 0, vr = 0;
            if (r != w) { v = out_ring[r & (OUT_RING - 1)]; vr = out_ring_r[r & (OUT_RING - 1)]; r++; }
            else st.starved[s]++;
            TDR0(b) = (uint32_t)v;
            TDR0(b) = (uint32_t)vr;
        }
        out_rd[s] = r;
    }
}

static void (*volatile watch)(const uint32_t *frame, uint32_t exc_return);
void audio_set_watch(void (*fn)(const uint32_t *frame, uint32_t exc_return)) { watch = fn; }
/* frame: the stacked registers of whatever SAI1 interrupted (MSP at entry; this app uses only MSP) */
__attribute__((used)) static void sai1_irq(const uint32_t *frame, uint32_t exc_return)
{
    rx(SAI1, 0);
    tx(SAI1, 0);
    if (watch) watch(frame, exc_return);
}
__attribute__((naked)) void SAI1_IRQHandler(void)
{
    __asm volatile("tst lr, #4\n"                       /* v75: the frame of what it interrupted: a module runs on PSP */
                   "ite eq\n"
                   "mrseq r0, msp\n"
                   "mrsne r0, psp\n"
                   "mov r1, lr\n"
                   "b sai1_irq\n");
}
void SAI3_RX_IRQHandler(void) { rx(SAI3, 1); }
void SAI3_TX_IRQHandler(void) { tx(SAI3, 1); }

/* ---- DSP interrupt ---------------------------------------------------------------------- */
static float fin[AUDIO_BLOCK_MAX], fout[AUDIO_BLOCK_MAX], fout_r[AUDIO_BLOCK_MAX];

static inline int32_t to_q31(float x)
{
    float v = x * 2147483648.0f;
    if (v >= 2147483520.0f) return 2147483520;              /* largest float below 2^31 */
    if (v <= -2147483648.0f) return (int32_t)0x80000000;
    return (int32_t)v;
}

static uint32_t shed, fade_in;                         /* overload: silent blocks left; fade the next one in */
static uint32_t irq_exit;                              /* v59g: when the DSP interrupt last finished (cycles) */
static volatile uint32_t shed_req;                     /* issue #49: audio_shed() asked for a rest */
static volatile uint32_t busy, run_t0, running;        /* audio_busy_cycles(): the finished runs; the one going on */

void audio_shed(void) { shed_req = 1; }

uint32_t audio_busy_cycles(void)                       /* (from the SAI1 interrupt, which the DSP's can't interrupt) */
{
    return busy + (running ? DWT_CYCCNT - run_t0 : 0u);
}

static void overload(uint32_t t0)                      /* a rest: AUDIO_SHED_MS of silence without the processor */
{
    st.overloads++;
    st.ovl_gap = t0 - irq_exit; st.ovl_cyc = st.dsp_cycles;
    shed = AUDIO_SHED_MS * 48u / block;
}

void GPR_IRQ_IRQHandler(void)
{
    uint32_t t0 = DWT_CYCCNT;
    run_t0 = t0; running = 1;
    while (in_wr - in_rd >= block) {
        uint32_t backlog = in_wr - in_rd, tb = DWT_CYCCNT;
        if (backlog > AUDIO_OVL_BLOCKS * block) {          /* the processor can't keep up: drop, then rest */
            overload(t0);
            in_rd = in_wr - backlog % block;               /* whole blocks dropped, the partial one stays */
            continue;
        }
        if (shed_req) {                                    /* issue #49: keeping up, but the main loop starved */
            shed_req = 0;
            if (!shed) { overload(t0); st.ovl_starved++; }
        }
        if (backlog > 2 * block) st.late++;
        uint32_t r = in_rd;
        for (uint32_t i = 0; i < block; i++) fin[i] = (float)in_ring[(r + i) & (IN_RING - 1)] * (1.0f / 2147483648.0f);
        in_rd = r + block;
        uint32_t aw = aux_wr, ar = aux_rd;
        if (aw - ar < block + 4u || aw - ar > block + 48u) ar = aw - block - 16u;   /* (SAI3 interrupts ±8 frames) */
        for (uint32_t i = 0; i < block; i++) {
            faux_l[i] = (float)aux_ring[(ar + i) & (AUX_RING - 1)][0] * (1.0f / 2147483648.0f);
            faux_r[i] = (float)aux_ring[(ar + i) & (AUX_RING - 1)][1] * (1.0f / 2147483648.0f);
        }
        aux_rd = ar + block;
        audio_proc2_fn p2 = proc2;
        if (paused || shed) {
            for (uint32_t i = 0; i < block; i++) fout[i] = fout_r[i] = 0.0f;
            if (shed && --shed == 0) fade_in = 1;
        } else {
            if (p2) p2(fin, fout, fout_r, (int)block);
            else { proc(fin, fout, (int)block); for (uint32_t i = 0; i < block; i++) fout_r[i] = fout[i]; }
            if (fade_in) {                                 /* the first block back from an overload: no click */
                for (uint32_t i = 0; i < block; i++) { float g = (float)(i + 1) / (float)block; fout[i] *= g; fout_r[i] *= g; }
                fade_in = 0;
            }
        }
        uint32_t w = out_wr, op = st.out_peak;
        for (uint32_t i = 0; i < block; i++) {
            int32_t v = to_q31(fout[i]), vr = to_q31(fout_r[i]);
            out_ring[(w + i) & (OUT_RING - 1)] = v;
            out_ring_r[(w + i) & (OUT_RING - 1)] = vr;
            uint32_t m = mag((uint32_t)v), mr = mag((uint32_t)vr);
            if (m > op) op = m;
            if (mr > op) op = mr;
        }
        st.out_peak = op;
        out_wr = w + block;
        st.blocks++;
        uint32_t c = DWT_CYCCNT - tb;                      /* (issue #49: per block; an interrupt may run many) */
        st.dsp_cycles = c;
        if (c > st.dsp_cycles_max) st.dsp_cycles_max = c;
    }
    irq_exit = DWT_CYCCNT;
    running = 0;                                           /* (first: the SAI1 interrupt may come between) */
    busy += irq_exit - t0;
    if (tick) tick();
}

void audio_take(struct audio_stats *out)
{
    __asm volatile("cpsid i" ::: "memory");
    *out = *(struct audio_stats *)&st;
    for (int i = 0; i < AUDIO_CH; i++) st.peak[i] = 0;
    st.out_peak = 0;
    st.dsp_cycles_max = 0;
    __asm volatile("cpsie i" ::: "memory");
}

void audio_take_counters(struct audio_stats *out)
{
    __asm volatile("cpsid i" ::: "memory");
    *out = *(struct audio_stats *)&st;
    __asm volatile("cpsie i" ::: "memory");
}
