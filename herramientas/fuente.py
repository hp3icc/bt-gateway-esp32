"""Crea main/font.h con la fuente Spleen (Frederic Cambus, licencia BSD-2).
python3 herramientas/fuente.py /ruta/spleen > main/font.h"""
import sys


def glyphs(path, w, h):
    out, code, rows = {}, None, None
    for line in open(path, encoding="latin-1"):
        if line.startswith("ENCODING"):
            code = int(line.split()[1])
        elif line.startswith("BITMAP"):
            rows = []
        elif line.startswith("ENDCHAR"):
            if 32 <= code <= 126:
                out[code] = rows
            rows = None
        elif rows is not None:
            rows.append(int(line, 16) >> (len(line.strip()) * 4 - w))
    data = []
    for c in range(32, 127):              # por columnas, el bit 0 arriba
        for x in range(w):
            v = sum((out[c][y] >> (w - 1 - x) & 1) << y for y in range(h))
            data += [v >> 8 * i & 255 for i in range((h + 7) // 8)]
    return data


print("/* Spleen, de Frederic Cambus (BSD-2-Clause):\n"
      " * https://github.com/fcambus/spleen\n"
      " * Creado con herramientas/fuente.py: letras 32 a 126, por columnas. */")
print("#pragma once\n#include <stdint.h>")
for w, h in ((6, 12), (12, 24)):
    d = glyphs(f"{sys.argv[1]}/spleen-{w}x{h}.bdf", w, h)
    print(f"\nstatic const uint8_t FONT_{w}X{h}[] = {{")
    for i in range(0, len(d), 16):
        print("    " + ", ".join(map(str, d[i:i + 16])) + ",")
    print("};")
