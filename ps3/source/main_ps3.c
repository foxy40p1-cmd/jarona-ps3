/*
 * JARONA! para PS3 - capa de plataforma (PSL1GHT)
 *
 * Implementa platform.h para PlayStation 3 (homebrew). game.c y mixer.c NO cambian.
 *
 *   graficos : rasterizador por software a 640x448 (igual que la PS2) en memoria principal.
 *              Cada fotograma se copia a memoria de la RSX y la RSX lo escala al televisor
 *              (transferencia con escalado por hardware, como el ejemplo "blitting" de PSL1GHT).
 *   mando    : ioPad (X, Triangulo/Circulo, Start)
 *   audio    : audio.h de PSL1GHT, 48 kHz estereo float; el mezclador (44.1 kHz) se remuestrea.
 *   ficheros : fopen() normal; hilo de carga en segundo plano.
 *
 * SIN PROBAR EN CONSOLA. Hecho a partir de los ejemplos de PSL1GHT (blitting, audiotest, padtest).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <unistd.h>
#include <malloc.h>

#include <ppu-types.h>
#include <sys/process.h>
#include <sys/thread.h>
#include <sys/systime.h>
#include <io/pad.h>
#include <rsx/rsx.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <audio/audio.h>

#include "platform.h"
#include "game.h"
#include "mixer.h"
#include "data_endian.h"
#include "res.h"

SYS_PROCESS_PARAM(1001, 0x100000);

/* resolucion interna del juego: GW x GH en res.h (854x480, 16:9) */

#define CB_SIZE    0x100000
#define HOST_SIZE  (32 * 1024 * 1024)
#define LABEL_IDX  255

static volatile int running = 1;

/* ===================================================================================== */
/*  Video: inicio de la RSX y volteo de buffers (adaptado de rsxutil.cpp de PSL1GHT)       */
/* ===================================================================================== */
static gcmContextData *ctx;
static u32 dw, dh;                                  /* resolucion real de la pantalla */
static u32 c_pitch, c_off[2], d_pitch, d_off;
static u32 *c_buf[2], *d_buf;
static u32 cur_fb, first_fb = 1, label_val = 1;

/* mapa de bits de origen (en memoria de la RSX), uno por buffer para no pisar uno en uso */
static u32 *bm_px[2];
static u32  bm_off[2];

static void wait_finish(void)
{
    rsxSetWriteBackendLabel(ctx, LABEL_IDX, label_val);
    rsxFlushBuffer(ctx);
    while (*(vu32 *)gcmGetLabelAddress(LABEL_IDX) != label_val) usleep(30);
    ++label_val;
}

static void wait_rsx_idle(void)
{
    rsxSetWriteBackendLabel(ctx, LABEL_IDX, label_val);
    rsxSetWaitLabel(ctx, LABEL_IDX, label_val);
    ++label_val;
    wait_finish();
}

static void set_render_target(u32 index)
{
    gcmSurface sf;
    memset(&sf, 0, sizeof sf);
    sf.colorFormat      = GCM_SURFACE_X8R8G8B8;
    sf.colorTarget      = GCM_SURFACE_TARGET_0;
    sf.colorLocation[0] = GCM_LOCATION_RSX;
    sf.colorOffset[0]   = c_off[index];
    sf.colorPitch[0]    = c_pitch;
    sf.colorLocation[1] = GCM_LOCATION_RSX;
    sf.colorLocation[2] = GCM_LOCATION_RSX;
    sf.colorLocation[3] = GCM_LOCATION_RSX;
    sf.colorOffset[1] = sf.colorOffset[2] = sf.colorOffset[3] = 0;
    sf.colorPitch[1] = sf.colorPitch[2] = sf.colorPitch[3] = 64;
    sf.depthFormat      = GCM_SURFACE_ZETA_Z16;
    sf.depthLocation    = GCM_LOCATION_RSX;
    sf.depthOffset      = d_off;
    sf.depthPitch       = d_pitch;
    sf.type             = GCM_SURFACE_TYPE_LINEAR;
    sf.antiAlias        = GCM_SURFACE_CENTER_1;
    sf.width            = dw;
    sf.height           = dh;
    sf.x = 0; sf.y = 0;
    rsxSetSurface(ctx, &sf);
}

static void video_init(void)
{
    void *host = memalign(1024 * 1024, HOST_SIZE);
    rsxInit(&ctx, CB_SIZE, HOST_SIZE, host);

    videoState state;
    videoResolution res;
    videoGetState(0, 0, &state);
    videoGetResolution(state.displayMode.resolution, &res);

    videoConfiguration vc;
    memset(&vc, 0, sizeof vc);
    vc.resolution = state.displayMode.resolution;
    vc.format     = VIDEO_BUFFER_FORMAT_XRGB;
    vc.pitch      = res.width * sizeof(u32);

    wait_rsx_idle();
    videoConfigure(0, &vc, NULL, 0);
    videoGetState(0, 0, &state);
    gcmSetFlipMode(GCM_FLIP_VSYNC);

    dw = res.width; dh = res.height;
    c_pitch = dw * sizeof(u32);
    for (int i = 0; i < 2; i++) {
        c_buf[i] = (u32 *)rsxMemalign(64, dh * c_pitch);
        rsxAddressToOffset(c_buf[i], &c_off[i]);
        gcmSetDisplayBuffer(i, c_off[i], c_pitch, dw, dh);
        bm_px[i] = (u32 *)rsxMemalign(64, GW * GH * 4);
        rsxAddressToOffset(bm_px[i], &bm_off[i]);
        memset(bm_px[i], 0, GW * GH * 4);
    }
    d_pitch = dw * sizeof(u32);
    d_buf = (u32 *)rsxMemalign(64, dh * d_pitch * 2);
    rsxAddressToOffset(d_buf, &d_off);
    set_render_target(cur_fb);
}

static void flip(void)
{
    if (!first_fb) { while (gcmGetFlipStatus() != 0) usleep(200); gcmResetFlipStatus(); }
    else gcmResetFlipStatus();
    gcmSetFlip(ctx, cur_fb);
    rsxFlushBuffer(ctx);
    gcmSetWaitFlip(ctx);
    cur_fb ^= 1;
    set_render_target(cur_fb);
    first_fb = 0;
}

static void program_exit_callback(void)
{
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    gcmSetWaitFlip(ctx);
    rsxFinish(ctx, 1);
}

static void sysutil_callback(u64 status, u64 param, void *ud)
{
    (void)param; (void)ud;
    if (status == SYSUTIL_EXIT_GAME) running = 0;      /* boton PS -> salir */
}

/* Copia el fotograma por software a la RSX y la RSX lo escala a la pantalla, centrado y sin deformar */
static void present(const uint32_t *bb)
{
    u32 b = cur_fb;
    memcpy(bm_px[b], bb, GW * GH * 4);

    rsxSetClearColor(ctx, 0x00000000);
    rsxClearSurface(ctx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    rsxSetBlendFunc(ctx, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA);
    rsxSetBlendEquation(ctx, GCM_FUNC_ADD, GCM_FUNC_ADD);
    rsxSetBlendEnable(ctx, GCM_TRUE);

    /* En un televisor 16:9 el fotograma (16:9) llena toda la pantalla; si la consola esta en 4:3 se deja
     * con barras negras en vez de deformarlo. */
    float zx = (float)dw / GW, zy = (float)dh / GH;
    if (zx < zy * 0.99f || zx > zy * 1.01f) { if (zx < zy) zy = zx; else zx = zy; }
    float ow = GW * zx, oh = GH * zy;

    gcmTransferScale sc;
    gcmTransferSurface sf;
    memset(&sc, 0, sizeof sc);
    sc.conversion = GCM_TRANSFER_CONVERSION_TRUNCATE;
    sc.format     = GCM_TRANSFER_SCALE_FORMAT_A8R8G8B8;
    sc.origin     = GCM_TRANSFER_ORIGIN_CORNER;
    sc.operation  = 3;                                   /* GCM_TRANSFER_OPERATION_SRCCOPY: copia simple (0 = SRCCOPY_AND, RPCS3 lo rechaza) */
    sc.interp     = GCM_TRANSFER_INTERPOLATOR_LINEAR;
    sc.clipX = 0; sc.clipY = 0; sc.clipW = dw; sc.clipH = dh;
    sc.outX = (u16)((dw - ow) * 0.5f);
    sc.outY = (u16)((dh - oh) * 0.5f);
    sc.outW = (u16)ow;
    sc.outH = (u16)oh;
    sc.ratioX = rsxGetFixedSint32(1.0f / zx);
    sc.ratioY = rsxGetFixedSint32(1.0f / zy);
    sc.inX = rsxGetFixedUint16(0);
    sc.inY = rsxGetFixedUint16(0);
    sc.inW = GW;
    sc.inH = GH;
    sc.offset = bm_off[b];
    sc.pitch  = GW * sizeof(u32);

    sf.format = GCM_TRANSFER_SURFACE_FORMAT_A8R8G8B8;
    sf.pitch  = c_pitch;
    sf.offset = c_off[cur_fb];

    rsxSetTransferScaleMode(ctx, GCM_TRANSFER_LOCAL_TO_LOCAL, GCM_TRANSFER_SURFACE);
    rsxSetTransferScaleSurface(ctx, &sc, &sf);
}

/* Rasterizador por software: soft_gfx.c (sin dependencias de la consola, se prueba en PC) */
extern void soft_gfx_init(void);
extern const uint32_t *soft_gfx_frame(void);

void gfx_end(void)
{
    sysUtilCheckCallback();
    if (!running) exit(0);                          /* program_exit_callback termina los volteos pendientes */
    present(soft_gfx_frame());
    flip();
}

/* ===================================================================================== */
/*  Ficheros                                                                              */
/* ===================================================================================== */
/* Carpetas donde se buscan los datos (la primera donde exista el fichero). */
static const char *const ROOTS[] = {
    "/dev_hdd0/game/JARO00001/USRDIR/data/",     /* instalado desde el .pkg */
    "/app_home/data/",                           /* lanzado desde un directorio de desarrollo / RPCS3 */
    "/app_home/USRDIR/data/",
    "/dev_usb000/JARONA/data/",                  /* memoria USB */
    "/dev_usb001/JARONA/data/",
    "./data/",
    "data/",
};

static FILE *open_data(const char *name)
{
    char p[256];
    for (unsigned i = 0; i < sizeof ROOTS / sizeof ROOTS[0]; i++) {
        snprintf(p, sizeof p, "%s%s", ROOTS[i], name);
        FILE *f = fopen(p, "rb");
        if (f) return f;
    }
    return NULL;
}

void plat_log(const char *msg) { printf("JARONA: %s\n", msg); }

/* Los datos estan en little-endian (PC/PS2); la PS3 es big-endian: se convierten tras leerlos */
static void to_native(const char *name, uint8_t *buf, uint32_t n)
{
#if defined(__BIG_ENDIAN__) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    if (data_to_native(name, buf, n) != 0) printf("JARONA: %s: cabecera incoherente\n", name);
#else
    (void)name; (void)buf; (void)n;
#endif
}

static long read_all(FILE *f, uint8_t *buf, long n, void (*progress)(uint32_t, uint32_t), long chunk)
{
    long done = 0;
    while (done < n) {
        long k = n - done > chunk ? chunk : n - done;
        long r = (long)fread(buf + done, 1, (size_t)k, f);
        if (r <= 0) break;
        done += r;
        if (progress) progress((uint32_t)done, (uint32_t)n);
    }
    return done;
}

static long file_size(FILE *f)
{
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    return n;
}

void *plat_load(const char *name, uint32_t *size, void (*progress)(uint32_t, uint32_t))
{
    FILE *f = open_data(name);
    if (!f) { printf("JARONA: %s: NO ENCONTRADO (se busco en /dev_hdd0/game/JARO00001/USRDIR/data/, /app_home/data/, usb, ./data/)\n", name); return NULL; }
    long n = file_size(f);
    uint8_t *buf = (n > 0) ? (uint8_t *)memalign(64, (size_t)n + 64) : NULL;
    if (!buf) { printf("JARONA: %s: tamano %ld o sin memoria\n", name, n); fclose(f); return NULL; }
    long done = read_all(f, buf, n, progress, 1048576);
    fclose(f);
    if (done != n) { printf("JARONA: %s: lectura incompleta (%ld de %ld)\n", name, done, n); free(buf); return NULL; }
    to_native(name, buf, (uint32_t)n);
    *size = (uint32_t)n;
    return buf;
}

/* ---- carga en segundo plano ---- */
typedef struct { void *data; uint32_t size; volatile int state; volatile uint32_t done, total; } ARes;   /* state: 0 pendiente, 1 listo, -1 fallo */
static ARes ares[8];
static const char *const *a_names;
static int a_n;
static volatile int cur_req;

static void loader_progress(uint32_t d, uint32_t t) { ares[cur_req].done = d; ares[cur_req].total = t; }

static void loader_entry(void *arg)
{
    (void)arg;
    for (int i = 0; i < a_n; i++) {
        FILE *f = open_data(a_names[i]);
        if (!f) { printf("JARONA: %s: NO ENCONTRADO\n", a_names[i]); ares[i].state = -1; continue; }
        long n = file_size(f);
        uint8_t *buf = (n > 0) ? (uint8_t *)memalign(64, (size_t)n + 64) : NULL;
        cur_req = i; ares[i].total = (uint32_t)n; ares[i].done = 0;
        long done = buf ? read_all(f, buf, n, loader_progress, 524288) : 0;
        fclose(f);
        if (!buf || done != n) { free(buf); printf("JARONA: %s: lectura incompleta\n", a_names[i]); ares[i].state = -1; continue; }
        to_native(a_names[i], buf, (uint32_t)n);
        ares[i].data = buf; ares[i].size = (uint32_t)n;
        __sync_synchronize();
        ares[i].state = 1;
    }
    sysThreadExit(0);
}

void plat_async_begin(const char *const *names, int n)
{
    sys_ppu_thread_t tid;
    a_names = names;
    a_n = n < 8 ? n : 8;
    for (int i = 0; i < a_n; i++) { ares[i].state = 0; ares[i].data = NULL; ares[i].size = 0; ares[i].done = 0; ares[i].total = 0; }
    int r = sysThreadCreate(&tid, loader_entry, NULL, 1500, 0x10000, 0, (char *)"jarona_loader");
    if (r != 0) { printf("JARONA: no se pudo crear el hilo de carga (%d)\n", r); for (int i = 0; i < a_n; i++) ares[i].state = -1; }
}

int plat_async_poll(int i, void **data, uint32_t *size)
{
    if (i < 0 || i >= a_n) return -1;
    int st = ares[i].state;
    if (st == 1) { *data = ares[i].data; *size = ares[i].size; }
    return st;
}

int plat_async_progress(int i, uint32_t *done, uint32_t *total)
{
    if (i < 0 || i >= a_n) return 0;
    *done = ares[i].done; *total = ares[i].total;
    return 1;
}

/* ===================================================================================== */
/*  Audio: el mezclador entrega 44.1 kHz; la PS3 reproduce 48 kHz en bloques de 256        */
/* ===================================================================================== */
static volatile int audio_ok;

#define CHUNK 64                                   /* tramas que se piden al mezclador de una vez (par) */
static int16_t  chunk[CHUNK * 2];
static int      chunk_pos = CHUNK;
static float    rs_prevL, rs_curL, rs_prevR, rs_curR, rs_ph = 1.0f;

static void next_input(void)
{
    if (chunk_pos >= CHUNK) { mixer_render(chunk, CHUNK); chunk_pos = 0; }
    rs_prevL = rs_curL; rs_prevR = rs_curR;
    rs_curL = (float)chunk[chunk_pos * 2 + 0] * (1.0f / 32768.0f);       /* la mezcla es estereo (la musica HD lo usa) */
    rs_curR = (float)chunk[chunk_pos * 2 + 1] * (1.0f / 32768.0f);
    chunk_pos++;
}

static void fill_block(float *out)
{
    const float step = 44100.0f / 48000.0f;
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++) {
        while (rs_ph >= 1.0f) { rs_ph -= 1.0f; next_input(); }
        out[i * 2 + 0] = rs_prevL + (rs_curL - rs_prevL) * rs_ph;
        out[i * 2 + 1] = rs_prevR + (rs_curR - rs_prevR) * rs_ph;
        rs_ph += step;
    }
}

static void audio_entry(void *arg)
{
    (void)arg;
    audioPortParam par;
    audioPortConfig cfg;
    u32 port;

    if (audioInit() != 0) { printf("JARONA: audioInit fallo\n"); sysThreadExit(1); }
    memset(&par, 0, sizeof par);
    par.numChannels = AUDIO_PORT_2CH;
    par.numBlocks   = AUDIO_BLOCK_8;
    par.attrib      = 0;
    par.level       = 1.0f;
    if (audioPortOpen(&par, &port) != 0) { printf("JARONA: audioPortOpen fallo\n"); sysThreadExit(1); }
    if (audioGetPortConfig(port, &cfg) != 0) { printf("JARONA: audioGetPortConfig fallo\n"); sysThreadExit(1); }
    if (audioPortStart(port) != 0) { printf("JARONA: audioPortStart fallo\n"); sysThreadExit(1); }
    audio_ok = 1;

    volatile u64 *read_idx = (volatile u64 *)(u64)cfg.readIndex;
    float *base = (float *)(u64)cfg.audioDataStart;
    u32 idx = 1;                                                    /* el hardware empieza leyendo el bloque 0 */
    for (;;) {
        if (idx == (u32)*read_idx) { usleep(500); continue; }       /* ya vamos por delante del hardware */
        fill_block(base + 2 * AUDIO_BLOCK_SAMPLES * idx);
        idx = (idx + 1) % AUDIO_BLOCK_8;
    }
}

int plat_audio_ready(void) { return audio_ok; }

/* ===================================================================================== */
/*  Mando y bucle principal                                                               */
/* ===================================================================================== */
typedef struct { int cross, circle, triangle, start, up, down, left, right; } Btns;

static Btns pad_read(void)
{
    Btns b = { 0, 0, 0, 0, 0, 0, 0, 0 };
    padInfo info;
    padData d;
    ioPadGetInfo(&info);
    for (int i = 0; i < MAX_PORT_NUM; i++) {
        if (!info.status[i]) continue;
        if (ioPadGetData(i, &d) != 0 || d.len <= 0) continue;
        b.cross    |= d.BTN_CROSS;
        b.circle   |= d.BTN_CIRCLE;
        b.triangle |= d.BTN_TRIANGLE;
        b.start    |= d.BTN_START;
        b.up       |= d.BTN_UP;
        b.down     |= d.BTN_DOWN;
        b.left     |= d.BTN_LEFT;
        b.right    |= d.BTN_RIGHT;
    }
    return b;
}

int main(void)
{
    printf("JARONA: build ps3 v3 (endian + diagnostico), %s\n",
#if defined(__BIG_ENDIAN__) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
           "big-endian: conversion de datos ACTIVA"
#else
           "little-endian: sin conversion"
#endif
    );
    soft_gfx_init();
    video_init();
    ioPadInit(7);
    atexit(program_exit_callback);
    sysUtilRegisterCallback(0, sysutil_callback, NULL);

    mixer_ensure_init();                                            /* antes de que exista el hilo de audio */
    {
        sys_ppu_thread_t tid;
        int r = sysThreadCreate(&tid, audio_entry, NULL, 900, 0x10000, 0, (char *)"jarona_audio");
        if (r != 0) printf("JARONA: no se pudo crear el hilo de audio (%d)\n", r);
    }

    if (game_load() != 0) printf("JARONA: game_load fallo\n");

    /* tiempo real: el juego va a su velocidad aunque la pantalla sea de 50 Hz o el emulador vaya lento */
    s64 t0 = sysGetSystemTime();
    Btns prev = { 0, 0, 0, 0, 0, 0, 0, 0 };
    while (running) {
        Btns cur = pad_read();
        GameInput in;
        memset(&in, 0, sizeof in);
        in.tap_down   = cur.cross && !prev.cross;
        in.tap_up     = !cur.cross && prev.cross;
        in.swap_down  = (cur.triangle && !prev.triangle) || (cur.circle && !prev.circle);
        in.swap_up    = (!cur.triangle && prev.triangle) || (!cur.circle && prev.circle);
        in.start_down = cur.start && !prev.start;
        in.up_down    = cur.up && !prev.up;
        in.down_down  = cur.down && !prev.down;
        in.left_down  = cur.left && !prev.left;
        in.right_down = cur.right && !prev.right;
        prev = cur;
        game_frame((uint32_t)((sysGetSystemTime() - t0) / 1000), &in);     /* dibuja y espera al vsync (gfx_end) */
    }
    return 0;
}
