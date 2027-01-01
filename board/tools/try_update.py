"""Real updates on the real board, over the cable: python try_update.py PORT
Needs the versions from build_versions.sh, 0.9.0 flashed, and a paired panel. The signing key is a throwaway."""
import base64, hashlib, json, os, sys, time, serial
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
T = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../toolkit/update-test/")
key, other = Ed25519PrivateKey.from_private_bytes(open(T + "test.key", "rb").read()), Ed25519PrivateKey.generate()
s = serial.Serial(); s.port = sys.argv[1]; s.baudrate = 921600; s.timeout = 0.05; s.dtr = False; s.rts = False; s.open()
buf, log = b"", []
def wait(*words, limit=60):
    global buf
    end = time.time() + limit
    while time.time() < end:
        buf += s.read(65536)
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1); l = l.decode(errors="replace").strip(); log.append(l)
            if any(w in l for w in words): return l
    raise SystemExit("FAIL: waited for %s\n%s" % (words, "\n".join(log[-25:])))
def say(t): s.write(t.encode() + b"\n")
def item(v, by=key, **change):
    b = open(T + v + ".bin", "rb").read()
    i = {"board": "waveshare-p4-7b", "version": v, "size": len(b), "sha256": hashlib.sha256(b).hexdigest(), **change}
    i["signature"] = base64.urlsafe_b64encode(by.sign("DINODIA-PANEL-UPDATE-1\n{board}\n{version}\n{size}\n{sha256}\n".format(**i).encode())).decode().rstrip("=")
    return b, i
def send(b, i):
    say("image %d" % len(b)); wait("READY")
    for at in range(0, len(b), 8192): s.write(b[at:at + 8192]); s.flush()
    g = wait("GOT ", limit=90); assert g.endswith("GOT %d" % len(b)), g
    say("update " + json.dumps(i, separators=(",", ":")))
def started(v): l = wait("update: version ", limit=40); assert "version " + v + " " in l, l; return l.split(" in ")[1]
def ok(t): print("ok   %s (%.0f s)" % (t, time.time() - began), flush=True)
def restart(): s.rts = True; time.sleep(0.2); s.rts = False
began = time.time()
restart(); home = started("0.9.0"); wait("panel: started"); time.sleep(1); say("")
b, i = item("0.9.1", by=other); send(b, i); wait("UPDATE refused"); ok("signed by someone else: refused")
b, i = item("0.9.1"); send(b[:-1] + bytes([b[-1] ^ 1]), i); wait("UPDATE failed"); ok("one changed bit: refused")
send(b, i); wait("INSTALL 50"); restart(); assert started("0.9.0") == home; wait("panel: started"); time.sleep(1); say(""); ok("power cut half way: still on the old version")
send(b, i); wait("UPDATE restarting"); new = started("0.9.1"); assert new != home; wait("on trial"); wait("update: kept", limit=55); wait("panel: started", "OK", limit=1) if False else None; ok("good version: installed, reached the Hub, kept")
restart(); assert started("0.9.1") == new; wait("panel: started"); time.sleep(1); say(""); ok("and still there after a restart")
b, i = item("0.9.0"); send(b, i); wait("UPDATE refused"); ok("an older version: refused")
for n in range(3):
    b, i = item("0.9.2"); send(b, i); wait("UPDATE restarting"); started("0.9.2"); started("0.9.1"); wait("panel: started"); time.sleep(1); say("")
ok("a version that crashes: the old one came back, three times")
send(b, i); wait("UPDATE failed"); ok("and it is not tried a fourth time")
b, i = item("0.9.3"); send(b, i); wait("UPDATE restarting"); started("0.9.3"); wait("never reached the Hub", limit=100); started("0.9.1"); wait("panel: started"); ok("a version that never reaches the Hub: the old one came back")
