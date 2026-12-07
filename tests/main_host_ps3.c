/* Prueba en PC del rasterizador de PS3 (ps3/source/soft_gfx.c) con el juego real y los datos reales.
 * Lee ../data, simula una partida (toques, cambios, escena secreta) y guarda capturas PPM en /tmp. */
#include "../src/platform.h"
#include "../src/game.h"
#include "../src/mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../ps3/source/res.h"

extern void soft_gfx_init(void);
extern const uint32_t *soft_gfx_frame(void);
static const char *dump_name;
static int frame_no;

void gfx_end(void)
{
    frame_no++;
    if (dump_name) {
        const uint32_t *p = soft_gfx_frame();
        FILE *f = fopen(dump_name, "wb"); fprintf(f, "P6\n%d %d\n255\n", GW, GH);
        for (int i = 0; i < GW * GH; i++) { fputc((p[i] >> 16) & 255, f); fputc((p[i] >> 8) & 255, f); fputc(p[i] & 255, f); }
        fclose(f); dump_name = NULL;
    }
}

void plat_log(const char *msg) { fprintf(stderr, "log: %s\n", msg); }
int  plat_audio_ready(void) { return 1; }

void *plat_load(const char *name, uint32_t *size, void (*progress)(uint32_t, uint32_t))
{
    char p[256]; snprintf(p, sizeof p, "../data/%s", name);
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n); long done = 0;
    while (done < n) { long k = n - done > 262144 ? 262144 : n - done; if (fread(b + done, 1, k, f) != (size_t)k) break; done += k; if (progress) progress(done, n); }
    fclose(f); *size = n; return b;
}

/* carga "en segundo plano" simulada: se lee todo al empezar */
static struct { void *d; uint32_t n; int st; } ar[8]; static int ar_n;
void plat_async_begin(const char *const *names, int n)
{
    ar_n = n;
    for (int i = 0; i < n; i++) { ar[i].d = NULL; ar[i].n = 0; ar[i].st = 0; }
    for (int i = 0; i < n; i++) { ar[i].d = plat_load(names[i], &ar[i].n, NULL); ar[i].st = ar[i].d ? 1 : -1; }
}
int plat_async_poll(int i, void **d, uint32_t *n) { if (i < 0 || i >= ar_n) return -1; if (ar[i].st == 1) { *d = ar[i].d; *n = ar[i].n; } return ar[i].st; }
int plat_async_progress(int i, uint32_t *d, uint32_t *t) { if (i < 0 || i >= ar_n) return 0; *d = *t = ar[i].n; return 1; }

/* ---- guion de entrada ---- */
static int snap_n;
static void snap(const char *tag) { static char nm[64]; snprintf(nm, sizeof nm, "/tmp/snap_%02d_%s.ppm", snap_n++, tag); dump_name = nm; }

int main(void)
{
    soft_gfx_init();
    if (game_load() != 0) { fprintf(stderr, "game_load fallo\n"); return 1; }
    const double FRAME = 1001.0 / 60.0;
    uint32_t now = 0; GameInput in; memset(&in, 0, sizeof in);
    static int16_t ablk[2048]; FILE *wav = fopen("/tmp/session.raw", "wb");
    /* eventos: tiempo (ms), tipo */
    int taps_fired = 0, up_pending = 0; uint32_t up_at = 0;
    int swaps = 0; uint32_t next_swap = 0, swap_up_at = 0; int swap_pending = 0;
    int snapped_pose = 0, snapped_orbit = 0, snapped_flash = 0, snapped_om = 0, snapped_btn = 0, snapped_sec = 0, snapped_pow = 0, snapped_slide = 0;
    uint32_t last_log = 0; double audio_acc = 0;
    long hd_frames = 0, hd_stereo = 0, sd_frames = 0, sd_stereo = 0; int hd_peak = 0;
    for (int fr = 0; fr < 60 * 75; fr++) {
        now = (uint32_t)(fr * FRAME);
        memset(&in, 0, sizeof in);
        /* menu: Opciones -> volumenes, musica HD, contador -> volver -> Iniciar (tras terminar la barra de carga) */
        switch (fr) {
        case 236: in.down_down = 1; break;                 /* cursor en Opciones */
        case 238: snap("menu"); break;
        case 240: in.tap_down = 1; break;                  /* entra en Opciones */
        case 242: snap("opciones"); break;
        case 244: case 246: in.left_down = 1; break;       /* musica 10 -> 8 */
        case 248: in.down_down = 1; break;
        case 250: in.left_down = 1; break;                 /* efectos 10 -> 9 */
        case 252: in.down_down = 1; break;                 /* fila Musica HD */
        case 254: in.tap_down = 1; break;                  /* HD si */
        case 400: snap("opciones_hd"); break;
        case 402: in.down_down = 1; break;                 /* fila Contador */
        case 404: in.tap_down = 1; break;                  /* contador no */
        case 406: snap("opciones_cnt_no"); break;
        case 408: in.tap_down = 1; break;                  /* contador si */
        case 410: in.down_down = 1; break;                 /* fila Volver */
        case 412: in.tap_down = 1; break;
        case 414: in.up_down = 1; break;                   /* cursor en Iniciar */
        case 416: in.tap_down = 1; break;                  /* Iniciar */
        default: break;
        }
        const char *st = game_debug_state();
        uint32_t t0 = 6000;                                   /* los toques empiezan a 1 s */
        if (now >= t0 && fr > 420 && taps_fired < 30 && now >= t0 + (uint32_t)taps_fired * 150) { in.tap_down = 1; up_at = now + 60; up_pending = 1; taps_fired++; }
        if (up_pending && now >= up_at && !in.tap_down) { in.tap_up = 1; up_pending = 0; }
        if (strstr(st, "swaplocked=0") && !next_swap) next_swap = now + 4500;   /* primero se deja ver Omega y el boton */
        if (next_swap && (strstr(st, "omega") == st || strstr(st, "normal") == st) && strstr(st, "swaplocked=0") && swaps < 8 && now >= next_swap && !swap_pending && !strstr(st, "secret=1")) {
            in.swap_down = 1; swap_pending = 1; swap_up_at = now + 40; swaps++; next_swap = now + 400;
        }
        if (swap_pending && now >= swap_up_at && !in.swap_down) { in.swap_up = 1; swap_pending = 0; }
        if (taps_fired == 3 && !snapped_pose && now > t0 + 300) { snap("pose"); snapped_pose = 1; }
        game_frame(now, &in);
        st = game_debug_state();
        if (now - last_log >= 5000) { last_log = now; printf("t=%5.1fs  %s\n", now / 1000.0, st); }
        if (strstr(st, "busy") && strstr(st, "power=1") && !snapped_pow) { snap("poder_f1_con_orbita"); snapped_pow = 1; }
        if (strstr(st, "busy") && strstr(st, "power=0") && !snapped_orbit && now > 9500) { snap("orbita"); snapped_orbit = 1; }
        if (strstr(st, "flash=0.5") && !snapped_flash) { snap("fundido"); snapped_flash = 1; }
        if (strstr(st, "slide=3") && !snapped_slide) { snap("omega_entrando"); snapped_slide = 1; }
        if (strstr(st, "omega") == st && strstr(st, "swaplocked=0") && !snapped_om) { snap("omega"); snapped_om = 1; }
        if (strstr(st, "omega") == st && strstr(st, "swaplocked=0") && !snapped_btn && now > 0 && snapped_om && swaps == 0 && now > 23000) { snap("omega_boton"); snapped_btn = 1; }
        if (strstr(st, "secret=1") && !snapped_sec) { snap("secreto_ini"); snapped_sec = 1; }
        /* audio simulado: 735 muestras a 44.1 k por fotograma */
        audio_acc += FRAME * 44.1;
        while (audio_acc >= 1024) {
            mixer_render(ablk, 1024); fwrite(ablk, 2, 2048, wav); audio_acc -= 1024;
            int hd = mixer_hd_active();
            for (int k = 0; k < 1024; k++) {
                int l = ablk[k * 2], r = ablk[k * 2 + 1];
                if (hd) { hd_frames++; if (l != r) hd_stereo++; if (abs(l) > hd_peak) hd_peak = abs(l); }
                else { sd_frames++; if (l != r) sd_stereo++; }
            }
        }
        if (snapped_sec && strstr(st, "secret=1") && now > 0) {
            static uint32_t sec_now; if (!sec_now) sec_now = now;
            if (now - sec_now > 1200 && snap_n < 40) { snap("secreto"); sec_now = now + 100000; }
        }
    }
    fclose(wav);
    printf("audio: SD %ld tramas (%ld con L!=R), HD %ld tramas (%ld con L!=R, pico %d)\n", sd_frames, sd_stereo, hd_frames, hd_stereo, hd_peak);
    printf("snapshots: %d, taps: %d, swaps: %d\n", snap_n, taps_fired, swaps);
    return 0;
}
