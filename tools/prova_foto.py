"""prova_foto.py - una partita della scimmia (il primo mago umano gioca a caso)
con le foto del quadro a intervalli fissi, per confrontare due build (es. la
parte arm64 e quella x86_64 dell'eseguibile per macOS): con gli stessi
ingressi le foto devono essere uguali.

Uso: python tools/prova_foto.py <cartella> [seme] [quadri] [ogni] [prima]
     (TC_EXE: l'eseguibile, TC_DATI_ORIGINE: il gioco installato, TC_SCIMMIA=0: solo computer,
      TC_PREFISSO: un comando davanti, es. "arch -x86_64")
"""
import os
import random
import shlex
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prove_cpu as pc  # noqa: E402


def main():
    d = os.path.abspath(sys.argv[1])
    seme = int(sys.argv[2]) if len(sys.argv) > 2 else 7
    quadri = int(sys.argv[3]) if len(sys.argv) > 3 else 12000
    ogni = int(sys.argv[4]) if len(sys.argv) > 4 else 250
    prima = int(sys.argv[5]) if len(sys.argv) > 5 else 2500
    # TC_SCIMMIA=0: solo maghi del computer
    pc.UMANO = pc.SCIMMIA = os.environ.get("TC_SCIMMIA", "1") != "0"
    if os.environ.get("TC_UMANO") == "1":            # il primo mago umano, fermo: muovono i computer
        pc.UMANO = True
    pc.QUADRI = quadri
    ing, _ = pc.ingressi(random.Random(seme))
    os.makedirs(os.path.join(d, "RAM"), exist_ok=True)
    dati = os.path.join(d, "dati")
    pc.copia_dati(dati)
    open(os.path.join(d, "ingressi.txt"), "w").write(ing)
    env = dict(os.environ)
    env.update(AMIGA_QUADRI=str(quadri), AMIGA_INGRESSI="@" + os.path.join(d, "ingressi.txt"),
               AMIGA_ORA=str(1792000000 + seme), TC_RAM=os.path.join(d, "RAM"), TC_DATI=dati,
               AMIGA_FOTO="%d-%d/%d" % (prima, quadri, ogni))
    cmd = shlex.split(os.environ.get("TC_PREFISSO", "")) + [pc.EXE]
    with open(os.path.join(d, "out.txt"), "w") as o, open(os.path.join(d, "err.txt"), "w") as e:
        r = subprocess.run(cmd, cwd=d, env=env, stdout=o, stderr=e, timeout=3000)
    print("codice", r.returncode, "in", d)


if __name__ == "__main__":
    main()
