/* Pruebas del mezclador: musica HD estereo, cambio SD<->HD en caliente y volumenes. */
#include "../src/mixer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("FALLO: %s\n", msg); fails++; } else printf("ok: %s\n", msg); } while (0)

static uint8_t lin2ulaw(int16_t pcm)
{
    int s = pcm < 0 ? 0x80 : 0; int v = pcm < 0 ? -pcm : pcm; if (v > 32635) v = 32635; v += 0x84;
    int e = 7; for (int m = 0x4000; (v & m) == 0 && e > 0; m >>= 1) e--;
    return (uint8_t)~(s | (e << 4) | ((v >> (e + 3)) & 0x0F));
}

static int peak(const int16_t *o, int frames, int ch) { int p = 0; for (int i = 0; i < frames; i++) { int v = abs(o[i * 2 + ch]); if (v > p) p = v; } return p; }

int main(void)
{
    enum { N_SD = 22050, N_HD = 44100 };
    static uint8_t sd[N_SD], hd[N_HD * 2];
    for (int i = 0; i < N_SD; i++) sd[i] = lin2ulaw((int16_t)(8000 * sin(i * 2 * M_PI * 220 / 22050.0)));      /* SD: tono en mono */
    for (int i = 0; i < N_HD; i++) { hd[i * 2] = lin2ulaw((int16_t)(20000 * sin(i * 2 * M_PI * 440 / 44100.0))); hd[i * 2 + 1] = lin2ulaw(0); }  /* HD: solo canal izquierdo */
    static int16_t out[2048 * 2];

    mixer_init();
    mixer_set_music(sd, N_SD);
    mixer_set_music_hd(hd, sizeof hd);
    mixer_music_start();
    for (int k = 0; k < 40; k++) mixer_render(out, 2048);                  /* pasa el fundido de entrada (1.5 s) */
    CHECK(!mixer_hd_active(), "sin pedir HD suena la musica normal");
    CHECK(peak(out, 2048, 0) > 500 && peak(out, 2048, 0) == peak(out, 2048, 1), "musica normal: L = R y no esta en silencio");

    mixer_set_hd(1);
    mixer_render(out, 2048);
    CHECK(mixer_hd_active(), "con HD pedido y cargado, la musica HD esta activa");
    mixer_render(out, 2048);
    CHECK(peak(out, 2048, 0) > 1000 && peak(out, 2048, 1) < 50, "musica HD: estereo de verdad (derecha en silencio)");

    mixer_set_volumes(0.5f, 1.0f);
    mixer_render(out, 2048);
    int half = peak(out, 2048, 0);
    mixer_set_volumes(1.0f, 1.0f);
    mixer_render(out, 2048);
    int full = peak(out, 2048, 0);
    CHECK(half > 0 && full > half * 17 / 10 && full < half * 23 / 10, "el volumen de musica al 50% reduce a la mitad");

    mixer_set_volumes(0.0f, 1.0f);
    mixer_render(out, 2048);
    CHECK(peak(out, 2048, 0) == 0 && peak(out, 2048, 1) == 0, "volumen de musica 0 = silencio");
    mixer_set_volumes(1.0f, 1.0f);

    mixer_set_hd(0);
    mixer_render(out, 2048);
    CHECK(!mixer_hd_active() && peak(out, 2048, 0) > 500 && peak(out, 2048, 0) == peak(out, 2048, 1), "volver a SD funciona sin cortes");

    /* pista secreta HD */
    mixer_init();
    mixer_set_music(sd, N_SD); mixer_set_secret(sd, N_SD); mixer_set_secret_hd(hd, sizeof hd); mixer_set_hd(1);
    mixer_music_start();
    for (int k = 0; k < 40; k++) mixer_render(out, 2048);
    mixer_enter_secret();
    for (int k = 0; k < 40; k++) mixer_render(out, 2048);
    mixer_render(out, 2048);
    CHECK(peak(out, 2048, 0) > 1000 && peak(out, 2048, 1) < 50, "la pista secreta tambien suena en HD estereo");

    printf(fails ? "HAY FALLOS\n" : "mezclador HD: todo bien\n");
    return fails ? 1 : 0;
}
