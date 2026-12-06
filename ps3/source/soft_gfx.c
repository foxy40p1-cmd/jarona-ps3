/*
 * Rasterizador por software (ARGB, GW x GH de res.h) para JARONA! en PS3.
 * Implementa las funciones gfx_* de platform.h salvo gfx_end(), que presenta el fotograma en la pantalla.
 * No depende de PSL1GHT: se compila y se prueba en un PC (tests/).
 */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <malloc.h>
#include "platform.h"

#include "res.h"

/* ===================================================================================== */
/*  Rasterizador por software (GW x GH, ARGB; ver res.h). Misma geometria que tests/main_host.c       */
/* ===================================================================================== */
static uint32_t *bb;                                 /* fotograma en memoria principal */

void soft_gfx_init(void)
{
    bb = (uint32_t *)memalign(128, GW * GH * 4);
    if (bb) memset(bb, 0, GW * GH * 4);
}

const uint32_t *soft_gfx_frame(void) { return bb; }

typedef struct { int w, h, smooth; uint32_t *px; } Tex;     /* px: 0xAARRGGBB */
#define MAX_TEX 64
static Tex texs[MAX_TEX];
static int ntex;

static void tex_fill(Tex *t, const uint8_t *s)
{
    for (int i = 0; i < t->w * t->h; i++, s += 4)
        t->px[i] = ((uint32_t)s[3] << 24) | ((uint32_t)s[0] << 16) | ((uint32_t)s[1] << 8) | s[2];
}

int gfx_width(void)  { return GW; }
int gfx_height(void) { return GH; }

int gfx_tex_create(int w, int h, const uint8_t *rgba, int smooth)
{
    if (ntex >= MAX_TEX || w <= 0 || h <= 0) return -1;
    Tex *t = &texs[ntex];
    t->w = w; t->h = h; t->smooth = smooth;
    t->px = (uint32_t *)malloc((size_t)w * h * 4);
    if (!t->px) return -1;
    tex_fill(t, rgba);
    return ntex++;
}

void gfx_tex_update(int id, const uint8_t *rgba)
{
    if (id >= 0 && id < ntex) tex_fill(&texs[id], rgba);
}

void gfx_begin(uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t c = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    for (int i = 0; i < GW * GH; i++) bb[i] = c;
}

/* a: 0..256. Sin divisiones ni multiplicaciones con signo: la PPU de la PS3 es lenta con ellas */
static inline void put(uint32_t *d, int sr, int sg, int sb, int a)
{
    if (a <= 0) return;
    if (a >= 256) { *d = 0xFF000000u | ((uint32_t)sr << 16) | ((uint32_t)sg << 8) | (uint32_t)sb; return; }
    uint32_t p = *d;
    int ia = 256 - a;
    uint32_t dr = (((p >> 16) & 255) * ia + sr * a) >> 8;
    uint32_t dg = (((p >> 8) & 255) * ia + sg * a) >> 8;
    uint32_t db = ((p & 255) * ia + sb * a) >> 8;
    *d = 0xFF000000u | (dr << 16) | (dg << 8) | db;
}

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void gfx_rect(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, float alpha)
{
    int a = (int)(alpha * 256.0f + 0.5f);
    if (a <= 0) return;
    int x0 = clampi((int)floorf(x + 0.5f), 0, GW), x1 = clampi((int)floorf(x + w + 0.5f), 0, GW);
    int y0 = clampi((int)floorf(y + 0.5f), 0, GH), y1 = clampi((int)floorf(y + h + 0.5f), 0, GH);
    if (a >= 256) {                                   /* opaco: relleno directo */
        uint32_t c = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
        for (int j = y0; j < y1; j++) { uint32_t *d = &bb[j * GW]; for (int i = x0; i < x1; i++) d[i] = c; }
        return;
    }
    for (int j = y0; j < y1; j++) {
        uint32_t *d = &bb[j * GW];
        for (int i = x0; i < x1; i++) put(&d[i], r, g, b, a);
    }
}

/* color de la textura en (u,v) (coordenadas en texeles) */
static inline void sample(const Tex *t, float u, float v, int *r, int *g, int *b, int *a)
{
    uint32_t p;
    if (!t->smooth) {
        int ix = clampi((int)floorf(u), 0, t->w - 1), iy = clampi((int)floorf(v), 0, t->h - 1);
        p = t->px[iy * t->w + ix];
        *a = p >> 24; *r = (p >> 16) & 255; *g = (p >> 8) & 255; *b = p & 255;
        return;
    }
    float fu = u - 0.5f, fv = v - 0.5f;
    int x0 = (int)floorf(fu), y0 = (int)floorf(fv);
    int wx = (int)((fu - x0) * 256.0f), wy = (int)((fv - y0) * 256.0f);
    int xa = clampi(x0, 0, t->w - 1), xb = clampi(x0 + 1, 0, t->w - 1);
    int ya = clampi(y0, 0, t->h - 1), yb = clampi(y0 + 1, 0, t->h - 1);
    uint32_t p00 = t->px[ya * t->w + xa], p10 = t->px[ya * t->w + xb];
    uint32_t p01 = t->px[yb * t->w + xa], p11 = t->px[yb * t->w + xb];
    int ch[4];
    for (int k = 0; k < 4; k++) {
        int s = k * 8;
        int c00 = (p00 >> s) & 255, c10 = (p10 >> s) & 255, c01 = (p01 >> s) & 255, c11 = (p11 >> s) & 255;
        int top = c00 * (256 - wx) + c10 * wx, bot = c01 * (256 - wx) + c11 * wx;
        ch[k] = (top * (256 - wy) + bot * wy) >> 16;
    }
    *b = ch[0]; *g = ch[1]; *r = ch[2]; *a = ch[3];
}

/* rectangulo alineado con los ejes (el caso habitual): sin calculos de triangulo.
 * Camino rapido para texturas pixeladas (smooth=0, como el arbol secreto): la columna de origen de cada x se
 * calcula UNA vez por llamada y el bucle interno solo usa enteros (antes hacia floorf/float->int por pixel,
 * que en la PPU de la PS3 es muy lento). */
static int col_u[GW + 1];

static void blit_rect(const Tex *t, float x0, float y0, float x1, float y1, float alpha)
{
    int a256 = (int)(alpha * 256.0f + 0.5f);
    if (a256 <= 0) return;
    float sx = t->w / (x1 - x0), sy = t->h / (y1 - y0);
    int ix0 = clampi((int)ceilf(x0 - 0.5f), 0, GW), ix1 = clampi((int)ceilf(x1 - 0.5f), 0, GW);
    int iy0 = clampi((int)ceilf(y0 - 0.5f), 0, GH), iy1 = clampi((int)ceilf(y1 - 0.5f), 0, GH);
    if (!t->smooth) {
        for (int x = ix0; x < ix1; x++) col_u[x] = clampi((int)floorf((x + 0.5f - x0) * sx), 0, t->w - 1);
        for (int y = iy0; y < iy1; y++) {
            int iy = clampi((int)floorf((y + 0.5f - y0) * sy), 0, t->h - 1);
            const uint32_t *row = &t->px[iy * t->w];
            uint32_t *d = &bb[y * GW];
            if (a256 >= 256) {
                for (int x = ix0; x < ix1; x++) {
                    uint32_t p = row[col_u[x]];
                    uint32_t a = p >> 24;
                    if (a == 255) d[x] = p;                                   /* opaco: copia directa */
                    else if (a) put(&d[x], (p >> 16) & 255, (p >> 8) & 255, p & 255, (int)a + (int)(a >> 7));
                }
            } else {
                for (int x = ix0; x < ix1; x++) {
                    uint32_t p = row[col_u[x]];
                    uint32_t a = p >> 24;
                    if (a) put(&d[x], (p >> 16) & 255, (p >> 8) & 255, p & 255, (int)((a * (uint32_t)a256) >> 8));
                }
            }
        }
        return;
    }
    for (int y = iy0; y < iy1; y++) {
        float v = (y + 0.5f - y0) * sy;
        uint32_t *d = &bb[y * GW];
        for (int x = ix0; x < ix1; x++) {
            int r, g, b, a;
            sample(t, (x + 0.5f - x0) * sx, v, &r, &g, &b, &a);
            put(&d[x], r, g, b, (a * a256 + 127) / 255);
        }
    }
}

/* triangulo texturizado: v = x0,y0,x1,y1,x2,y2 ; uv igual */
static void tri(const Tex *t, const float *v, const float *uv, float alpha)
{
    int a256 = (int)(alpha * 256.0f + 0.5f);
    if (a256 <= 0) return;
    float area = (v[2] - v[0]) * (v[5] - v[1]) - (v[4] - v[0]) * (v[3] - v[1]);
    if (fabsf(area) < 1e-6f) return;
    float inv = 1.0f / area;
    float minx = fminf(v[0], fminf(v[2], v[4])), maxx = fmaxf(v[0], fmaxf(v[2], v[4]));
    float miny = fminf(v[1], fminf(v[3], v[5])), maxy = fmaxf(v[1], fmaxf(v[3], v[5]));
    int xs = clampi((int)floorf(minx), 0, GW - 1), xe = clampi((int)ceilf(maxx), 0, GW - 1);
    int ys = clampi((int)floorf(miny), 0, GH - 1), ye = clampi((int)ceilf(maxy), 0, GH - 1);
    float dw1dx = (v[5] - v[1]) * inv, dw2dx = -(v[3] - v[1]) * inv;
    float du1 = uv[2] - uv[0], du2 = uv[4] - uv[0], dv1 = uv[3] - uv[1], dv2 = uv[5] - uv[1];
    for (int y = ys; y <= ye; y++) {
        float px = xs + 0.5f, py = y + 0.5f;
        float w1 = ((px - v[0]) * (v[5] - v[1]) - (v[4] - v[0]) * (py - v[1])) * inv;
        float w2 = ((v[2] - v[0]) * (py - v[1]) - (px - v[0]) * (v[3] - v[1])) * inv;
        uint32_t *d = &bb[y * GW];
        for (int x = xs; x <= xe; x++, w1 += dw1dx, w2 += dw2dx) {
            if (w1 < 0.0f || w2 < 0.0f || w1 + w2 > 1.0f) continue;
            int r, g, b, a;
            sample(t, uv[0] + w1 * du1 + w2 * du2, uv[1] + w1 * dv1 + w2 * dv2, &r, &g, &b, &a);
            put(&d[x], r, g, b, (a * a256 + 127) / 255);
        }
    }
}

void gfx_quad(int id, const float c[8], float alpha)
{
    if (alpha <= 0.0f || id < 0 || id >= ntex) return;
    const Tex *t = &texs[id];
    if (c[0] == c[6] && c[2] == c[4] && c[1] == c[3] && c[7] == c[5] && c[2] > c[0] && c[7] > c[1]) {
        blit_rect(t, c[0], c[1], c[2], c[7], alpha);
        return;
    }
    float W = (float)t->w, H = (float)t->h;
    float t1[6] = { c[0], c[1], c[2], c[3], c[4], c[5] }, u1[6] = { 0, 0, W, 0, W, H };
    float t2[6] = { c[0], c[1], c[4], c[5], c[6], c[7] }, u2[6] = { 0, 0, W, H, 0, H };
    tri(t, t1, u1, alpha);
    tri(t, t2, u2, alpha);
}

