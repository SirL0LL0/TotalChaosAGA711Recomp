"""prova_rete.py - un giocatore collegato finto, per provare il gioco in rete
senza finestre: si collega a chi ospita (amiga_rete.c), ricostruisce i quadri,
conta i byte ricevuti, salva l'ultimo quadro in BMP e, se ha il controllo
(AMIGA_RETE_COMANDO=1 da chi ospita), manda i clic della lista.

Uso: python tools/prova_rete.py <host:porta> <secondi> <uscita.bmp> [x,y,sec ...]
     (x,y,sec: un clic in x,y del video dopo sec secondi)
"""
import os
import socket
import struct
import sys
import time


def varint(d, i):
    x = sh = 0
    while True:
        b = d[i]; i += 1
        x |= (b & 0x7F) << sh; sh += 7
        if not b & 0x80:
            return x, i


def lz_espandi(d, n):
    """come lz_espandi di amiga_rete.c"""
    out = bytearray()
    i = 0
    while True:
        lit, i = varint(d, i)
        out += d[i:i + lit]; i += lit
        l, i = varint(d, i)
        if not l:
            break
        dist, i = varint(d, i)
        if dist >= l:
            out += out[-dist:len(out) - dist + l]
        else:                                     # copia sovrapposta: il motivo si ripete
            motivo = out[-dist:]
            out += (motivo * (l // dist + 1))[:l]
    return bytes(out[:n]).ljust(n, b"\0")


def main():
    host, porta = sys.argv[1].rsplit(":", 1)
    durata, uscita = float(sys.argv[2]), sys.argv[3]
    clic = [tuple(float(v) for v in a.split(",")) for a in sys.argv[4:]]
    s = socket.create_connection((host, int(porta)), timeout=10)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    mago = int(os.environ.get("TC_MAGO", "0"))          # il mago chiesto (0 = lo sceglie chi ospita)
    s.sendall(struct.pack("<BI", 1, 37) + struct.pack("<I", 1) + b"Prova".ljust(32, b"\0") + bytes([mago]))
    s.settimeout(0.05)
    buf = b""
    w = h = 0
    video = None
    tot = {"video": 0, "audio": 0}
    quadri = chiavi = 0
    stato = None
    t0 = time.time()
    while time.time() - t0 < durata:
        ora = time.time() - t0
        for c in list(clic):
            if ora >= c[2]:
                x, y = int(c[0]), int(c[1])
                for tasti in (0, 1, 1, 0):
                    s.sendall(struct.pack("<BIhhB", 6, 5, x, y, tasti))
                    time.sleep(0.1)
                clic.remove(c)
        try:
            d = s.recv(1 << 20)
            if not d:
                break
            buf += d
        except socket.timeout:
            continue
        while len(buf) >= 5:
            tipo, n = struct.unpack("<BI", buf[:5])
            if len(buf) < 5 + n:
                break
            m, buf = buf[5:5 + n], buf[5 + n:]
            if tipo == 3:
                tot["video"] += n + 5
                nw, nh, chiave = struct.unpack("<HHB", m[:5])
                if (nw, nh) != (w, h) or chiave:
                    w, h = nw, nh
                    video = bytes(w * h * 4)
                    chiavi += chiave
                x = lz_espandi(m[5:], w * h * 4)
                video = (int.from_bytes(video, "little") ^ int.from_bytes(x, "little")).to_bytes(w * h * 4, "little")
                quadri += 1
            elif tipo == 4:
                tot["audio"] += n + 5
            elif tipo == 5:
                stato = (m[0], [m[1 + 32 * p:33 + 32 * p].split(b"\0")[0].decode("latin-1") for p in range(8)])
    secondi = time.time() - t0
    print("quadri %d (%d interi) in %.1f s; video %.1f kB a quadro; audio %.0f kB/s; stato %s" % (
        quadri, chiavi, secondi, tot["video"] / max(quadri, 1) / 1024, tot["audio"] / secondi / 1024, stato))
    if w:
        righe = b"".join(video[y * w * 4:(y + 1) * w * 4] for y in range(h - 1, -1, -1))
        intest = struct.pack("<2sIHHI", b"BM", 54 + len(righe), 0, 0, 54) + \
            struct.pack("<IiiHHIIiiII", 40, w, h, 1, 32, 0, len(righe), 2835, 2835, 0, 0)
        open(uscita, "wb").write(intest + righe)


if __name__ == "__main__":
    main()
