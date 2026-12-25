#!/usr/bin/env python3
"""signer.py SIGNER WORK: made-up signed Windows programs against legacy::Authenticode, which the client for Windows 95 uses.
SIGNER is build/macosx-native/signer; WORK a new folder. Needs openssl. Our own authority signs, stamps the time and answers
for what it revoked, on a local port.
signer.py --sign PROGRAM WORK HOST:PORT: only signs a program, as WORK/signed.exe; WORK/www is for that address, WORK/lists for the client."""
import hashlib, http.server, os, pathlib, struct, subprocess, sys, threading, time

ONLY = pathlib.Path(sys.argv[2]).read_bytes() if sys.argv[1] == "--sign" else None
if ONLY: del sys.argv[1]
SIGNER, WORK = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2])
WORK.mkdir(parents=True); os.chdir(WORK); pathlib.Path("www").mkdir()

class Quiet(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a): super().__init__(*a, directory="www")
    def log_message(self, *a): pass
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Quiet); HOST = sys.argv[3] if ONLY else f"127.0.0.1:{server.server_port}"
threading.Thread(target=server.serve_forever, daemon=True).start()

def ssl(*a, data=None): return subprocess.run(["openssl", *map(str, a)], input=data, check=True, capture_output=True).stdout

# ---------- DER ----------
def tlv(tag, *parts):
    b = b"".join(parts); n = len(b)
    head = bytes([n]) if n < 128 else (lambda s: bytes([0x80 | len(s)]) + s)(n.to_bytes((n.bit_length() + 7) // 8, "big"))
    return bytes([tag]) + head + b
def oid(text):
    a = list(map(int, text.split("."))); out = [a[0] * 40 + a[1]]
    for v in a[2:]:
        part = [v & 127]
        while v := v >> 7: part.append(v & 127 | 128)
        out += reversed(part)
    return tlv(6, bytes(out))
def seq(*p): return tlv(0x30, *p)
def setof(*p): return tlv(0x31, *p)
def inside(der):   # what is in it, and what follows
    n, at = der[1], 2
    if n & 128: at += n & 127; n = int.from_bytes(der[2:at], "big")
    return der[at:at + n], der[at + n:]
HASH = {"sha256": "2.16.840.1.101.3.4.2.1", "sha384": "2.16.840.1.101.3.4.2.2", "sha1": "1.3.14.3.2.26"}
def alg(name): return seq(oid(HASH[name]), tlv(5))

# ---------- the authority ----------
DAY = 86400; NOW = int(time.time())
stamp = lambda t: time.strftime("%Y%m%d%H%M%SZ", time.gmtime(t))
pathlib.Path("ca.cnf").write_text(f"""
[ca]\ndefault_ca=d
[d]\ndatabase=index\nserial=serial\nnew_certs_dir=.\ndefault_md=sha256\npolicy=p\nunique_subject=no\ncopy_extensions=none\nstring_mask=utf8only
[p]\ncountryName=optional\norganizationName=optional\ncommonName=supplied
[root]\nbasicConstraints=critical,CA:true\nkeyUsage=critical,keyCertSign,cRLSign
[code]\nextendedKeyUsage=codeSigning\nkeyUsage=critical,digitalSignature\ncrlDistributionPoints=URI:http://{HOST}/ca.crl
[short]\nextendedKeyUsage=codeSigning,1.3.6.1.4.1.311.10.3.13\ncrlDistributionPoints=URI:http://{HOST}/ca.crl
[silent]\nextendedKeyUsage=codeSigning
[lost]\nextendedKeyUsage=codeSigning\ncrlDistributionPoints=URI:http://{HOST}/none.crl
[foreign]\nextendedKeyUsage=codeSigning\ncrlDistributionPoints=URI:http://{HOST}/other.crl
[web]\nextendedKeyUsage=serverAuth\ncrlDistributionPoints=URI:http://{HOST}/ca.crl
[plain]\ncrlDistributionPoints=URI:http://{HOST}/ca.crl
[time]\nextendedKeyUsage=critical,timeStamping
[tsa]\ndefault_tsa=t
[t]\nserial=tserial\ncrypto_device=builtin\nsigner_cert=time.pem\nsigner_key=time.key\nsigner_digest=sha256\ndefault_policy=1.2.3.4\ndigests=sha256,sha384\ness_cert_id_alg=sha256
""")
pathlib.Path("index").write_text(""); pathlib.Path("serial").write_text("1000\n"); pathlib.Path("tserial").write_text("01\n")
def authority(name):
    ssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", name + ".key", "-out", name + ".pem", "-subj", f"/CN={name}", "-days", 3650, "-config", "ca.cnf", "-extensions", "root")
def certificate(name, kind, subject, ca="Root", start=NOW - DAY, end=NOW + 300 * DAY, key="rsa:2048"):
    curve = ["-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256"] if key == "ec" else ["-newkey", key]
    ssl("req", "-new", *curve, "-nodes", "-keyout", name + ".key", "-out", name + ".csr", "-subj", subject, "-config", "ca.cnf")
    ssl("ca", "-batch", "-config", "ca.cnf", "-cert", ca + ".pem", "-keyfile", ca + ".key", "-in", name + ".csr", "-out", name + ".pem", "-notext",
        "-startdate", stamp(start), "-enddate", stamp(end), "-extensions", kind)
def crl(ca, to): ssl("ca", "-config", "ca.cnf", "-gencrl", "-crldays", 30, "-cert", ca + ".pem", "-keyfile", ca + ".key", "-out", "crl.pem"); ssl("crl", "-in", "crl.pem", "-outform", "DER", "-out", "www/" + to)
def der(name): return ssl("x509", "-in", name + ".pem", "-outform", "DER")

# req -config needs its own section
with open("ca.cnf", "a") as f: f.write("[req]\ndistinguished_name=dn\nstring_mask=utf8only\n[dn]\n")
authority("Root"); authority("Other")
ACME = "/C=US/O=ACME, Inc./CN=ACME, Inc."
certificate("acme", "code", ACME); certificate("ec", "code", ACME, key="ec"); certificate("revoked", "code", ACME)
certificate("old", "code", ACME, start=NOW - 9 * DAY, end=NOW + DAY); certificate("short", "short", ACME, start=NOW - 9 * DAY, end=NOW + DAY)
for kind in ("silent", "lost", "foreign", "web", "plain"): certificate(kind, kind, ACME)
certificate("stranger", "code", ACME, ca="Other"); certificate("time", "time", "/CN=Clock", start=NOW - DAY, end=NOW + 9 * DAY)
crl("Other", "other.crl"); ssl("ca", "-config", "ca.cnf", "-cert", "Root.pem", "-keyfile", "Root.key", "-revoke", "revoked.pem"); crl("Root", "ca.crl")
pathlib.Path("lists").mkdir(); pathlib.Path("lists/signers.pem").write_bytes(pathlib.Path("Root.pem").read_bytes())

# ---------- signed programs ----------
def places(exe):   # of the checksum, and of the entry that says where the signature is
    pe = struct.unpack_from("<I", exe, 60)[0] + 24
    return pe + 64, pe + (144 if exe[pe:pe + 2] == b"\x0b\x02" else 128)
def program(wide=False):
    body = bytearray(b"MZ" + bytes(58) + struct.pack("<I", 128) + bytes(64) + b"PE\0\0" + bytes(20))
    optional = bytearray(240 if wide else 224); struct.pack_into("<H", optional, 0, 0x20B if wide else 0x10B); struct.pack_into("<I", optional, 108 if wide else 92, 16)
    return bytes(body + optional + os.urandom(40000 + (-(len(body) + len(optional) + 40000)) % 8))
def signed(cert, exe, by="sha256", file="sha256", timed=False, more=b"", spoil=None):
    check, entry = places(exe)
    digest = hashlib.new(file, exe[:check] + exe[check + 4:entry] + exe[entry + 8:]).digest()
    content = seq(seq(oid("1.3.6.1.4.1.311.2.1.15"), seq(tlv(3, b"\0"), tlv(0xA0, tlv(0xA2, tlv(0x80))))), seq(alg(file), tlv(4, digest)))
    said = hashlib.new(by, inside(content)[0]).digest()
    attributes = b"".join(sorted([seq(oid("1.2.840.113549.1.9.3"), setof(oid("1.3.6.1.4.1.311.2.1.4"))), seq(oid("1.2.840.113549.1.9.4"), setof(tlv(4, said)))]))
    pathlib.Path("tosign").write_bytes(setof(attributes)); signature = ssl("dgst", "-" + by, "-sign", cert + ".key", "tosign")
    if spoil == "signature": signature = signature[:-1] + bytes([signature[-1] ^ 1])
    c = der(cert); inner = inside(inside(c)[0])[0]; at = inside(inner)[1]   # after the version
    serial = at[:len(at) - len(inside(at)[1])]; rest = inside(inside(at)[1])[1]; issuer = rest[:len(rest) - len(inside(rest)[1])]
    unsigned = more
    if timed:
        pathlib.Path("sig").write_bytes(signature if timed != "other" else b"x"); ssl("ts", "-query", "-data", "sig", "-sha256", "-cert", "-no_nonce", "-out", "q.tsq")
        ssl("ts", "-reply", "-config", "ca.cnf", "-queryfile", "q.tsq", "-token_out", "-out", "t.der")
        unsigned += seq(oid("1.3.6.1.4.1.311.3.3.1"), setof(pathlib.Path("t.der").read_bytes()))
    signer = seq(tlv(2, b"\1"), seq(issuer, serial), alg(by), tlv(0xA0, attributes), seq(oid("1.2.840.113549.1.1.1"), tlv(5)), tlv(4, signature), *([tlv(0xA1, unsigned)] if unsigned else []))
    return seq(oid("1.2.840.113549.1.7.2"), tlv(0xA0, seq(tlv(2, b"\1"), setof(alg(by)), seq(oid("1.3.6.1.4.1.311.2.1.4"), tlv(0xA0, content)), tlv(0xA0, der("Root"), c), setof(signer))))
def packed(exe, p7, hidden=b""):
    data = p7 + hidden; data += bytes(-len(data) % 8); entry = places(exe)[1]; out = bytearray(exe)
    struct.pack_into("<II", out, entry, len(exe), len(data) + 8)
    return bytes(out) + struct.pack("<IHH", len(data) + 8, 0x200, 2) + data

if ONLY:
    ONLY += bytes(-len(ONLY) % 8); pathlib.Path("signed.exe").write_bytes(packed(ONLY, signed("acme", ONLY))); sys.exit()
failed = 0
def case(name, data, want, subject="ACME, Inc.", at=0, lists="lists"):
    global failed
    pathlib.Path("a.exe").write_bytes(data)
    said = subprocess.run([SIGNER, "a.exe", subject, lists, str(at)], capture_output=True, text=True, timeout=60).stdout.strip()
    ok = said == want if want == "good" else want in said and said != "good"
    failed += not ok; print("ok   " if ok else "FAIL ", name, "" if ok else f"-> {said!r}, not {want!r}")

exe = program(); p7 = signed("acme", exe); good = packed(exe, p7)
case("signed", good, "good"); case("whole subject", good, "good", 'CN="ACME, Inc.", O="ACME, Inc.", C=US'); case("elliptic curve", packed(exe, signed("ec", exe)), "good")
wide = program(True); case("64-bit program, SHA-384", packed(wide, signed("acme", wide, "sha384", "sha384")), "good")
case("somebody else", good, "It is signed by ACME, Inc., not by ACME", "ACME"); case("no name asked for", good, "not by", "")
case("not signed", exe, "not signed"); case("no program", b"hello", "cannot be read"); case("cut off", good[:-9], "cannot be read")
for at, what in ((3, "head"), (20000, "middle"), (len(exe) - 1, "last byte")): b = bytearray(good); b[at] ^= 1; case("changed " + what, bytes(b), "changed after")
b = bytearray(good); b[128 + 24 + 64] ^= 1; case("another checksum", bytes(b), "good")
case("something after it", good + b"12345678", "cannot be read"); case("something hidden", packed(exe, p7, b"extra data"), "extra data")
case("signature spoiled", packed(exe, signed("acme", exe, spoil="signature")), "not good")
case("content of another", packed(program(), p7), "changed after")
case("nobody we know", packed(exe, signed("stranger", exe)), "trust its certificate issuer"); case("for a web server", packed(exe, signed("web", exe)), "not made for this"); case("for no purpose", packed(exe, signed("plain", exe)), "not made for this")
case("revoked", packed(exe, signed("revoked", exe)), "was revoked"); case("list not there", packed(exe, signed("lost", exe)), "could not be checked"); case("no list named", packed(exe, signed("silent", exe)), "could not be checked")
case("another's list", packed(exe, signed("foreign", exe)), "not its authority's list")
case("SHA-1 only", packed(exe, signed("acme", exe, "sha1", "sha1")), "SHA-1"); case("SHA-1 and SHA-256", packed(exe, signed("acme", exe, "sha1", "sha1", more=seq(oid("1.3.6.1.4.1.311.2.4.1"), setof(p7)))), "good")
LATER = NOW + 5 * DAY
case("run out", packed(exe, signed("old", exe)), "not valid on that day", at=LATER); case("run out, stamped before", packed(exe, signed("old", exe, timed=True)), "good", at=LATER)
case("a stamp for something else", packed(exe, signed("old", exe, timed="other")), "not valid on that day", at=LATER); case("a stamp that does not help", packed(exe, signed("short", exe, timed=True)), "not valid on that day", at=LATER)
case("the clock is before it", good, "not valid on that day", at=NOW - 30 * DAY); case("no authorities", good, "roots.pem", lists="www")
import random
r = random.Random(1); start = good.index(p7); leaf = der("acme"); at = good.index(leaf)
def broken(ranges, never):   # a few bytes: always an answer, and where all of it counts never a good one
    wrong = 0
    for _ in range(120):
        b = bytearray(good)
        for _ in range(r.randint(1, 4)):
            a, e = r.choice(ranges); k = r.randrange(a, e); b[k] ^= r.randrange(1, 256)
        pathlib.Path("a.exe").write_bytes(b); code = subprocess.run([SIGNER, "a.exe", "ACME, Inc.", "lists"], capture_output=True, timeout=60).returncode
        wrong += code not in ((1,) if never and bytes(b) != good else (0, 1))
    return wrong
for name, ranges, never in (("signature or certificate damaged", [(at, at + len(leaf)), (start + len(p7) - 256, start + len(p7))], True), ("damaged anywhere", [(start, start + len(p7))], False)):
    wrong = broken(ranges, never); failed += wrong > 0; print("FAIL " if wrong else "ok   ", name, wrong or "")
server.shutdown(); server.server_close(); case("nobody answers", good, "could not be checked")
sys.exit(1 if failed else 0)
