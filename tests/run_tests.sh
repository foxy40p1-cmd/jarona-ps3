#!/bin/sh
# Pruebas en PC (no necesitan PS2SDK): mezclador de audio + secuencia completa del juego con renderizado por software.
set -e
cd "$(dirname "$0")"
gcc -O2 -Wall -Wextra -o test_mixer test_mixer.c ../src/mixer.c -lm && ./test_mixer
gcc -O2 -Wall -Wextra -o test_mixer_hd test_mixer_hd.c ../src/mixer.c -lm && ./test_mixer_hd
# (main_host.c es la prueba original de PS2; ya no enlaza con game.c por faltarle plat_async_*, se sustituye por main_host_ps3.c)
echo "Capturas en /tmp/snap_*.ppm"
# Rasterizador de PS3 (mismo juego, renderizado con ps3/source/soft_gfx.c)
gcc -O2 -Wall -Wextra -Wno-misleading-indentation -DJARONA_HD -I../src -o main_host_ps3 main_host_ps3.c ../ps3/source/soft_gfx.c ../src/game.c ../src/mixer.c -lm && ./main_host_ps3 | tail -3
