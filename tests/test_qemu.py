"""El firmware entero en QEMU: web, ajustes, DMR e YSF, con el AMBE3000
sustituido por el AMBEServer de emu-ambe-neo y un telefono de mentira.

python3 tests/test_qemu.py QEMU build-sim /ruta/ambeserver
"""
import json
import os
import re
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fake_net  # noqa: E402

QEMU, BUILD, AMBE = sys.argv[1:4]
FLASH, WEB = "/tmp/flash.bin", "http://127.0.0.1:8099"
fails = 0


def check(what, ok):
    global fails
    fails += not ok
    print("BIEN  " if ok else "FALLO ", what, flush=True)


def again(b):
    """QEMU no siempre arranca tras un reinicio por programa (no reinicia los
    relojes): se apaga y se enciende, con la misma memoria."""
    time.sleep(1)
    old = b.log
    b.stop()
    b = Board()
    b.log[:0] = old
    b.mark = len(old)
    return b


class Board:
    def __init__(self):
        self.p = subprocess.Popen(
            [QEMU, "-machine", "esp32", "-drive",
             f"file={FLASH},if=mtd,format=raw", "-display", "none",
             "-monitor", "none", "-serial", "stdio", "-nic",
             "user,model=open_eth,hostfwd=tcp:127.0.0.1:8099-:80"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT)
        self.log, self.mark = [], 0
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            self.log.append(line.decode("utf-8", "replace").strip())

    def key(self, c):
        self.p.stdin.write(c.encode())
        self.p.stdin.flush()

    def wait(self, text, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            while self.mark < len(self.log):
                line = self.log[self.mark]
                self.mark += 1
                if re.search(text, line):
                    return line
            time.sleep(0.05)
        print("   no llego:", text, *self.log[-12:], sep="\n      ")
        return ""

    def stop(self):
        self.p.kill()
        self.p.wait()


cookie = ""


def web(path, body=None, kind="application/json"):
    global cookie
    data = None if body is None else json.dumps(body).encode()
    r = urllib.request.Request(WEB + path, data, {
        "Content-Type": kind, "Cookie": cookie})
    try:
        with urllib.request.urlopen(r, timeout=10) as a:
            if a.headers["Set-Cookie"]:
                cookie = a.headers["Set-Cookie"].split(";")[0]
            text = a.read().decode()
            return a.status, json.loads(text) if path != "/" else text
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def heard(board, seconds):
    line = board.wait(r"OYO ([\d.]+) s", seconds)
    m = re.search(r"OYO ([\d.]+) s de voz a (-?\d+) dBFS, (\d+)", line)
    return (float(m[1]), int(m[2]), int(m[3])) if m else (0, -99, 99)


subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32",
                "merge-bin", "--pad-to-size", "4MB", "-o", FLASH,
                "@flash_args"], cwd=BUILD, check=True,
               stdout=subprocess.DEVNULL)
server = subprocess.Popen([AMBE, "-s", "2460", "-m", "4"],
                          stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL)
fake_net.start()
b = Board()
try:
    print("--- arranque")
    check("tiene red", bool(b.wait(r"10.0.2.15 \(DHCP\)", 40)))
    check("prueba del codec", "50 de 50" in b.wait("prueba del codec", 20))
    password = "12345678"

    check("sin pantalla conectada, sigue", any(
        "no hay pantalla" in x for x in b.log))
    print("--- web")
    time.sleep(1)
    s, html = web("/")
    check("la pagina", s == 200 and html.rstrip().endswith("</html>"))
    s, st = web("/api/status")
    check(f"estado sin entrar: {st}", s == 200 and not st["logged"]
          and password not in str(st))
    check("ajustes cerrados sin entrar", web("/api/settings")[0] == 401 and
          web("/api/settings", {"mode": "app-dmr"})[0] == 401)
    check("contraseña mala", web("/api/login", {"password": "x"})[0] == 401)
    check("desde otra pagina no", web(
        "/api/login", {"password": password}, "text/plain")[0] == 401)
    check("entra", web("/api/login", {"password": password})[0] == 200 and
          web("/api/status")[1]["logged"] == 1)
    s, r = web("/api/settings", {"dmr_server": "http://malo"})
    check(f"ajuste malo: {r}", s == 400)

    print("--- DMR")
    s, r = web("/api/settings", {
        "mode": "app-dmr", "callsign": "hp3icc", "dmr_server": "10.0.2.2",
        "dmr_id": "714000177", "dmr_tg": "71442",
        "dmr_password": fake_net.PASSWORD})
    check(f"guarda {r}", s == 200)
    s, r = web("/api/settings")
    check("no devuelve la clave", r["dmr_password_set"] is True and
          fake_net.PASSWORD not in str(r) and r["callsign"] == "HP3ICC")
    check("conecta", bool(b.wait("conectado a DMR", 15)))
    b.key("t")
    check("detecta la voz de la app", bool(b.wait("suena la app", 5)))
    b.wait("fin de transmision", 10)
    b.wait("habla ID 7140099", 5)
    time.sleep(1.5)
    st = web("/api/status")[1]
    check(f"la web dice quien habla: {st['talker']}, {st['state']}",
          st["talker"] == "ID 7140099" and st["state"] == "telefono")
    check(f"la web dice por donde suena la app: {st}", st["music"] == 1)
    h = heard(b, 12)
    check(f"la app oye la voz entera: {h[0]} s a {h[1]} dBFS, {h[2]} huecos",
          2.8 < h[0] < 3.4 and h[1] > -26 and h[2] == 0)
    check("nadie la descarto", not any("descartada" in x for x in b.log))
    print("      " + "; ".join(n for n in fake_net.notes if "pausa" in n))
    b.key("e")
    print("      " + b.wait("tramas,", 5))
    b.key("t")
    b.wait("fin de transmision", 10)
    b.key("c")                        # el telefono se va antes del eco
    check("sin telefono, avisa", bool(b.wait("no hay telefono", 5)))
    b.wait("termino ID", 8)
    b.key("c")

    text = "\n".join(b.log)
    check("se desconecta la pantalla y vuelve, sin afectar a nada",
          "no responde: sigo sin ella" in text and "responde otra vez" in text)
    print("--- YSF")
    s, r = web("/api/settings", {
        "mode": "app-ysf", "ysf_server": "10.0.2.2", "ysf_dgid": "77"})
    check("se despide de DMR y conecta", s == 200 and
          bool(b.wait("conectado a YSF", 15)) and
          "dmr adiós" in fake_net.notes)
    check("elige la sala", bool(b.wait("eligiendo la sala DG-ID 77", 5)))
    h = heard(b, 15)                  # el eco del aviso: silencio
    check(f"el aviso no suena: {h[0]} s", h[0] < 0.2)
    time.sleep(2)
    b.key("T")
    b.wait("fin de transmision", 12)
    h = heard(b, 15)
    check(f"la app oye la voz entera: {h[0]} s a {h[1]} dBFS, {h[2]} huecos",
          4.8 < h[0] < 5.4 and h[1] > -26 and h[2] == 0)
    fake_net.late.set()
    time.sleep(2)
    b.key("T")
    b.wait("fin de transmision", 12)
    h = heard(b, 15)
    fake_net.late.clear()
    check(f"con Internet irregular: {h[0]} s, {h[2]} huecos",
          4.8 < h[0] < 5.4 and h[2] == 0)

    print("--- telefono")
    check("emparejar, desde la web", web(
        "/api/phone", {"action": "pair"})[0] == 200 and
        bool(b.wait("EMPAREJANDO", 3)))
    time.sleep(.5)
    check("la web lo muestra", web("/api/status")[1]["pairing"] == 120)
    check("olvidar", web("/api/phone", {"action": "forget"})[0] == 200 and
          bool(b.wait("OLVIDADO", 3)))
    check("otra cosa, no", web("/api/phone", {"action": "x"})[0] == 400)

    print("--- direccion fija")
    s, r = web("/api/settings", {"net_mode": "fija", "net_ip": "10.0.9.15",
                                 "net_gateway": "10.0.2.2"})
    check(f"si esta mal, no la acepta: {r}", s == 400)
    s, r = web("/api/settings", {
        "brightness": "alto", "net_mode": "fija", "net_ip": "10.0.2.15", "net_mask": "255.255.255.0",
        "net_gateway": "10.0.2.2", "net_dns": "10.0.2.3",
        "web_password": "otra clave larga"})
    check("la acepta y avisa del reinicio", s == 200 and r.get("restart"))
    check("se despide de YSF", bool(b.wait("reinicio", 5)) and
          "ysf adiós" in fake_net.notes)
    b = again(b)
    check("arranca con ella", bool(b.wait(r"10.0.2.15 \(fija\)", 40)))
    check("y conecta", bool(b.wait("conectado a YSF", 30)))
    password = "otra clave larga"
    check("la contraseña de fabrica ya no vale", web(
        "/api/login", {"password": "12345678"})[0] == 401 and
        web("/api/login", {"password": password})[0] == 200)
    s, r = web("/api/settings")
    check("ya no avisa de contraseña de fabrica",
          r["factory_password"] is False and r["brightness"] == "alto")

    print("--- apagar y encender")
    b.stop()
    b = Board()
    check("conserva los ajustes", bool(b.wait("conectado a YSF", 40)))
    s, st = web("/api/status")
    check("pide entrar otra vez", st["logged"] == 0 and
          st["mode"] == "app-ysf")
    b.wait("fin de transmision", 10)
    heard(b, 10)
    web("/api/login", {"password": password})
    check("modo eco", web("/api/settings", {"mode": "eco"})[0] == 200)
    b.wait("modo eco", 3)
    time.sleep(2)
    b.key("t")
    h = heard(b, 15)
    check(f"el eco vuelve entero: {h[0]} s, {h[2]} huecos",
          2.8 < h[0] < 3.4 and h[2] == 0)
    b.key("e")
    print("      " + b.wait("memoria libre", 5))
    check("salir", web("/api/logout", {})[0] == 200 and
          web("/api/settings")[0] == 401)
    for _ in range(5):
        web("/api/login", {"password": "x"})
    check("frena a quien prueba claves",
          web("/api/login", {"password": password})[0] == 429)
    print("--- borrar todo")
    check("sin entrar, no", web("/api/erase", {"sure": True})[0] == 401 and
          web("/api/phone", {"action": "forget"})[0] == 401)
    time.sleep(61)                    # el castigo por probar claves
    check("vuelve a dejar entrar",
          web("/api/login", {"password": password})[0] == 200)
    check("pide confirmacion", web("/api/erase", {})[0] == 400)
    check("borra", web("/api/erase", {"sure": True})[0] == 200)
    check("se reinicia sola", bool(b.wait("borro todos", 5)) and
          bool(b.wait("reinicio", 5)))
    b = again(b)
    check("arranca con DHCP", bool(b.wait(r"\(DHCP\)", 40)))
    time.sleep(2)
    check("contraseña de fabrica", web(
        "/api/login", {"password": "12345678"})[0] == 200)
    s, r = web("/api/settings")
    check("no queda nada", s == 200 and r["callsign"] == "" and
          r["dmr_password_set"] is False and r["mode"] == "eco" and
          r["factory_password"] is True and r["brightness"] == "medio")
    bad = [x for x in b.log if re.search(r"assert|abort", x)]
    check("sin errores internos", not bad)
finally:
    open("/tmp/qemu.log", "w").write("\n".join(b.log))
    b.stop()
    server.kill()
print("FALLOS:", fails)
sys.exit(fails != 0)
