"""El flasheador web (docs/index.html) en Chromium, contra un ESP32 emulado en
modo de grabacion. python3 tests/test_flasher.py /ruta/qemu-system-xtensa"""
import http.server
import os
import random
import re
import socket
import subprocess
import sys
import threading
import time
import zipfile

from playwright.sync_api import sync_playwright

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
QEMU, FLASH = sys.argv[1], "/tmp/flasher.bin"
SIZE = 4 * 1024 * 1024
version = re.search(r'PROJECT_VER "(.*?)"', open(ROOT + "/CMakeLists.txt").read())[1]
page_html = open(ROOT + "/docs/index.html", "rb").read()
ours = open(f"{ROOT}/firmware/bt-gateway-esp32-{version}-zum.bin", "rb").read()
fails, chip, uart, spoil = 0, None, None, 0


def check(what, ok):
    global fails
    fails += not ok
    print("BIEN  " if ok else "FALLO ", what, flush=True)


def power(data=None):
    """Enciende la placa, con esa memoria si se da."""
    global chip, uart
    off()
    if data is not None:
        open(FLASH, "wb").write(data)
    server = socket.create_server(("127.0.0.1", 0))
    chip = subprocess.Popen(
        [QEMU, "-machine", "esp32", "-display", "none", "-monitor", "none",
         "-drive", f"file={FLASH},if=mtd,format=raw",
         "-global", "driver=esp32.gpio,property=strap_mode,value=0x0f",
         "-serial", "tcp:127.0.0.1:%d" % server.getsockname()[1]],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    uart = server.accept()[0]
    uart.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    uart.settimeout(0.02)


def off():
    global chip
    if chip:
        time.sleep(.3)
        chip.terminate()
        chip.wait()
        uart.close()
        chip = None


def memory():
    off()
    return open(FLASH, "rb").read()


class Bridge(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reply(self, body, kind="application/octet-stream"):
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        global spoil
        if self.path == "/":
            return self.reply(page_html, "text/html; charset=utf-8")
        try:
            data = uart.recv(65536)
        except OSError:
            data = b""
        if spoil and len(data) > 500:         # un byte malo por el camino
            spoil -= 1
            i = next(i for i in range(200, len(data))
                     if data[i] not in (0xC0, 0xDB, 0xDC, 0xDD))
            data = data[:i] + b"\x11" + data[i + 1:]
        self.reply(data)

    def do_POST(self):
        data = self.rfile.read(int(self.headers["Content-Length"]))
        try:
            uart.sendall(data)
        except OSError:
            pass
        self.reply(b"")


MOCK = """
class Port {
  async open() {
    this.on = true;
    this.readable = new ReadableStream({ pull: async (c) => {
      while (this.on) {
        const b = new Uint8Array(await (await fetch('/rx')).arrayBuffer());
        if (b.length) { c.enqueue(b); return; }
      } } }, { highWaterMark: 0 });
    this.writable = new WritableStream({ write: (b) =>
      fetch('/tx', { method: 'POST', body: b }) });
  }
  async close() { this.on = false; }
  async setSignals() {}
  getInfo() { return { usbVendorId: 0x1a86, usbProductId: 0x7523 }; }
}
Object.defineProperty(navigator, 'serial', { value: {
  requestPort: async () => new Port(), addEventListener() {} } });
"""
web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Bridge)
threading.Thread(target=web.serve_forever, daemon=True).start()
URL = f"http://127.0.0.1:{web.server_address[1]}/"

rnd = random.Random(3)
original = bytearray(b"\xff" * SIZE)          # una placa con otro firmware
original[0x1000:0x5000] = b"\xe9" + rnd.randbytes(0x3FFF)
original[0x9000:0xA000] = rnd.randbytes(0x1000)
original[0x10000:0xA0000] = rnd.randbytes(0x90000)
original[0x300000:0x310000] = rnd.randbytes(0x10000)
original = bytes(original)

quick = "rapida" in sys.argv                  # solo los problemas
with sync_playwright() as p:
    browser = p.chromium.launch()
    context = browser.new_context(bypass_csp=True, accept_downloads=True)
    context.add_init_script(MOCK)
    g = context.new_page()
    errors = []
    g.on("pageerror", lambda e: errors.append(str(e)))
    answers = []
    g.on("dialog", lambda d: d.accept() if answers.pop(0) else d.dismiss())

    def said(text, seconds=400):
        try:
            g.wait_for_function("t => document.getElementById('said').textContent"
                                ".includes(t)", arg=text, timeout=seconds * 1000)
        except Exception:
            print("   dice:", g.inner_text("#said"))
            return False
        return True

    def connect():
        g.goto(URL)
        g.click("#connect")
        return said("Placa conectada", 60)

    print("--- placa con el firmware original")
    power(original)
    check("conecta", connect())
    check("sabe que es otro firmware", "otro" in g.inner_text("#now"))
    check("no deja instalar sin copia", g.is_disabled("#install") and
          g.is_hidden("#update"))
    g.screenshot(path="/tmp/flasher.png", full_page=True)
    spoil = 1
    start = time.time()
    with g.expect_download(timeout=600000) as d:
        g.click("#backup")
        check("avanza", said("Leyendo la placa", 30))
        check("mientras lee, no deja hacer otra cosa", g.is_disabled("#restore"))
    copy = d.value.path()
    name = d.value.suggested_filename
    check(f"copia identica, aun con un error por el camino ({name}, "
          f"{time.time() - start:.0f} s)", open(copy, "rb").read() == original
          and spoil == 0)
    check("con la copia, ya deja instalar", said("Copia comprobada", 10) and
          g.is_enabled("#install"))
    g.click("#install")
    check("instala", said("Instalado"))
    now = memory()
    check("en la placa esta lo nuestro", now[:len(ours)] == ours)

    print("--- actualizar")
    config = b"ajustes" + rnd.randbytes(500)
    old = bytearray(now)
    old[0x9000:0x9000 + len(config)] = config
    old[0x40000:0x40100] = bytes(256)         # otra version
    power(bytes(old))
    check("conecta", connect())
    check("reconoce la version", version in g.inner_text("#now"))
    check("ofrece actualizar", g.is_visible("#update"))
    g.click("#update")
    check("actualiza", said("Actualizado"))
    now = memory()
    check("programa nuevo y ajustes intactos",
          now[0x10000:len(ours)] == ours[0x10000:] and
          now[0x9000:0x9000 + len(config)] == config)

    print("--- restaurar")
    power()
    connect()
    small = "/tmp/no-es.bin"
    open(small, "wb").write(ours[0x10000:])   # solo el programa
    g.set_input_files("#file", small)
    g.click("#restore")
    check("rechaza un archivo que no es una copia", said("No he cambiado nada", 10))
    good = "/tmp/" + name
    open(good, "wb").write(original)
    other = "/tmp/zum-original-aabbccddeeff.bin"
    open(other, "wb").write(original)
    g.set_input_files("#file", other)
    answers.append(False)
    g.click("#restore")
    g.wait_for_timeout(1500)
    check("pregunta si la copia es de otra placa", not answers and
          g.is_enabled("#restore"))
    g.set_input_files("#file", good)
    g.click("#restore")
    check("restaura", said("Restaurado"))
    check("la memoria es identica a la original", memory() == original)

    print("--- el .bin de ZUM Radio, mas corto y desde 0")
    vendor = bytearray(original[:0xA0000])
    vendor[0x8000:0x8002] = b"\xaa\x50"
    open("/tmp/zumambev1.4.bin", "wb").write(vendor)
    power(now)                                # con bt-gateway y sus ajustes
    connect()
    g.set_input_files("#file", "/tmp/zumambev1.4.bin")
    g.click("#restore")
    check("lo graba", said("Restaurado el firmware"))
    check("y no queda nada de lo anterior", memory() ==
          bytes(vendor) + b"\xff" * (SIZE - len(vendor)))

    print("--- el zip de ZUM Radio, sin descomprimir")
    z = "/tmp/zumambev1.4_.zip"
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as f:
        f.writestr("zumambev1.4/esptool.exe", b"MZ" + rnd.randbytes(300000))
        f.writestr("zumambev1.4/zumambev1.4.bin", bytes(vendor))
    power(now)
    connect()
    bad = bytearray(open(z, "rb").read())
    bad[len(bad) // 2] ^= 0xFF
    open("/tmp/malo.zip", "wb").write(bad)
    with zipfile.ZipFile("/tmp/vacio.zip", "w") as f:
        f.writestr("esptool.exe", b"MZ")
    for wrong in "/tmp/malo.zip", "/tmp/vacio.zip":
        g.evaluate("document.getElementById('said').textContent = ''")
        g.set_input_files("#file", wrong)
        g.click("#restore")
        check("rechaza " + wrong, said("No he cambiado nada", 10))
    g.set_input_files("#file", z)
    g.click("#restore")
    check("graba el .bin del zip", said("Restaurado el firmware"))
    check("y la memoria es la del .bin", memory() ==
          bytes(vendor) + b"\xff" * (SIZE - len(vendor)))

    print("--- problemas")
    power(original)
    g.goto(URL)
    chip.kill()                               # nadie contesta
    g.click("#connect")
    check("sin placa: lo explica y deja reintentar", said("no responde", 90) and
          (g.wait_for_timeout(5000) or g.is_enabled("#connect")))
    plain = browser.new_context().new_page()  # sin puerto serie
    plain.add_init_script("delete Navigator.prototype.serial")
    plain.goto(URL)
    check("navegador sin USB: lo dice",
          "Chrome o Edge" in plain.inner_text("#said"))
    check("sin errores en la pagina: " + str(errors), not errors)
    browser.close()
off()
print("FALLOS:", fails)
sys.exit(fails != 0)
