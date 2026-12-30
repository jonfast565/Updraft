#!/usr/bin/env python3
"""What the branch `updates` says, for the scripts beside this one:
  approvals.py granted FOLDER PACKAGE REPO [vendor]   exit code 0 if that package is granted so already, with the key that approved the policy
  approvals.py ends FOLDER [DAYS]                     the day the approvals end; with DAYS only if it is that near
  approvals.py versions FOLDER                        what is approved: product, version, and `now` or `before`
  approvals.py newer FILE FILE                        exit code 0 if the first trust file is newer than the second
  approvals.py round FOLDER MANIFEST...               all that a new certificate must not end, for `updraftctl cert renew --round`
  approvals.py answer FILE FOLDER MANIFEST...         puts the trust file of that answer into the folder, if all of these stay good"""
import base64
import datetime
import hashlib
import json
import pathlib
import sys


def read(at, name):
    return json.loads((pathlib.Path(at) / name).read_text())


def signers(at):
    return {s["key"] for s in read(at, "channels.json.sig")["signatures"]}


def granted(at, package, repo, vendor=""):
    if not (pathlib.Path(at) / "catalog.json").exists():
        return 1
    for p in read(at, "catalog.json")["packages"]:
        grant = p.get("grant") or {}
        release = json.loads(grant.get("text", "{}")).get("release", {})
        if p["id"] == package and release.get("repo") == repo and ("vendor" in release) == bool(vendor):
            return 0 if {s["key"] for s in grant["signatures"]} & signers(at) else 1
    return 1


def ends(at, days=""):
    keys = signers(at)
    until = [read(at, "channels.json").get("expires")]
    until += [c["until"] for a in read(at, "trust.json")["accounts"] for c in a["certificates"]
              if hashlib.sha256(base64.b64decode(c["key"])).hexdigest() in keys]
    first = datetime.datetime.fromisoformat(min(u for u in until if u).replace("Z", "+00:00"))
    if not days or first - datetime.datetime.now(datetime.timezone.utc) < datetime.timedelta(days=int(days)):
        print(first.date().isoformat())
    return 0


def versions(at):
    for product, about in read(at, "channels.json")["products"].items():
        for channel in about["channels"].values():
            for key, what in (("version", "now"), ("previous", "before")):
                if channel.get(key):
                    print(product, channel[key], what)
    return 0


def newer(one, other):
    return 0 if json.loads(pathlib.Path(one).read_text())["serial"] > json.loads(pathlib.Path(other).read_text())["serial"] else 1


def round_of(at, *manifests):
    def signed(file):
        file = pathlib.Path(file)
        return {"file": file.read_text(), "signature": file.with_name(file.name + ".sig").read_text()}

    json.dump({"format": 1, "trust": signed(pathlib.Path(at) / "trust.json"), "requests": [], "releases": [signed(m) for m in manifests],
               "grants": [], "left_out": 0}, sys.stdout)
    return 0


def answer(file, at, *manifests):
    said = json.loads(pathlib.Path(file).read_text())
    kept = json.loads(said["file"]).get("kept", {}).get("release", [])
    for manifest in manifests:
        if hashlib.sha256(pathlib.Path(manifest).read_bytes()).hexdigest() not in kept:
            sys.exit(f"{manifest} is not what was approved")
    (pathlib.Path(at) / "trust.json").write_text(said["file"])
    (pathlib.Path(at) / "trust.json.sig").write_text(said["signature"])
    return 0


DO = {"granted": granted, "ends": ends, "versions": versions, "newer": newer, "round": round_of, "answer": answer}

if len(sys.argv) < 3 or sys.argv[1] not in DO:
    sys.exit(__doc__)
sys.exit(DO[sys.argv[1]](*sys.argv[2:]))
