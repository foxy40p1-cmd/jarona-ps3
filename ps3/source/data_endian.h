/*
 * Los ficheros de datos (TEX.DAT, SFX.DAT, TREE.DAT) se generaron en un PC/PS2 (little-endian).
 * La PS3 (PowerPC) es big-endian, asi que game.c los leeria con los bytes del reves.
 * Esta funcion convierte en el sitio, tras cargar cada fichero, los campos que game.c/mixer.c leen
 * como enteros: cabeceras (uint32) y muestras PCM (int16). Los bytes de textura (RGBA), la paleta,
 * los indices del arbol y la musica mu-law (.ULW) son de 1 byte y no cambian.
 * No depende de PSL1GHT: se puede probar en un PC (tests/test_endian.c).
 */
#ifndef DATA_ENDIAN_H
#define DATA_ENDIAN_H
#include <stdint.h>
#include <string.h>

static inline uint32_t de_rd32le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline void de_swap32(uint8_t *p) { uint8_t t; t = p[0]; p[0] = p[3]; p[3] = t; t = p[1]; p[1] = p[2]; p[2] = t; }
static inline void de_swap16(uint8_t *p) { uint8_t t = p[0]; p[0] = p[1]; p[1] = t; }

/* Devuelve 0 si el fichero se convirtio (o no hace falta), -1 si la cabecera es incoherente. */
static inline int data_to_native(const char *name, uint8_t *b, uint32_t n)
{
    if (strcmp(name, "TEX.DAT") == 0) {
        /* "JTEX", u32 count, count x { char name[16]; u32 w, h, off, size } */
        if (n < 8) return -1;
        uint32_t cnt = de_rd32le(b + 4);
        if (cnt > (n - 8) / 32) return -1;
        de_swap32(b + 4);
        for (uint32_t i = 0; i < cnt; i++)
            for (int k = 0; k < 4; k++) de_swap32(b + 8 + (size_t)i * 32 + 16 + k * 4);
        return 0;
    }
    if (strcmp(name, "SFX.DAT") == 0) {
        /* "JSFX", u32 size[4], luego 4 bloques de PCM int16 (size[k] bytes cada uno) */
        if (n < 20) return -1;
        uint32_t sz[4], tot = 0;
        for (int k = 0; k < 4; k++) { sz[k] = de_rd32le(b + 4 + k * 4); if (sz[k] > n) return -1; tot += sz[k]; }
        if (tot > n - 20) return -1;
        for (int k = 0; k < 4; k++) de_swap32(b + 4 + k * 4);
        for (uint32_t i = 0; i + 1 < tot; i += 2) de_swap16(b + 20 + i);
        return 0;
    }
    if (strcmp(name, "TREE.DAT") == 0) {
        /* "JTRE", u32 count, w, h, ncol, luego count x u32 (ms), paleta RGBA y fotogramas indexados (bytes) */
        if (n < 20) return -1;
        uint32_t cnt = de_rd32le(b + 4);
        if (cnt > (n - 20) / 4) return -1;
        for (int k = 0; k < 4; k++) de_swap32(b + 4 + k * 4);
        for (uint32_t i = 0; i < cnt; i++) de_swap32(b + 20 + (size_t)i * 4);
        return 0;
    }
    return 0;                                   /* MUSICA.ULW / SECRETO.ULW: bytes sueltos */
}

#endif
