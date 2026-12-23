/* Poly Drop: pitch shifter polifonico, de -12 a +12 semitonos, para Open Stomp (firmware/sdk).
 *
 *   tools/osfx.py run   poly_drop.h di.wav out.wav Shift=-2
 *   tools/osfx.py bench poly_drop.h Shift=+12
 *   tools/osfx.py build poly_drop.h
 *
 * Como funciona: un cabezal lee una linea de retardo a velocidad "ratio", asi que su retardo crece (grave) o
 * mengua (agudo). Antes de salirse del margen salta L muestras. L se elige por correlacion, para que la onda
 * de destino encaje con la actual, y se hace un fundido corto entre las dos posiciones. La busqueda se reparte
 * entre varios bloques para no disparar la carga de CPU en ninguno. */
#pragma once
#include "os/osfx.h"

static const char *const PD_SHIFT[] = {
    "-12", "-11", "-10", "-9", "-8", "-7", "-6", "-5", "-4", "-3", "-2", "-1", "0",
    "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10", "+11", "+12"};
static const char *const PD_MODE[] = {"Fast", "Normal", "Smooth"};

struct PolyDrop : os::Effect<PolyDrop> {
    static constexpr os::Info info = os::Info{"Poly Drop", os::Kind::Mod}.id("me.poly-drop").author("Inodael");

    os::Knob shift{"Shift", PD_SHIFT, 25, 11};                  /* por defecto -1 */
    os::Knob mix{"Mix", 0.0f, 1.0f, 1.0f, os::Unit::Percent};
    os::Knob mode{"Mode", PD_MODE, 3, 1};
    os::Knob level{"Level", -12.0f, 12.0f, 0.0f, os::Unit::dB};

    static constexpr int M = 128;          /* puntos de la correlacion (1 de cada 4: 512 muestras) */
    static constexpr int PER_BLOCK = 32;   /* candidatos evaluados por bloque */
    static constexpr float DMIN = 4.0f;

    enum State { IDLE, COARSE, FINE, READY };

    os::Ring line;
    float ratio = 1.0f, gain = 1.0f;
    float d = 600.0f, d_old = 600.0f;      /* retardo del cabezal y del que se esta apagando */
    float trig = 0.0f, rho = 1.0f, rho_fade = 1.0f;
    int fade = 0, fade_len = 384, lmin = 96, lmax = 1100;
    int semis = 100;                       /* (fuera de rango: fuerza el primer calculo) */
    int last_mode = -1;

    State state = IDLE;
    uint32_t p0 = 0;                       /* posicion absoluta del cabezal al empezar a buscar */
    int cand = 0, best = 0, fine_end = 0;
    float best_score = -1e30f, e0 = 0.0f;

    void init(os::Host &h) { line.init(h, 4096); }
    void reset() { line.clear(); d = d_old = 600.0f; fade = 0; state = IDLE; }

    void knobs_changed()
    {
        gain = os::db_to_gain(level);
        int s = shift.index() - 12, m = mode.index();
        if (s == semis && m == last_mode) return;
        semis = s;
        last_mode = m;
        state = IDLE;
        ratio = os::exp2((float)s / 12.0f);
        fade_len = m == 0 ? 240 : m == 1 ? 384 : 576;
        lmax = m == 0 ? 720 : m == 1 ? 1400 : 1800;
        lmin = 96;
        /* muestras que puede tardar la busqueda (+ un margen) */
        const float search = (float)(((lmax - lmin) / (4 * PER_BLOCK) + 3) * 32);
        if (ratio > 1.0f) {
            /* subiendo: el salto debe dar margen para buscar y fundir antes del siguiente */
            int need = (int)((ratio - 1.0f) * (search + (float)fade_len)) + 32;
            if (need > lmin) lmin = need;
            if (lmax < lmin + 600) lmax = lmin + 600;
            trig = DMIN + (ratio - 1.0f) * (search + (float)fade_len);
        } else {
            trig = (float)lmax + 8.0f;     /* bajando: salta hacia delante, L nunca supera el retardo */
        }
    }

    float at(uint32_t i) const { return line.b[i & line.mask]; }

    /* correlacion normalizada (con signo) entre el tramo que acaba en p0 y el que esta a L muestras */
    float score(int L, float &energy) const
    {
        uint32_t q = ratio > 1.0f ? p0 - (uint32_t)L : p0 + (uint32_t)L;
        float xy = 0.0f, yy = 1e-9f;
        for (int k = 0; k < M; k++) {
            float a = at(p0 - 4u * k), b = at(q - 4u * k);
            xy += a * b;
            yy += b * b;
        }
        energy = yy;
        return xy / os::sqrt(yy);
    }

    void try_lag(int L)
    {
        float en, sc = score(L, en);
        if (sc > best_score) {
            best_score = sc;
            best = L;
            rho = os::clamp(sc / os::sqrt(e0), 0.0f, 1.0f);
        }
    }

    void block()
    {
        if (ratio == 1.0f) return;
        bool up = ratio > 1.0f;
        if (state == IDLE && fade == 0 && (up ? d <= trig : d >= trig)) {
            p0 = line.w - (uint32_t)d;
            e0 = 1e-9f;
            for (int k = 0; k < M; k++) { float a = at(p0 - 4u * k); e0 += a * a; }
            cand = best = lmin;
            best_score = -1e30f;
            rho = 0.0f;
            state = COARSE;
        }
        if (state == COARSE) {
            for (int i = 0; i < PER_BLOCK && cand <= lmax; i++, cand += 4) try_lag(cand);
            if (cand > lmax) {
                cand = best - 3 < lmin ? lmin : best - 3;
                fine_end = best + 3 > lmax ? lmax : best + 3;
                state = FINE;
            }
        } else if (state == FINE) {
            for (; cand <= fine_end; cand++) try_lag(cand);
            state = READY;
        }
        if (state == READY) {
            d_old = d;
            d += up ? (float)best : -(float)best;
            if (d < DMIN) d = DMIN;
            rho_fade = rho;
            fade = fade_len;
            state = IDLE;
        }
    }

    static float limit(float v) { return v < 2.0f ? 2.0f : v > 4000.0f ? 4000.0f : v; }

    float sample(float x)
    {
        float g = ramp(mix), lv = gain;
        line.push(x);
        if (ratio == 1.0f) return x * lv;
        float step = 1.0f - ratio;
        d = limit(d + step);
        float wet = line.cubic(d);
        if (fade > 0) {
            d_old = limit(d_old + step);
            float b = (float)fade / (float)fade_len, a = 1.0f - b;       /* a entra, b sale */
            /* compensa la caida de volumen cuando las dos ondas no encajan del todo (acordes) */
            float comp = 1.0f / os::sqrt(1.0f - 2.0f * a * b * (1.0f - rho_fade));
            wet = (a * wet + b * line.cubic(d_old)) * comp;
            fade--;
        }
        return (x + (wet - x) * g) * lv;
    }
};
OS_EFFECT(PolyDrop)
