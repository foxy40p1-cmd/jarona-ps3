#!/usr/bin/env python3
"""
Anade a data/ lo que necesitan el menu, el contador de clics y la musica HD:

  data/TEX.DAT          + texturas del menu (se reemplazan si ya existen: se puede ejecutar varias veces)
  data/MUSICA.ULW       musica estandar    (mu-law 8 bits, mono, 22050 Hz)      <- Flowerman_Arrangement.ogg
  data/MUSICA_HD.ULW    musica HD          (mu-law 8 bits, ESTEREO, 44100 Hz)   <- Flowerman_Arrangement.ogg
  data/SECRETO.ULW      pista secreta      (mono, 22050 Hz)                     <- man.ogg
  data/SECRETO_HD.ULW   pista secreta HD   (estereo, 44100 Hz)                  <- man.ogg

Uso:  python3 tools/add_menu_assets.py Flowerman_Arrangement.ogg man.ogg
Requiere: Pillow y ffmpeg.
"""
import os, struct, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

if len(sys.argv) != 3:
    sys.exit(__doc__)
MUSIC_SRC, SECRET_SRC = sys.argv[1], sys.argv[2]
DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")

# ---------------- TEX.DAT existente ----------------
raw = open(os.path.join(DATA, "TEX.DAT"), "rb").read()
assert raw[:4] == b"JTEX"
n = struct.unpack("<I", raw[4:8])[0]
tex = {}
order = []
for i in range(n):
    nm, w, h, off, size = struct.unpack("<16sIIII", raw[8 + i * 32: 8 + i * 32 + 32])
    nm = nm.split(b"\0")[0].decode()
    tex[nm] = Image.frombytes("RGBA", (w, h), raw[off:off + size])
    order.append(nm)

# ---------------- textos (mismo estilo que convert_assets.py) ----------------
FONT = next(p for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "C:/Windows/Fonts/arialbd.ttf",
                        "/Library/Fonts/Arial Bold.ttf", "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf") if os.path.exists(p))
BROWN, CREAM = (59, 31, 0, 255), (255, 243, 166, 255)


def text_img(txt, size, k, color=BROWN, shadow=None):
    f = ImageFont.truetype(FONT, size)
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    l, t, r, b = probe.textbbox((0, 0), txt, font=f)
    im = Image.new("RGBA", (r - l + 2, b - t + 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.fontmode = "1"
    if shadow:
        d.text((1 - l, 1 - t), txt, font=f, fill=shadow)
    d.text((-l, -t), txt, font=f, fill=color)
    return im.resize((im.width * k, im.height * k), Image.NEAREST)


def button(txt, size, k, pressed, pad_x, height):
    t = text_img(txt, size, k)
    bw, bh = t.width + pad_x * 2, height
    im = Image.new("RGBA", (bw, bh + 6), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    oy = 3 if pressed else 0
    sh = 1 if pressed else 4
    d.rounded_rectangle((0, oy + sh, bw - 1, oy + bh - 1 + sh), 10, fill=BROWN)
    d.rounded_rectangle((0, oy, bw - 1, oy + bh - 1), 10, fill=CREAM, outline=BROWN, width=3)
    im.alpha_composite(t, ((bw - t.width) // 2, oy + (bh - t.height) // 2))
    return im


new = {}
# botones del menu: el mismo tamano para los dos, asi quedan alineados
for nm, label in (("m_start", "\u00a1Iniciar!"), ("m_opts", "Opciones")):
    new[nm] = button(label, 10, 3, False, 20, 54)
    new[nm + "_p"] = button(label, 10, 3, True, 20, 54)
w = max(new["m_start"].width, new["m_opts"].width)
for nm in ("m_start", "m_opts"):                       # se centran en un lienzo comun
    for suf in ("", "_p"):
        im = new[nm + suf]
        c = Image.new("RGBA", (w, im.height), (0, 0, 0, 0))
        c.alpha_composite(im, ((w - im.width) // 2, 0))
        new[nm + suf] = c
new["m_hint"] = text_img("Arriba/Abajo: elegir      X: aceptar", 7, 2)
new["o_title"] = text_img("Opciones", 14, 4, BROWN, CREAM)
new["o_hint"] = text_img("Arriba/Abajo: elegir   Izq/Der: cambiar   X: aceptar   O: volver", 8, 2)
for nm, label in (("o_music", "M\u00fasica"), ("o_sfx", "Efectos"), ("o_hd", "M\u00fasica HD"),
                  ("o_cnt", "Contador de clics"), ("o_back", "Volver")):
    new[nm] = text_img(label, 8, 3)
new["v_si"] = text_img("Si", 8, 3)
new["v_no"] = text_img("No", 8, 3)
# contador: "Clics:" y digitos del mismo tamano (para poder dibujar cualquier numero)
new["clics"] = text_img("Clics:", 8, 3, BROWN, CREAM)
digs = [text_img(str(i), 8, 3, BROWN, CREAM) for i in range(10)]
dw, dh = max(d.width for d in digs), max(d.height for d in digs)
for i, d in enumerate(digs):
    c = Image.new("RGBA", (dw, dh), (0, 0, 0, 0))
    c.alpha_composite(d, ((dw - d.width) // 2, dh - d.height))
    new["d%d" % i] = c

for nm, im in new.items():
    if nm not in tex:
        order.append(nm)
    tex[nm] = im.convert("RGBA")

off = 8 + len(order) * 32
entries, blobs = [], []
for nm in order:
    im = tex[nm]
    data = im.tobytes()
    entries.append(struct.pack("<16sIIII", nm.encode(), im.width, im.height, off, len(data)))
    blobs.append(data)
    off += len(data)
with open(os.path.join(DATA, "TEX.DAT"), "wb") as f:
    f.write(b"JTEX" + struct.pack("<I", len(order)))
    for e in entries:
        f.write(e)
    for b in blobs:
        f.write(b)
print("TEX.DAT: %d texturas (%d nuevas), %.2f MB" % (len(order), len(new), off / 1048576))

# ---------------- audio ----------------
import numpy as np


def decode(src, ac, ar, af=None):
    cmd = ["ffmpeg", "-v", "error", "-i", src] + (["-af", af] if af else []) + ["-ac", str(ac), "-ar", str(ar), "-f", "s16le", "-"]
    return np.frombuffer(subprocess.check_output(cmd), dtype="<i2").astype(np.float64)


def match_gain(src):
    """El mono (normal) y el estereo (HD) deben sonar igual de fuerte: ffmpeg mezcla a mono promediando los canales,
    y si una pista esta muy a un lado (como 'man') el mono saldria mucho mas bajo."""
    st = decode(src, 2, 44100)
    mo = decode(src, 1, 22050)
    rms_st, rms_mo = np.sqrt(np.mean(st ** 2)), np.sqrt(np.mean(mo ** 2))
    g = rms_st / rms_mo if rms_mo > 0 else 1.0
    g = min(g, 30000.0 / max(1.0, np.abs(mo).max()))        # sin recortar
    return max(g, 1.0) if g < 1.0 else g


for src, name in ((MUSIC_SRC, "MUSICA"), (SECRET_SRC, "SECRETO")):
    g = match_gain(src)
    for suffix, ac, ar, af in (("", "1", "22050", "volume=%.4f" % g), ("_HD", "2", "44100", None)):
        dst = os.path.join(DATA, name + suffix + ".ULW")
        cmd = ["ffmpeg", "-y", "-v", "error", "-i", src] + (["-af", af] if af else []) + ["-ac", ac, "-ar", ar, "-f", "mulaw", dst]
        subprocess.check_call(cmd)
        secs = os.path.getsize(dst) / (int(ac) * int(ar))
        print("%s: %.1f s, %.2f MB%s" % (os.path.basename(dst), secs, os.path.getsize(dst) / 1048576, ("  (ganancia mono x%.2f)" % g) if not suffix else ""))
