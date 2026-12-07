#include "mixer.h"
#include <string.h>

#define MUSIC_GAIN    0.35f   /* igual que MUSIC_GAIN de la pagina */
#define MUSIC_FADEIN  1.5f    /* segundos */
#define SECRET_FX_OFF 0.3f    /* la pagina calla los efectos en 0.3 s al entrar en la escena secreta */
#define SECRET_MUS_OFF 0.5f   /* ...y la musica en 0.5 s */

typedef struct {
    const int16_t *d;
    uint32_t n;
    volatile uint32_t pos;
    volatile int on;
} Voice;

typedef struct { const int16_t *d; uint32_t n; } Clip;
typedef struct { const uint8_t *d; uint32_t n; } Clip8;     /* mu-law */

static Clip sfx[SFX_COUNT];
static Clip8 music, secret;
static Clip8 music_hd, secret_hd;                   /* estereo 44100 Hz: 2 bytes por trama */
static volatile int hd_on;
static float mvol = 1.0f, fvol = 1.0f;              /* volumenes del jugador (opciones) */
static int16_t ulaw_tab[256];
static int ulaw_ready, mixer_started;

static void build_ulaw(void)
{
    for (int i = 0; i < 256; i++) {                          /* G.711 mu-law -> PCM de 16 bits */
        int u = ~i & 0xFF;
        int t = ((u & 0x0F) << 3) + 0x84;
        t <<= (u & 0x70) >> 4;
        ulaw_tab[i] = (int16_t)((u & 0x80) ? (0x84 - t) : (t - 0x84));
    }
    ulaw_ready = 1;
}
static Voice voices[MIX_VOICES];
static uint32_t next_steal;

static volatile int music_on, secret_on, secret_silenced;
static uint32_t music_pos, secret_pos;
static float mgain, fxgain, sgain = 1.0f;      /* ganancias actuales */
static float mtarget, fxtarget = 1.0f;         /* ganancias objetivo */
static float mstep, fxstep;                    /* incremento por muestra */
static float last_f;                            /* para interpolar 22 k -> 44 k */
static uint64_t rendered;

static inline void barrier(void) { __sync_synchronize(); }

void mixer_init(void)
{
    mixer_started = 1;
    if (!ulaw_ready) build_ulaw();
    memset(sfx, 0, sizeof sfx);
    memset(voices, 0, sizeof voices);
    memset(&music, 0, sizeof music);
    memset(&secret, 0, sizeof secret);
    memset(&music_hd, 0, sizeof music_hd);
    memset(&secret_hd, 0, sizeof secret_hd);
    hd_on = 0;
    music_on = secret_on = secret_silenced = 0;
    music_pos = secret_pos = 0;
    mgain = 0; mtarget = 0; mstep = 0;
    fxgain = fxtarget = 1.0f; fxstep = 0;
    sgain = 1.0f; last_f = 0; rendered = 0; next_steal = 0;
}

void mixer_ensure_init(void) { if (!mixer_started) mixer_init(); }

void mixer_set_sfx(int id, const int16_t *pcm, uint32_t n) { sfx[id].d = pcm; sfx[id].n = n; }
void mixer_set_music(const uint8_t *u, uint32_t n)         { music.n = 0; music.d = u; music.n = n; }
void mixer_set_secret(const uint8_t *u, uint32_t n)        { secret.n = 0; secret.d = u; secret.n = n; }

void mixer_set_music_hd(const uint8_t *u, uint32_t n)      { music_hd.n = 0; music_hd.d = u; music_hd.n = n & ~1u; }
void mixer_set_secret_hd(const uint8_t *u, uint32_t n)     { secret_hd.n = 0; secret_hd.d = u; secret_hd.n = n & ~1u; }
void mixer_set_hd(int on)                                  { hd_on = on ? 1 : 0; }
int  mixer_has_music_hd(void)                              { return music_hd.d != 0 && music_hd.n != 0; }
int  mixer_hd_active(void)                                 { return hd_on && mixer_has_music_hd(); }
void mixer_set_volumes(float m, float f)
{
    mvol = m < 0 ? 0 : (m > 1 ? 1 : m);
    fvol = f < 0 ? 0 : (f > 1 ? 1 : f);
}

static void ramp_music(float to, float secs)
{
    mtarget = to;
    mstep = (to - mgain) / (secs * MIX_RATE);
}

void mixer_music_start(void)
{
    if (music_on || !music.d || !music.n) return;
    music_pos = 0;
    mgain = 0;
    ramp_music(secret_silenced ? 0.0f : MUSIC_GAIN, MUSIC_FADEIN);
    barrier();
    music_on = 1;
}

void mixer_play_sfx(int id)
{
    if (id < 0 || id >= SFX_COUNT || !sfx[id].d || !sfx[id].n) return;
    int slot = -1;
    for (int i = 0; i < MIX_VOICES; i++) if (!voices[i].on) { slot = i; break; }
    if (slot < 0) slot = (int)(next_steal++ % MIX_VOICES);   /* todas ocupadas: se roba la mas antigua */
    Voice *v = &voices[slot];
    v->on = 0;
    barrier();
    v->d = sfx[id].d; v->n = sfx[id].n; v->pos = 0;
    barrier();
    v->on = 1;
}

void mixer_enter_secret(void)
{
    if (secret_silenced) return;
    secret_silenced = 1;
    ramp_music(0.0f, SECRET_MUS_OFF);                /* calla la musica y los efectos aunque no haya pista secreta */
    fxtarget = 0.0f;
    fxstep = (0.0f - fxgain) / (SECRET_FX_OFF * MIX_RATE);
    if (secret.d && secret.n) {                      /* si la pista secreta esta cargada, suena en bucle */
        secret_pos = 0; sgain = 1.0f;
        barrier();
        secret_on = 1;
    }
}

uint32_t mixer_sfx_ms(int id) { return sfx[id].d ? (uint32_t)((uint64_t)sfx[id].n * 1000 / MIX_RATE) : 0; }
int mixer_has_secret(void) { return secret.d != 0 && secret.n != 0; }
uint64_t mixer_samples_rendered(void) { return rendered; }

static inline float approach(float cur, float target, float step)
{
    if (step == 0.0f) return target;
    cur += step;
    if ((step > 0 && cur >= target) || (step < 0 && cur <= target)) return target;
    return cur;
}

/* Una muestra mezclada a 22050 Hz (mono, sin recortar). Si la musica/pista secreta suenan en HD, aqui solo
 * avanzan el reloj (music_pos / secret_pos); el sonido HD lo anade mixer_render a 44100 Hz. */
static inline float mix_one(int hd_m, int hd_s)
{
    float s = 0.0f;

    mgain  = approach(mgain, mtarget, mstep);
    fxgain = approach(fxgain, fxtarget, fxstep);

    if (music_on) {
        if (!hd_m) s += (float)ulaw_tab[music.d[music_pos]] * mgain * mvol;
        if (++music_pos >= music.n) music_pos = 0;    /* la musica avanza SIEMPRE: nunca se pausa; bucle sin cortes */
    }
    for (int i = 0; i < MIX_VOICES; i++) {
        Voice *v = &voices[i];
        if (!v->on) continue;
        uint32_t p = v->pos;
        if (p >= v->n) { v->on = 0; continue; }
        s += (float)v->d[p] * fxgain * fvol;
        v->pos = p + 1;
    }
    if (secret_on) {
        if (!hd_s) s += (float)ulaw_tab[secret.d[secret_pos]] * sgain * mvol;
        if (++secret_pos >= secret.n) secret_pos = 0;
    }
    return s;
}

static inline int16_t clip16(float v)
{
    if (v > 32767.0f) v = 32767.0f;
    if (v < -32768.0f) v = -32768.0f;
    return (int16_t)v;
}

/* Las dos tramas HD (a 44100 Hz) que corresponden a la muestra de 22050 Hz numero 'pos' del reloj */
static inline void hd_pair(const Clip8 *c, uint32_t pos, float g, float *l0, float *r0, float *l1, float *r1)
{
    uint32_t frames = c->n >> 1;
    uint32_t f = (pos * 2u) % frames;
    uint32_t f2 = f + 1 >= frames ? 0 : f + 1;
    *l0 += (float)ulaw_tab[c->d[f * 2]] * g;      *r0 += (float)ulaw_tab[c->d[f * 2 + 1]] * g;
    *l1 += (float)ulaw_tab[c->d[f2 * 2]] * g;     *r1 += (float)ulaw_tab[c->d[f2 * 2 + 1]] * g;
}

void mixer_render(int16_t *out, uint32_t frames)
{
    for (uint32_t i = 0; i < frames; i += 2) {
        int hd_m = hd_on && music_hd.d && music_hd.n;
        int hd_s = hd_on && secret_hd.d && secret_hd.n;
        uint32_t mp = music_pos, sp = secret_pos;             /* posiciones antes de avanzar */
        int mon = music_on, son = secret_on;
        float cur = mix_one(hd_m, hd_s);
        float mid = (last_f + cur) * 0.5f;                    /* interpolacion lineal x2 */
        float l0 = mid, r0 = mid, l1 = cur, r1 = cur;
        if (hd_m && mon) hd_pair(&music_hd, mp, mgain * mvol, &l0, &r0, &l1, &r1);
        if (hd_s && son) hd_pair(&secret_hd, sp, sgain * mvol, &l0, &r0, &l1, &r1);
        out[i * 2 + 0] = clip16(l0); out[i * 2 + 1] = clip16(r0);
        out[i * 2 + 2] = clip16(l1); out[i * 2 + 3] = clip16(r1);
        last_f = cur;
        rendered++;
    }
}
