/* Open Stomp NAM engine: runs a model's A2-Lite submodel (one WaveNet layer array, no gating,
 * LeakyReLU/ReLU, layer1x1, head conv), as converted by tools/nam2os.py. Mono, float, any block
 * size. Static memory only: weights and per-layer history live in fixed pools (no allocation).
 * Checked against open-stomp-lib's WaveNet (a port of NeuralAmpModelerCore) by harness/nam_check. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Same checks as nam_load without touching the running model: 0 = loadable. */
int nam_validate(const void *blob, size_t len);
/* 0 = ok; <0 = rejected (bad magic/version, too big for the pools, inconsistent sizes). */
int nam_load(const void *blob, size_t len);
/* Clear the history and run silence through it (NeuralAmpModelerCore's reset + prewarm). */
void nam_reset(void);
/* v73: clear the history only (no prewarm: cheap enough for the audio interrupt). After nam_rf() samples of input the
 * output is exactly the model's again (a WaveNet has no state beyond its receptive field). */
void nam_clear(void);
uint32_t nam_rf(void);             /* receptive field in samples, head included (0: no model) */
/* v73: the arena memory the loaded model leaves free (all of it with none loaded): the Light amp's state. A load
 * moves it, so whatever uses it is reloaded after nam_load. 8-byte aligned. */
float *nam_spare(uint32_t *nfloats);
void nam_unload(void);             /* no model: nam_process passes audio through */
void nam_process(const float *in, float *out, int n);
const char *nam_name(void);
int nam_loaded(void);
int nam_channels(void);
int nam_layers(void);
uint32_t nam_ring_floats(void);   /* history memory in use */

/* build 139: an engine per Amp (the functions above are engine 0's). Engine 1, the second Amp, has its memory in
 * OCRAM (slower than engine 0's DTCM). Each engine's calls as above; different engines may run at the same time
 * (the main loop loading one while the audio runs another). */
#define NAM_ENGINES 2
int nam_load_at(int e, const void *blob, size_t len);
void nam_reset_at(int e);
void nam_clear_at(int e);
uint32_t nam_rf_at(int e);
float *nam_spare_at(int e, uint32_t *nfloats);
void nam_unload_at(int e);
void nam_process_at(int e, const float *in, float *out, int n);
int nam_loaded_at(int e);

#ifdef __cplusplus
}
#endif
