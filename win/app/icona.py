"""Crea icona.ico (PNG dentro un ICO) da un PNG quadrato. Uso: icona.py sorgente.png uscita.ico"""
import struct
import subprocess
import sys
import tempfile

src, out = sys.argv[1:3]
img = []
with tempfile.TemporaryDirectory() as t:
    for s in (16, 32, 48, 256):
        p = f"{t}/{s}.png"
        subprocess.run(["sips", "-s", "format", "png", "-z", str(s), str(s), src, "--out", p],
                       check=True, stdout=subprocess.DEVNULL)
        with open(p, "rb") as f:
            img.append((s, f.read()))
o = 6 + 16 * len(img)
testa, dati = struct.pack("<HHH", 0, 1, len(img)), b""
for s, d in img:
    testa += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(d), o + len(dati))
    dati += d
with open(out, "wb") as f:
    f.write(testa + dati)
