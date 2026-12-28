"""Crea tests/vectores.txt con el codigo de bt-gateway.

El codec de bt-gateway 0.7.7 lleva mal dos valores de rW (posiciones 23 y 25:
deben ser 2, como en emu-ambe-neo); los vectores salen con la tabla corregida.

BTGW_CODEC=/ruta/libbtgwcodec.so python3 tests/vectores.py /ruta/a/bt-gateway
"""
import random
import struct
import sys

sys.path.insert(0, sys.argv[1])
from btgateway import dmr_frames as d, ysf_frames as y  # noqa: E402
from btgateway.codec import Voice  # noqa: E402

rnd = random.Random(7)


def seven(bits):
    return y.pack(list(bits) + [0] * 7).hex()


v = Voice()
voices = []
for n in range(80):
    pcm = struct.pack("<160h", *(rnd.randrange(-9000, 9000)
                                 for _ in range(160)))
    v.reset()
    nine = v.encode_dmr(pcm)
    v.reset()
    bits = v.encode49(pcm)
    voices.append((bits, nine))
    print("ambe", seven(bits), nine.hex())
for src, tg, peer, slot in ((7140001, 71442, 714000177, 2),
                            (7300391, 9, 7300391, 1),
                            (16777215, 16777215, 4294967295, 2)):
    stream = rnd.randrange(1, 1 << 32)
    c = d.Call(src, tg, peer, slot, stream)
    print("dmr", f"{src},{tg},{peer},{slot},{stream}")
    print("dmrc", 1, c.control(1).hex())
    for n in range(14):
        ambe = b"".join(rnd.choice(voices)[1] for _ in range(3))
        print("dmrv", ambe.hex(), c.voice(ambe).hex())
    print("dmrc", 2, c.control(2).hex())
print("login", d.login_config(714000177, "HP3ICC", "BT-Gateway TG71442").hex())
for call, dgid in (("HP3ICC", 77), ("W1AW", 0), ("HP3ICC-RPT", 99)):
    c = y.Call(call, dgid)
    print("ysf", call, dgid)
    print("ysfh", c.header().hex())
    for n in range(130):
        five = [rnd.choice(voices)[0] for _ in range(5)]
        if n < 9 or n > 126:
            print("ysfv", "".join(map(seven, five)), c.voice(five).hex())
        else:
            c.voice(five)
            c.n -= 1
            c.count -= 1
    print("ysfe", c.end().hex())
