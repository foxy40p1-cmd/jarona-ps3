/* Comprueba data_to_native() con los ficheros reales: tras convertir, leer en big-endian debe dar lo mismo
 * que leer en little-endian el original (es lo que hara game.c en la PS3). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../ps3/source/data_endian.h"
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }
static int16_t le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static int16_t be16(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static uint8_t *rd(const char *path, uint32_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); *n = (uint32_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n); if (fread(b, 1, *n, f) != *n) exit(1); fclose(f); return b;
}
int main(void)
{
    int bad = 0; uint32_t n;
    uint8_t *o, *c;
    /* TEX.DAT */
    o = rd("../data/TEX.DAT", &n); c = malloc(n); memcpy(c, o, n);
    if (data_to_native("TEX.DAT", c, n)) { puts("TEX: cabecera rechazada"); return 1; }
    uint32_t cnt = de_rd32le(o + 4); bad += be32(c + 4) != cnt;
    for (uint32_t i = 0; i < cnt; i++) for (int k = 0; k < 4; k++)
        bad += be32(c + 8 + i * 32 + 16 + k * 4) != de_rd32le(o + 8 + i * 32 + 16 + k * 4);
    bad += memcmp(o + 8 + 16 + 16, c + 8 + 16 + 16, 0) != 0;
    /* los pixeles no deben cambiar */
    uint32_t off0 = de_rd32le(o + 8 + 24), sz0 = de_rd32le(o + 8 + 28);
    bad += memcmp(o + off0, c + off0, sz0) != 0;
    printf("TEX.DAT : %u entradas, errores=%d\n", cnt, bad);
    /* SFX.DAT */
    int b2 = 0; free(o); free(c);
    o = rd("../data/SFX.DAT", &n); c = malloc(n); memcpy(c, o, n);
    if (data_to_native("SFX.DAT", c, n)) { puts("SFX: cabecera rechazada"); return 1; }
    uint32_t tot = 0; for (int k = 0; k < 4; k++) { b2 += be32(c + 4 + k * 4) != de_rd32le(o + 4 + k * 4); tot += de_rd32le(o + 4 + k * 4); }
    for (uint32_t i = 0; i + 1 < tot; i += 2) b2 += be16(c + 20 + i) != le16(o + 20 + i);
    printf("SFX.DAT : %u bytes de PCM, errores=%d (tamanos: %u %u %u %u; total+20=%u de %u)\n", tot, b2,
           de_rd32le(o + 4), de_rd32le(o + 8), de_rd32le(o + 12), de_rd32le(o + 16), tot + 20, n);
    bad += b2; b2 = 0; free(o); free(c);
    /* TREE.DAT */
    o = rd("../data/TREE.DAT", &n); c = malloc(n); memcpy(c, o, n);
    if (data_to_native("TREE.DAT", c, n)) { puts("TREE: cabecera rechazada"); return 1; }
    cnt = de_rd32le(o + 4);
    for (int k = 0; k < 4; k++) b2 += be32(c + 4 + k * 4) != de_rd32le(o + 4 + k * 4);
    for (uint32_t i = 0; i < cnt; i++) b2 += be32(c + 20 + i * 4) != de_rd32le(o + 20 + i * 4);
    uint32_t after = 20 + cnt * 4;                                   /* paleta + indices: sin cambios */
    b2 += memcmp(o + after, c + after, n - after) != 0;
    printf("TREE.DAT: %u fotogramas, errores=%d (w=%u h=%u ncol=%u)\n", cnt, b2, de_rd32le(o + 8), de_rd32le(o + 12), de_rd32le(o + 16));
    bad += b2;
    puts(bad ? "FALLO" : "OK"); return bad != 0;
}
