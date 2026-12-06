/* Resolucion interna del juego en PS3: 16:9 (854x480 = 480p panoramico).
 * Game.c se coloca solo segun gfx_width()/gfx_height(), asi que basta cambiarla aqui.
 * La RSX escala luego el fotograma a la resolucion real del televisor (720p/1080p). */
#ifndef JARONA_RES_H
#define JARONA_RES_H
#define GW 854
#define GH 480
#endif
