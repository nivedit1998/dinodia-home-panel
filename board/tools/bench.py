"""Drives a test build over the USB cable: python bench.py PORT command [command ...]
Commands: "tap 200 360", "drag 900 300 500 300", "stats", "shot FILE.png", "wait MS", "log" (what it said while starting)"""
import struct, sys, time, zlib, serial
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 921600; s.timeout = 0.2; s.dtr = False; s.rts = False; s.open()
def lines(until, limit):
    end = time.time() + limit; buf = b""
    while time.time() < end:
        buf += s.read(65536)
        *full, buf = buf.split(b"\n")
        for l in full:
            l = l.decode(errors="replace").rstrip("\r"); yield l
            if l == until: return
    raise SystemExit("no answer: %s" % until)
def png(path, runs, deep, w=1024, h=600):
    px = bytearray()
    for r in runs:
        n, v = (int(x, 16) for x in r.split(":"))
        px += bytes((v >> 16, v >> 8 & 255, v & 255)) * n if deep else bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)) * n
    if len(px) != w * h * 3: raise SystemExit("damaged picture: %d" % len(px))
    raw = b"".join(b"\0" + bytes(px[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    part = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">2I5B", w, h, 8, 2, 0, 0, 0)) + part(b"IDAT", zlib.compress(raw)) + part(b"IEND", b""))
# opening the port restarts the board
log, end = b"", time.time() + 8
while time.time() < end and b"panel: started" not in log: log += s.read(4096)
time.sleep(0.5); s.write(b"\n"); time.sleep(0.2)
for c in sys.argv[2:]:
    if c.startswith("wait "): time.sleep(int(c[5:]) / 1000); continue
    if c == "log": print(log.decode(errors="replace")); continue
    s.reset_input_buffer()
    s.write((c.split()[0] if c.startswith("shot") else c).encode() + b"\n")
    got = list(lines("OK", 40))
    if c.startswith("shot"):
        at = [i for i, l in enumerate(got) if l.startswith("SHOT")][0]
        png(c.split(None, 1)[1], "".join(got[at + 1:got.index("END")]).strip(",").split(","), got[at].endswith("3"))
    else:
        for l in got:
            if l != "OK": print(l)
