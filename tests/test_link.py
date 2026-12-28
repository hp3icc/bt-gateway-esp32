"""La conexion DMR e YSF de la placa (link.c) contra servidores simulados,
por UDP y a tiempo real. python3 tests/test_link.py"""
import os
import queue
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fake_net  # noqa: E402

EXE = "/tmp/link_client"
subprocess.run(
    ["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter",
     "-Wno-deprecated-declarations", "-fsanitize=address,undefined",
     "-D_GNU_SOURCE", "-I", HERE + "/stubs", "-I", HERE + "/../main",
     HERE + "/link_client.c"]
    + [f"{HERE}/../main/{f}.c" for f in ("link", "settings", "dmr_frames",
                                         "ysf_frames", "ambe_bits")]
    + ["-lcrypto", "-o", EXE], check=True)
fake_net.start()
fails = 0


def check(what, ok):
    global fails
    fails += not ok
    print("BIEN  " if ok else "FALLO ", what, flush=True)


class Client:
    def __init__(self, **settings):
        fake_net.notes.clear()
        fake_net.rooms.clear()
        args = [x for k, v in settings.items() for x in (k, str(v))]
        self.p = subprocess.Popen([EXE, HERE + "/vectores.txt"] + args,
                                  stdin=subprocess.PIPE, text=True,
                                  stdout=subprocess.PIPE, bufsize=1)
        self.lines, self.log = queue.Queue(), []
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            self.lines.put(line.strip())

    def say(self, text):
        self.p.stdin.write(text + "\n")
        self.p.stdin.flush()

    def wait(self, text, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            try:
                line = self.lines.get(timeout=0.1)
            except queue.Empty:
                continue
            self.log.append(line)
            if text in line:
                return line
        print("   no llego:", text, "| ultimo:", self.log[-6:],
              fake_net.notes[-4:])
        return ""

    def end(self):
        self.say("fin")
        return self.p.wait(5)


def gap():
    return max((int(n.split("pausa=")[1].split()[0]) for n in fake_net.notes
                if "pausa=" in n), default=9999)


DMR = dict(mode="app-dmr", callsign="hp3icc", dmr_server="127.0.0.1",
           dmr_id=714000177, dmr_tg=71442, dmr_password=fake_net.PASSWORD)
YSF = dict(mode="app-ysf", callsign="HP3ICC", ysf_server="localhost")

print("--- DMR")
c = Client(**DMR)
check("entra con clave", bool(c.wait("EN LINEA 1", 5)))
check("manda datos y opciones", any("RPTO" in n and "TS2=71442;" in n
                                    for n in fake_net.notes))
c.say("habla 150")
line = c.wait("OIDO", 12)
check("la voz va y vuelve identica: " + line, "150 iguales de 150" in line)
check(f"ritmo de salida parejo (mayor pausa {gap()} ms)", gap() < 85)
c.say("duda 100")
line = c.wait("OIDO", 14)
check("si la app se atasca, rellena y sigue: " + line, "OIDO" in line)
check(f"sin huecos en la red (mayor pausa {gap()} ms)", gap() < 130)
fake_net.kerchunk()
time.sleep(2.5)
c.say("habla 0")                     # queda abierta: se corta con la caida
check("un toque de PTT no molesta a la app",
      not c.wait("OIDO", 1) and any("habla ID" in x for x in c.log))
fake_net.deaf.set()
check("se da cuenta de que el servidor cayo", bool(c.wait("se perdio", 45)))
fake_net.deaf.clear()
check("y vuelve a entrar solo", bool(c.wait("EN LINEA 1", 30)))
check("se despide al salir", c.end() == 0 and
      (time.sleep(.2) or any("adi" in n for n in fake_net.notes)))

c = Client(**{**DMR, "dmr_password": "otra"})
check("clave mala: lo dice", bool(c.wait("rechazo la clave", 5)))
c.end()
c = Client(mode="app-dmr", callsign="HP3ICC")
check("sin configurar: dice que falta", bool(c.wait("falta poner el servidor", 3)))
c.end()

print("--- YSF")
c = Client(**YSF, ysf_dgid=77)
check("entra", bool(c.wait("EN LINEA 1", 5)))
check("elige la sala por DG-ID", bool(c.wait("eligiendo la sala", 4)) and
      bool(c.wait("fin de transmision", 4)))
c.wait("OIDO", 5)                    # el eco del aviso
sys.path.insert(0, HERE)
check("el aviso dura 2 s", len(fake_net.rooms) == 22 and fake_net.rooms[-1][0])
c.say("habla 200")
line = c.wait("OIDO", 14)
check("la voz va y vuelve identica: " + line, "200 iguales de 200" in line)
check(f"ritmo de salida parejo (mayor pausa {gap()} ms)", gap() < 130)
fake_net.late.set()
c.say("habla 200")
line = c.wait("OIDO", 14)
check("con Internet irregular llega todo: " + line, "200 iguales de 200" in line)
fake_net.late.clear()
c.end()
c = Client(**{**YSF, "ysf_port": 42999})
check("reflector apagado: lo dice", bool(c.wait("no responde", 12)))
c.end()

print("FALLOS:", fails)
sys.exit(fails != 0)
