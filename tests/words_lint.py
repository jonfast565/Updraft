#!/usr/bin/env python3
"""What people read says approve and deny, not sign and decline (CLAUDE.md). Reads the texts and the names of QML and C++ files in libs/ and apps/.

A text is a string literal with a space or a line break in it, a capital at its start or tr() around it; ids, keys and formats are neither. "Sign in" means logging in.
What may keep the technical word is in ALLOWED, with the reason."""
import pathlib
import re
import sys

WORD = re.compile(r"\b(co-?|un|re-?)?sign(s|ed|er|ers|ing|ature|atures)?\b|\bdeclin(e|es|ed|ing)\b|\bturn(s|ed)? down\b|\breject(s|ed|ing)?\b", re.I)
SIGN_IN = re.compile(r"\bsign(s|ed|ing)?[ -]((you|people) )?(in|out)s?\b(?! by)", re.I)
SHOWN = re.compile(r'\b(?:tr|qsTr|qsTrId)\(\s*"((?:[^"\\\n]|\\.)*)"')
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
COMMENT = re.compile(r"(^|\s)//.*$")
SUFFIXES = {".cpp", ".h", ".qml", ".mm", ".c", ".r", ".rc", ".iss"}

# (part of the path, part of the text): why it stays
ALLOWED = [
    # What a vendor's own code signature says: the word of Apple and Microsoft.
    ("libs/agent/src/Authenticode.cpp", "", "code signature"),
    ("libs/legacy/cross/Authenticode.cpp", "", "code signature"),
    ("libs/mac_apps/src/CodeSign.cpp", "", "code signature, and what Apple's tool prints"),
    ("apps/updraft-macosx/src/CodeSign.cpp", "", "code signature"),
    ("apps/updraft-macosx/src/AppInstaller.cpp", "", "code signature"),
    ("apps/updraft9x/src/NtSigner.cpp", "", "code signature"),
    ("libs/legacy", "The vendor's signature", "code signature"),
    ("libs/agent/src/AppImage.cpp", "vendor signer", "code signature"),
    ("libs/agent/src/ExternalInstaller.cpp", "vendor signer", "code signature"),
    ("libs/model/src/Manifest.cpp", "signer ", "code signature: a field of the manifest"),
    ("libs/packager/src/Recognizer.cpp", "", "code signature"),
    ("libs/packager_ui/src/PackagerDesk.cpp", "Signed by", "code signature"),
    ("libs/packager_ui/src/PackagerDesk.cpp", "Unsigned: ", "code signature"),
    ("libs/packager_ui/src/RecipeModel.cpp", "whose signature", "code signature"),
    ("libs/packager_ui/qml/RecipeFields.qml", "Signature", "code signature"),
    ("libs/mac_apps/src/SigningIdentity.cpp", "", "code signature"),
    ("apps/updraftctl/InstallerCommand.cpp", "", "code signature"),
    ("apps/updraftctl/External.cpp", "", "code signature"),
    ("apps/updraftctl/MacPackaging.cpp", "", "code signature"),
    ("apps/updraftctl/SfxCommand.cpp", "", "code signature"),
    ("apps/updraftctl/CtlMain.cpp", "Name.app -o", "code signature"),
    ("apps/updraftctl/CtlMain.cpp", "--sign-cmd", "code signature"),
    ("libs/accounts/src/KeySet.cpp", "", "OpenID Connect"),
    ("libs/model/src/InstallerSpec.cpp", "signer ", "code signature: a field of the manifest"),
    ("libs/rollout/src/Reader.cpp", "signed: ", "the name of a field"),
    ("apps/updraftctl/AppBuild.cpp", "signing step", "code signature"),
    ("apps/updraftctl/ExternalCommand.cpp", "", "code signature"),
    ("apps/updraftctl/Tools.cpp", "--sign-cmd", "code signature"),
    # A check of bytes failed, or a file that holds the signature itself. "Not approved" would hide that something was changed.
    ("", "signature is wrong", "a check failed"),
    ("", "signature is not genuine", "a check failed"),
    ("", "signature is good", "a check of bytes"),
    ("", "signature valid", "a check of bytes"),
    ("", "signature was not checked", "a check of bytes"),
    ("", "signature-checked", "a check of bytes"),
    ("", "signature verification failed", "a check failed"),
    ("", "verify the signature", "a check of bytes"),
    ("", "check signatures", "a check of bytes"),
    ("", "checks signatures", "a check of bytes"),
    ("", "bad signature", "a check failed"),
    ("", "malformed signature", "a check failed"),
    ("", "signatures is not genuine", "a check failed"),
    ("", "refuse this signature", "a check failed"),
    ("", "ignature file", "the file itself"),
    ("", "package signature", "the file itself"),
    ("", "--signature FILE", "the file itself"),
    ("", "with its signature in", "the file itself"),
    ("libs/package/src", "signature is", "the file itself"),
    ("libs/agent/src", "signature of the", "the file itself"),
    ("libs/agent/src", "policy signature", "the file itself"),
    ("libs/agent/src", "manifest signature", "the file itself"),
    ("libs/agent/src", "no session to sign", "a session's key, no person"),
    ("libs/legacy/src/Desk.cpp", "for a signature", "how long the arithmetic takes"),
    ("libs/legacy/src/Address.cpp", "signatures protect", "why plain http is safe"),
    ("libs/model/src/Signatures.cpp", "", "the format"),
    ("libs/ui/src/DeskConsent.cpp", "checked their signature", "a check of bytes"),
    # What a computer or a program proves with a key of its own: nobody approves anything there.
    ("libs/accounts/src/IdToken.cpp", "", "OpenID Connect"),
    ("libs/tls_openssl/src/OpenSsl.cpp", "", "certificates of TLS"),
    ("libs/rollout/src/PlanCodec.cpp", "signed: ", "the name of a field"),
    ("libs/keys/src/KeyRing.cpp", "signing key ", "the name in the system's key store"),
    ("libs/bundle/src/BundleReader.cpp", "its key did not sign them", "a machine's own key"),
    ("libs/model/src/MachineKey.cpp", "", "a machine's own key"),
    ("apps/updraft-fleet-server/MachineRegister.cpp", "", "a machine's own key"),
    ("apps/updraft-fleet-server/OldClients.cpp", "", "a machine's own key"),
    ("apps/updraft-fleet-server/Webhook.cpp", "", "signatures of web hooks"),
    ("apps/updraft-fleet-server/HousekeepingOptions.cpp", "", "signatures of web hooks"),
    ("libs/fleet_ui/qml/SettingsAlerts.qml", "checks the signature with", "signatures of web hooks"),
    ("apps/updraft-activation-server", "", "a server's answers, and the ways a test server fails"),
    ("libs/setup/src/ActivationClient.cpp", "", "a server's answers"),
    # Names in tables, formats and protocols.
    ("apps/updraft-fleet-server/Assignments.cpp", "software_declined", "SQL"),
    ("apps/updraft-fleet-server/CommandQueue.cpp", "cosigned", "SQL"),
    ("apps/updraft-fleet-server/CommandQueue.cpp", "signers", "SQL"),
    ("apps/updraft-fleet-server/SettingsDesk.cpp", "signature", "SQL and a format"),
    ("apps/updraft-fleet-server/Repository.cpp", "\\\"signature\\\"", "a format"),
    ("apps/updraft-fleet-server/McpTools.cpp", "(state declined)", "the name of a state in the protocol"),
    ("apps/updraft-fleet-server/McpTools.cpp", ", resign", "the name of a change in the protocol"),
]

# Names in the code follow the same words. What is left of "sign" is about the bytes: Signature, CommandSigner, Crypto::sign.
NAME = re.compile(r"\b(\w*(?:[Cc]osign|[Dd]eclin(?:e|ing)|[Rr]eject)\w*|signingKey\w*|Signing(?:Key|Mode|Desk)\w*|Sign(?:er(?:s|Label|Change|Pane)|Desk|Sheet|Question)\w*)\b")
NAMES_OF_OTHERS = {"onRejected", "PIPE_REJECT_REMOTE_CLIENTS", "cosigned"}   # Qt, Windows and a column of the database


def names(path):
    for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        for match in NAME.finditer(COMMENT.sub("", LITERAL.sub("", line))):
            other = match.group(1) in NAMES_OF_OTHERS or (path.suffix == ".qml" and match.group(1) == "reject")   # of Qt's dialogs
            if not other and not line.lstrip().startswith("#include"):
                yield number, match.group(1)


def texts(path):
    """Neighbouring literals are one text for a reader, but one line is enough to find it."""
    raw = False
    for number, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        if line.lstrip().startswith(("//", "* ", "*/", "#include")):
            continue
        line = COMMENT.sub("", line)
        shown = {match.group(1) for match in SHOWN.finditer(line)}
        for match in LITERAL.finditer(line):
            text = match.group(1)
            if " " in text or "\\n" in text or text[:1].isupper() or text in shown:
                yield number, text


def misses(root):
    for folder in ("libs", "apps"):
        for path in sorted((root / folder).rglob("*")):
            if path.suffix not in SUFFIXES or not path.is_file():
                continue
            name = path.relative_to(root).as_posix()
            for number, text in texts(path):
                if WORD.search(SIGN_IN.sub("", text)) and not any(p in name and t in text for p, t, _ in ALLOWED):
                    yield f"{name}:{number}: {text}"
            for number, word in names(path) if "zlib" not in name else ():
                yield f"{name}:{number}: the name {word}"


if __name__ == "__main__":
    found = list(misses(pathlib.Path(sys.argv[1])))
    print("\n".join(found))
    sys.exit(1 if found else 0)
