"""confronta_foto.py - le foto di due giri di prova_foto.py: quali sono
diverse, da quale quadro, quanti pixel e in che rettangolo.

Uso: python tools/confronta_foto.py <cartella A> <cartella B>
"""
import os
import re
import sys


def pixel(p):
    d = open(p, "rb").read()
    o = int.from_bytes(d[10:14], "little")
    return d[o:]


def main():
    a, b = sys.argv[1], sys.argv[2]
    foto = sorted((f for f in os.listdir(a) if re.match(r"foto_\d+\.bmp$", f)), key=lambda f: int(f[5:-4]))
    uguali = diverse = 0
    for f in foto:
        pb = os.path.join(b, f)
        if not os.path.exists(pb):
            print(f, "manca in", b)
            continue
        x, y = pixel(os.path.join(a, f)), pixel(pb)
        if x == y:
            uguali += 1
            continue
        diverse += 1
        # 640 x 512 a 32 bit dal basso (le foto di salva_bmp)
        d = [i // 4 for i in range(0, min(len(x), len(y)), 4) if x[i:i + 4] != y[i:i + 4]]
        xs = [p % 640 for p in d]
        ys = [511 - p // 640 for p in d]
        print("%s: %d pixel diversi, x %d-%d y %d-%d" % (f, len(d), min(xs), max(xs), min(ys), max(ys)) if d
              else "%s: diverse" % f)
    print("uguali %d, diverse %d" % (uguali, diverse))


if __name__ == "__main__":
    main()
