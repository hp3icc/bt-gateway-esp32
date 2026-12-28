"""Servidor DMR (Homebrew) y reflector YSF simulados, con eco.

Guardan cada transmisión y la devuelven al acabar, como un TG de eco.
"""
import hashlib
import os
import socket
import threading
import time

PASSWORD = "clave-dmr"
notes = []                 # lo que fue pasando, para las comprobaciones
deaf = threading.Event()   # simula que el servidor se cae
late = threading.Event()   # simula una Internet irregular


def dmr_server():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 62031))
    salt, call = os.urandom(4), []
    while True:
        p, addr = s.recvfrom(2048)
        if deaf.is_set():
            continue
        if p[:7] == b"RPTPING":
            s.sendto(b"MSTPONG" + p[7:11], addr)
        elif p[:5] == b"RPTCL":
            notes.append("dmr adiós")
        elif p[:4] == b"RPTL":
            s.sendto(b"RPTACK" + salt, addr)
        elif p[:4] == b"RPTK":
            good = p[8:] == hashlib.sha256(salt + PASSWORD.encode()).digest()
            notes.append(f"dmr clave {'bien' if good else 'mal'}")
            s.sendto((b"RPTACK" if good else b"MSTNAK") + p[4:8], addr)
        elif p[:4] in (b"RPTC", b"RPTO"):
            notes.append(f"dmr {p[:4].decode()} {len(p)} "
                         + p[8:40].decode().strip())
            s.sendto(b"RPTACK" + p[4:8], addr)
        elif p[:4] == b"DMRD":
            call.append((time.monotonic(), p))
            last.update(p=p, s=s, addr=addr)
            if p[15] & 0x3F == 0x22:
                threading.Thread(target=echo, args=(
                    s, addr, call, .06, dmr_echo), daemon=True).start()
                call = []


rooms = []                 # (cierre, FICH) de lo recibido por YSF
last = {}                  # último paquete y a quién responder


def kerchunk():
    """Alguien pulsa y suelta: un paquete de voz y el cierre."""
    p, s, addr = last["p"], last["s"], last["addr"]
    for kind in (0xA1, 0x90, 0xA2):
        s.sendto(p[:15] + bytes((kind,)) + b"KERC" + p[20:], addr)


def dmr_echo(p):
    return p[:5] + (7140099).to_bytes(3, "big") + p[8:16] + b"ECO1" + p[20:]


def ysf_echo(p):
    return p[:4] + b"ECO       " + b"HP3ECO    " + p[24:]


def echo(s, addr, call, period, change):
    kinds = [p for _, p in call]
    t = [a for a, _ in call]
    gaps = [b - a for a, b in zip(t, t[1:])]
    notes.append(f"{kinds[0][:4].decode()} paquetes={len(kinds)} "
                 f"mayor pausa={max(gaps) * 1000:.0f} ms")
    time.sleep(1)
    start = time.monotonic()
    for i, p in enumerate(kinds):
        # uno de cada diez llega 200 ms tarde, y los siguientes juntos
        extra = .2 if late.is_set() and i % 10 == 9 else 0
        time.sleep(max(0, start + i * period + extra - time.monotonic()))
        s.sendto(change(p), addr)


def ysf_server():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 42000))
    call = []
    while True:
        p, addr = s.recvfrom(2048)
        if p[:4] == b"YSFP":
            s.sendto(b"YSFPREFLECTOR ", addr)
        elif p[:4] == b"YSFU":
            notes.append("ysf adiós")
        elif p[:4] == b"YSFD":
            call.append((time.monotonic(), p))
            rooms.append((p[34] & 1, p[40:65]))
            if p[34] & 1:
                threading.Thread(target=echo, args=(
                    s, addr, call, .1, ysf_echo), daemon=True).start()
                call = []


def start():
    for f in (dmr_server, ysf_server):
        threading.Thread(target=f, daemon=True).start()
