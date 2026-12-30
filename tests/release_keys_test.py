#!/usr/bin/env python3
"""tools/release/keys.sh makes the keys behind Updraft's own updates, and approve.sh approves with them: with stand-ins for
the windows and the keychain, and throwaway keys.
  release_keys_test.py UPDRAFTCTL"""
import base64
import hashlib
import importlib.util
import json
import pathlib
import shutil
import stat
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
FILE = "Updraft main key.txt"
WINDOWS = """#!/usr/bin/env python3
# Answers what keys.sh asks: a window whose text has $REFUSE in it is cancelled
import os, sys
script, text = sys.stdin.read(), sys.argv[2]
open(os.environ["ASKED"], "a").write(text + "\\n")
if "choose folder" in script: print(os.environ["FOLDER"] + "/")
elif "choose file" in script: print(os.environ["CHOSEN"])
sys.exit(any(word in text for word in os.environ["REFUSE"].split("|")))
"""
KEYCHAIN = """#!/usr/bin/env python3
# A keychain in one file. It notes its arguments, where a key must never be
import json, os, shlex, sys
at = os.environ["KEYCHAIN"]
kept = json.load(open(at)) if os.path.exists(at) else {}
open(at + ".log", "a").write(" ".join(sys.argv[1:]) + "\\n")
args = shlex.split(sys.stdin.read()) if sys.argv[1] == "-i" else sys.argv[1:]
name = args[args.index("-s") + 1]
if args[0].startswith("add"):
    if not os.environ.get("LOCKED"): kept[name] = args[args.index("-w") + 1]
elif name not in kept: sys.exit(44)
elif args[0].startswith("delete"): del kept[name]
else: print(kept[name])
json.dump(kept, open(at, "w"))
"""


def load(ctl):   # the repository, the packages and the stand-in for GitHub are those of the other test
    text = (HERE / "release_approve_test.py").read_text().removesuffix("\nmain()\n")
    spec = importlib.util.spec_from_loader("approving", loader=None)
    module = importlib.util.module_from_spec(spec)
    module.__file__ = str(HERE / "release_approve_test.py")
    sys.argv = [module.__file__, ctl]
    exec(compile(text, module.__file__, "exec"), module.__dict__)
    return module


def main(approving):
    with tempfile.TemporaryDirectory() as folder:
        place = approving.Place(folder)
        stick, keychain, public = place.at / "stick", place.at / "keychain", place.at / "release/keys"
        stick.mkdir()
        for name, text in (("osascript", WINDOWS), ("security", KEYCHAIN)):
            program = place.at / "bin" / name
            program.write_text(text)
            program.chmod(program.stat().st_mode | stat.S_IXUSR)
        place.env |= {"ASKED": str(place.at / "asked"), "KEYCHAIN": str(keychain), "FOLDER": str(stick), "REFUSE": "on this Mac.", "CHOSEN": ""}
        (place.at / "root.pem").write_text("")   # none is built in yet
        place.repository()

        def keys(*args, ok=True, **more):
            return place.run("bash", place.repo / "tools/release/keys.sh", *args, ok=ok, **more)

        def nothing():
            assert not list(stick.iterdir()) and not public.exists(), list(stick.iterdir())
            assert not keychain.exists() or json.loads(keychain.read_text()) == {}

        assert keys("publish", ok=False)[0] and "run release.sh renew" in keys("renew", ok=False)[1]
        assert keys(ok=False, REFUSE="This makes the keys")[0]
        nothing()
        assert keys(ok=False, LOCKED="1")[0]   # the keychain takes nothing: the main key goes again, too
        nothing()

        (place.at / "asked").unlink()
        keys(REFUSE="on this Mac.|second copy")
        asked = (place.at / "asked").read_text()
        assert "That folder is on this Mac" in asked and "Done." in asked, asked
        main_key = (stick / FILE).read_text()
        assert len(base64.b64decode(main_key)) == 64 and (stick / FILE).stat().st_mode & 0o077 == 0
        assert sorted(f.name for f in public.iterdir()) == ["root.pem", "trust.json", "trust.json.sig"]
        first = next(iter(json.loads(keychain.read_text()).values()))
        assert keys(ok=False)[0] and (stick / FILE).read_text() == main_key   # a second time changes nothing

        # Built in, published and approved with: nobody names a key.
        root = "".join(line for line in (public / "root.pem").read_text().splitlines() if "-----" not in line)
        (place.repo / "cmake/UpdraftHome.cmake").write_text(f'set(UPDRAFT_HOME_ROOT "{root}" CACHE STRING "Root")\n')
        place.git("commit", "-qam", "root")
        place.git("push", "-q", "origin", "main")
        place.env["COMMIT"] = place.git("rev-parse", "HEAD")
        keys("publish")
        place.git("fetch", "-q", "origin")
        assert place.git("ls-tree", "--name-only", "origin/updates").split() == ["trust.json", "trust.json.sig"]
        place.files()
        place.approve()

        def good():
            for name in ("channels.json", "catalog.json"):
                place.run(approving.CTL, "verify", place.at / "release/updates" / name, "--root", public / "root.pem", "--trust", public / "trust.json")

        good()

        (place.at / "wrong.txt").write_text(first)
        before = (public / "trust.json").read_bytes()
        there = place.published("trust.json")
        manifests = place.out / "manifests"
        manifest = manifests / "updraft.manifest.json"
        approved = manifest.read_bytes()

        def renew(chosen, ok=True, **more):
            return place.run("bash", place.repo / "tools/release/approve.sh", "renew", ok=ok, CHOSEN=str(chosen), **more)

        assert renew(place.at / "wrong.txt", ok=False)[0]
        manifest.write_bytes(approved.replace(b"1.2.3", b"1.2.4"))   # not what was approved: the main key vouches for nothing else
        assert renew(stick / FILE, ok=False)[0]
        manifest.write_bytes(approved)
        manifest.rename(place.at / "away")
        manifest.with_name(manifest.name + ".sig").rename(place.at / "away.sig")   # neither here nor on GitHub: it would end unnoticed
        code, said = renew(stick / FILE, ok=False)
        assert code and "nothing was changed" in said, said
        (place.at / "away").rename(manifest)
        (place.at / "away.sig").rename(manifest.with_name(manifest.name + ".sig"))
        place.git("fetch", "-q", "origin")
        assert place.published("trust.json") == there
        assert (public / "trust.json").read_bytes() == before and next(iter(json.loads(keychain.read_text()).values())) == first

        old = place.published("catalog.json")
        origin = place.at / "origin.git"
        hook = origin / "hooks/pre-receive"   # renewed, but not published ...
        hook.write_text("#!/bin/sh\nexit 1\n")
        hook.chmod(0o755)
        assert renew(stick / FILE, ok=False)[0]
        second = next(iter(json.loads(keychain.read_text()).values()))
        assert second != first and place.published("trust.json") == there
        hook.unlink()
        asked = (place.at / "asked").read_text()
        _, said = renew(place.at / "wrong.txt")   # ... so it goes on, and asks for no key again
        assert "Going on from there" in said and (place.at / "asked").read_text() == asked, said
        assert next(iter(json.loads(keychain.read_text()).values())) == second
        place.git("fetch", "-q", "origin")
        good()

        def signers(text):
            return {s["key"] for s in text["signatures"]}

        now = signers(place.published("channels.json.sig"))
        assert not now & signers(old["packages"][0]["grant"])
        assert all(signers(p["grant"]) == now for p in place.published("catalog.json")["packages"])
        kept = place.published("trust.json")["kept"]["release"]   # so the release counts after the old certificate, too
        assert hashlib.sha256(approved).hexdigest() in kept and len(kept) == len(list(manifests.glob("*.manifest.json"))), kept
        shutil.rmtree(place.out / "manifests")
        place.approve()
        good()

        said = (place.at / "keychain.log").read_text()
        assert first not in said and main_key.strip() not in said


if sys.platform == "darwin":
    main(load(sys.argv[1]))
