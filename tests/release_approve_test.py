#!/usr/bin/env python3
"""tools/release/approve.sh approves a release in the branch `updates`: with a repository, keys and a `gh` of its own, never the real ones.
  release_approve_test.py UPDRAFTCTL"""
import json
import os
import pathlib
import re
import shutil
import stat
import subprocess
import sys
import tempfile

SOURCE = pathlib.Path(__file__).resolve().parents[1]
CTL = pathlib.Path(sys.argv[1]).resolve()
VERSION = "1.2.3"
OLD = ("windows9x-x86", "windowsnt-x86", "macos9-ppc", "macos9-m68k", "macosx-x86", "riscos-arm")
GH = """#!/bin/sh
# What approve.sh wants of GitHub: `gh release upload TAG --repo R --clobber FILES`
echo "$@" >> "$GH_LOG"
[ "$2" != download ]   # there is nothing to fetch
"""


class Place:
    def __init__(self, at):
        self.at = pathlib.Path(at).resolve()
        self.repo, self.out = self.at / "repo", self.at / "release" / VERSION
        (self.at / "home").mkdir()
        (self.at / "bin").mkdir()
        gh = self.at / "bin/gh"
        gh.write_text(GH)
        gh.chmod(gh.stat().st_mode | stat.S_IXUSR)
        keep = {k: v for k, v in os.environ.items() if not k.startswith(("UPDRAFT_", "GIT_", "GITHUB_"))}
        self.env = keep | {
            "HOME": str(self.at / "home"), "PATH": f"{self.at / 'bin'}:{keep['PATH']}", "GH_LOG": str(self.at / "gh.log"),
            "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1", "GIT_AUTHOR_NAME": "T", "GIT_AUTHOR_EMAIL": "t@example.com",
            "GIT_COMMITTER_NAME": "T", "GIT_COMMITTER_EMAIL": "t@example.com", "UPDRAFT_RELEASE_DIR": str(self.at / "release"),
            "UPDRAFT_CTL": str(CTL), "VERSION": VERSION, "TAG": f"v{VERSION}", "OUT": str(self.out), "REPO": "acme/updraft"}

    def run(self, *args, ok=True, text=None, **more):
        done = subprocess.run([str(a) for a in args], cwd=self.at, env=self.env | more, input=text, capture_output=True, text=True)
        assert not ok or done.returncode == 0, f"{args}:\n{done.stdout}{done.stderr}"
        return done.returncode, done.stdout + done.stderr

    def git(self, *args):
        return self.run("git", "-C", self.repo, *args)[1].strip()

    def repository(self):
        self.run("git", "init", "-q", "--bare", "origin.git")
        self.run("git", "init", "-q", "-b", "main", self.repo)
        shutil.copytree(SOURCE / "tools/release", self.repo / "tools/release")
        (self.repo / "cmake").mkdir()
        root = "".join(line for line in (self.at / "root.pem").read_text().splitlines() if "-----" not in line)
        (self.repo / "cmake/UpdraftHome.cmake").write_text(f'set(UPDRAFT_HOME_ROOT "{root}" CACHE STRING "Root")\n')
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "one")
        self.git("remote", "add", "origin", self.at / "origin.git")
        self.git("push", "-q", "origin", "main")
        self.env["COMMIT"] = self.git("rev-parse", "HEAD")

    def fleet(self):   # what the owner does once: a root, an approver, and the branch with the trust file
        self.run(CTL, "cert", "root", "Test", "--out", "root.pem", "--key-out", "root.key")
        said = self.run(CTL, "cert", "request", "owner", "--key-out", "owner.key", "--out", "owner.csr")[1]
        fingerprint = re.search(r"\b[0-9a-f]{4}(?:[ :-]?[0-9a-f]{4}){3,}\b", said)
        assert fingerprint, said
        self.run(CTL, "cert", "issue", "owner.csr", "--may", "policy,release,software,grant", "--fingerprint", fingerprint.group(0),
                 "--root", "root.pem", "--root-key", "root.key", "--trust", "trust.json")
        self.env["UPDRAFT_APPROVAL_KEY"] = (self.at / "owner.key").read_text().strip()

    def branch(self):
        self.git("checkout", "-q", "--orphan", "updates")
        self.git("rm", "-rfq", ".")
        for name in ("trust.json", "trust.json.sig"):
            shutil.copy(self.at / name, self.repo / name)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "who may approve")
        self.git("push", "-q", "origin", "updates")
        self.git("checkout", "-q", "main")

    def files(self):   # packages with one small file, and an .msi, a .deb and a .dmg that nobody opens
        for platform, system in (("linux-x64", "linux-x64"), ("windows-x64", "windows-x64"), ("mac-arm64", "macos-arm64")):
            to = self.out / platform
            to.mkdir(parents=True)
            for product in ("updraft", "updraft-fleet"):
                if (product, system) == ("updraft-fleet", "macos-arm64"):
                    (to / f"{product}-{VERSION}-{system}.dmg").write_bytes(b"image" * 100)
                    continue
                self.package(product, system, to / f"{product}-{VERSION}-{system}.upkg")
        (self.out / "old-systems").mkdir()
        for system in OLD:
            self.package("updraft", system, self.out / f"old-systems/updraft-{VERSION}-{system}.upkg")
        (self.out / f"windows-x64/Updraft-{VERSION}-windows-2000-to-8.1.msi").write_bytes(b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1" + b"y" * 500)
        (self.out / f"windows-x64/Updraft-{VERSION}-windows-x64.msi").write_bytes(b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1" + b"x" * 500)
        (self.out / f"linux-x64/updraft-agent_{VERSION}_amd64.deb").write_bytes(b"!<arch>\n" + b"x" * 500)
        (self.out / "SHA256SUMS").write_text("".join(f"{'0' * 64}  {f.name}\n" for f in sorted(self.out.rglob("*")) if f.is_file()))

    def package(self, product, system, to):
        payload = self.at / f"{product}-{system}"
        payload.mkdir()
        (payload / "program").write_text("program\n")
        script = self.at / f"{product}-{system}.uds"
        script.write_text(f'Product "{product}"\nName "{product}"\nVersion "{VERSION}"\nInstallDir "$HOME/{product}"\n\n'
                          'Section "Program" SEC\n  SetOutPath "$INSTDIR"\n  File "program"\nSectionEnd\n')
        self.run(CTL, "package", script, "-o", to, "--payload", payload, "-p", system)

    def approve(self, *args, text="yes\n", ok=True):
        return self.run("bash", self.repo / "tools/release/approve.sh", *args, text=text, ok=ok)

    def published(self, name):
        return json.loads(self.git("show", f"origin/updates:{name}"))


def main():
    with tempfile.TemporaryDirectory() as folder:
        place = Place(folder)
        place.fleet()
        place.repository()
        place.files()

        code, said = place.approve(ok=False)
        assert code and "no branch updates" in said, said
        place.branch()
        before = place.git("rev-parse", "origin/updates")
        code, said = place.approve(text="no\n", ok=False)
        assert code and "nothing was approved" in said, said
        assert place.git("rev-parse", "origin/updates") == before and not (place.at / "gh.log").exists()

        one = place.out / f"old-systems/updraft-{VERSION}-riscos-arm.upkg"
        kept = one.read_bytes()
        one.unlink()   # those computers would stay old, and nobody would know
        code, said = place.approve(ok=False)
        assert code and "riscos-arm would stay old" in said, said
        assert place.git("rev-parse", "origin/updates") == before and not (place.at / "gh.log").exists()
        one.write_bytes(kept)

        place.approve()
        manifests = place.out / "manifests"
        agent = json.loads((manifests / "updraft.manifest.json").read_text())
        assert {a["platform"] for a in agent["artifacts"]} == {"linux-x64", "linux-x64-deb", "windows-x64", "windows-x64-msi", "macos-arm64", "windowsnt-x86-msi", *OLD}, agent
        fleet = json.loads((manifests / "updraft-fleet.manifest.json").read_text())
        assert {a["platform"] for a in fleet["artifacts"]} == {"linux-x64", "windows-x64", "macos-arm64"}, fleet
        assert "updraft-fleet.manifest.json.sig" in (place.at / "gh.log").read_text()
        assert VERSION in json.dumps(place.published("channels.json")["products"]["updraft-fleet"])
        assert "acme/updraft" in json.dumps(place.published("catalog.json"))
        for name in ("channels.json", "catalog.json"):
            place.run(CTL, "verify", place.at / "release/updates" / name, "--root", place.at / "root.pem", "--trust", place.at / "trust.json")

        def grants():
            return {p["id"]: p["grant"] for p in place.published("catalog.json")["packages"]}

        first, serial = grants(), place.published("channels.json")["serial"]
        place.approve()   # once more: the policy is new, the grants are those from before
        assert grants() == first and place.published("channels.json")["serial"] > serial, grants()

        _, said = place.approve("show")
        assert "All of it ends on 20" in said, said
        assert VERSION in said, said
        place.env["UPDRAFT_HOME_ROOT"] = "AAAA"   # programs with another root would believe nothing of it
        code, _ = place.approve(ok=False)
        assert code


main()
