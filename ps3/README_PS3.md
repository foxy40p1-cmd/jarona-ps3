# JARONA! para PS3 (homebrew, PSL1GHT)

Port de la versión de PS2. **`src/game.c` y `src/mixer.c` no cambian**: solo se reescribe la capa de plataforma.

## Estado — leer primero

| Parte | Estado |
|---|---|
| Lógica del juego y mezclador | Los mismos ficheros que en PS2 |
| Rasterizador (`ps3/source/soft_gfx.c`) | **Probado en PC** con el juego y los datos reales (`tests/main_host_ps3.c`): partida completa hasta la escena secreta, capturas correctas |
| Capa de consola (`ps3/source/main_ps3.c`) | **Compila sin avisos** con `-Wall -Wextra` contra las cabeceras reales de PSL1GHT, pero **no se ha enlazado ni ejecutado** (ni en RPCS3 ni en PS3) |
| `ps3/Makefile` | **Sin probar** (no había toolchain de ps3dev donde se preparó) |
| `JARONA.self` / `JARONA.pkg` | **No generados**: los produce el paso de compilar |

Si algo falla, estará en `main_ps3.c` (RSX, audio o mando) o en el Makefile.

## Cómo funciona
- **Gráficos**: el juego se dibuja por software a 854x480 (16:9, `ps3/source/res.h`) en memoria principal. Cada fotograma se copia a memoria de la RSX y la RSX lo escala al televisor: llena la pantalla en 16:9 y deja barras (sin deformar) en 4:3 (transferencia con escalado, como el ejemplo `blitting` de PSL1GHT).
- **Audio**: el mezclador sigue generando 44,1 kHz; un hilo lo remuestrea a 48 kHz (lineal) y lo entrega a `audio.h` en bloques de 256.
- **Mando**: X = tocar, Triángulo/Círculo = cambiar, Start = empezar. Se leen todos los mandos conectados.
- **Tiempo**: reloj real (`sysGetSystemTime`, que se asume en microsegundos), así el juego va a su velocidad aunque la pantalla sea de 50 Hz.
- **Datos**: se buscan en `/dev_hdd0/game/JARO00001/USRDIR/data/`, `/app_home/data/`, `/dev_usb000/JARONA/data/` y `./data/`.

## Cambios recientes (sin probar en consola)
- **16:9**: resolución interna 854x480 (`res.h`). `game.c` se coloca solo según `gfx_width()/gfx_height()`.
- **Escena del árbol lenta**: `blit_rect` usa un camino entero para texturas pixeladas, `put()` sin divisiones y, pasado el fundido, `game.c` ya no dibuja la escena de debajo. En PC: 1,83 ms → 0,22 ms por fotograma.
- **No aparece en el XMB**: el paquete llevaba el `PARAM.SFO` y el icono por defecto del SDK. Ahora hay `ps3/sfo.xml` (CATEGORY=HG) e `ps3/ICON0.PNG` explícitos en el Makefile; el workflow estaba en una carpeta mal escrita (`.github / workflows /`) y no se ejecutaba.

## Menu, opciones, contador y musica HD
- Tras la carga: **Iniciar** / **Opciones** (cruceta + X; Start inicia directamente). Opciones: volumen de musica y de efectos, **Musica HD** (estereo 44,1 kHz, 16 MB, se carga solo al activarla), contador de clics si/no, Volver (O tambien vuelve).
- El contador (esquina superior izquierda) cuenta las pulsaciones de X desde que se pulsa Iniciar. No se guarda al salir.
- `tools/add_menu_assets.py Flowerman_Arrangement.ogg man.ogg` regenera TEX.DAT (texturas del menu) y MUSICA/SECRETO (.ULW normal y _HD.ULW). El Makefile define `JARONA_HD` (en PS2 no existe la opcion HD).

## Compilar (en el PC)
Necesitas ps3dev (toolchain + PSL1GHT). Con Docker:

    docker run --rm -v "$PWD":/src -w /src/ps3 ps3dev/ps3dev:latest make pkg

(o instala `ps3toolchain` y exporta `PS3DEV` y `PSL1GHT`, y ejecuta `make pkg` dentro de `ps3/`).

- `make` → `ps3/JARONA.self`
- `make pkg` → `ps3/JARONA.pkg` (incluye los datos de `../data`)

## Probar en RPCS3 (PC)
1. `make pkg`, y en RPCS3: *File → Install Packages/Raps/Rifs* → `JARONA.pkg`. Aparece en la lista de juegos.
2. Si lo prefieres, *File → Boot Game* con `JARONA.self`; en ese caso deja una carpeta `data/` con los 5 ficheros junto al `.self`.

## Instalar en la PS3 con HEN
1. Copia `JARONA.pkg` a un USB (o por FTP) y instálalo desde *Game → Install Package Files* (con HEN activado, ya que el paquete es homebrew).
2. Aparece en *Game* como «JARONA!».

## Pruebas en PC
    cd tests && gcc -O2 -Wall -Wextra -Wno-misleading-indentation -I../src -o main_host_ps3 \
        main_host_ps3.c ../ps3/source/soft_gfx.c ../src/game.c ../src/mixer.c -lm && ./main_host_ps3

Guarda capturas en `/tmp/snap_*.ppm`.

## Lo más probable que haya que ajustar
1. **Escalado de la RSX** (`present()`): si la imagen sale vacía o deformada, es lo primero que mirar.
2. **Unidades de `sysGetSystemTime`**: si el juego va demasiado rápido o lento, cambia el `/ 1000` del bucle principal.
3. **Audio**: si suena demasiado agudo o grave, revisa la constante de remuestreo `44100.0f / 48000.0f`.
