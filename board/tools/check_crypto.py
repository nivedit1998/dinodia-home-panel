"""bench.py PORT crypto | python check_crypto.py   checks the board's security code against the Mac's"""
import hashlib, hmac, sys
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils
v = dict(l.split(None, 1) for l in sys.stdin.read().splitlines() if l.split(" ")[0] in ("KEY", "SIG", "HMAC", "SHA256", "SHA1", "RANDOM", "SAVED", "FORGOT"))
v = {k: x.strip() for k, x in v.items()}
pub = serialization.load_der_public_key(bytes.fromhex(v["KEY"]))
def signed(h):
    b = bytes.fromhex(h); pub.verify(utils.encode_dss_signature(int.from_bytes(b[:32], "big"), int.from_bytes(b[32:], "big")), b"panel check", ec.ECDSA(hashes.SHA256())); return True
checks = {"public key is P-256": isinstance(pub.curve, ec.SECP256R1), "signature": signed(v["SIG"]), "HMAC": v["HMAC"] == hmac.new(b"key", b"message", "sha256").hexdigest(),
          "SHA-256": v["SHA256"] == hashlib.sha256(b"abc").hexdigest(), "SHA-1": v["SHA1"] == hashlib.sha1(b"abc").hexdigest()}
if "SAVED" in v: checks |= {"saved key signs the same": signed(v["SAVED"]), "forgotten": v["FORGOT"] == "1"}
for k, ok in checks.items(): print("ok  " if ok else "FAIL", k)
sys.exit(not all(checks.values()))
