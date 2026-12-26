# For somebody who reviews Updraft from outside

What a reviewer needs to start, and what we would like to know. Everything in [SECURITY-AUDIT.md](SECURITY-AUDIT.md) was written by the people and programs that wrote the code. Nobody outside has looked at it yet.

## What Updraft claims

1. **A machine does only what a key it can trace to its root allows.** The fleet server carries documents, and machines believe none of its words.
2. **A stolen server** can't run a script, open a screen, take a machine back to an older version, change who is trusted, or put its own key into somebody's name. The exception is [automation](central-control.md#automation): where the machine's owner turned it on and an account was granted, the server can run the few actions it was granted, scripts among them, on at most 50 machines. [Who has what](stolen.md) says what it can do.
3. **What a person approves is what they were shown.** No answer of the server can change what goes out after the person read it.
4. **What scripts say and print** is read by machines and people whose keys are in the trust file, and by nobody else, the server included. The exception is again automation: the server reads what it ran itself.
5. **A revoked key** counts for nothing on a machine that has the newest trust file. One that never gets it trusts the key until the certificate ends.

Something that breaks one of these is what we are looking for. So is a claim that sounds stronger than the code is.

## What to read

About 3,600 lines, in this order. The formats are in [central-control.md](central-control.md) and [encrypted-scripts.md](encrypted-scripts.md).

| Part | Where | Ask of it |
|---|---|---|
| Certificates and requests | `libs/certs` | Does anything count that the root did not issue? Can a request get into another name? |
| The trust file | `libs/model/src/Trust.cpp`, `TrustFile.cpp`, `Signatures.cpp`; the agent's `libs/agent/src/TrustKeeper.cpp` | Rolling back, changing the root, revoked ids, two parsers that read the same bytes differently |
| Commands | `CommandVerifier` and `CommandSigner` in `libs/fleet`, `Approvers.cpp` (with `Rights`) | Replays, targets, expiry, a second approval that is not from a second person |
| Going back | `libs/model/src/StepBack.cpp` | Any way to an older version that does not go through it |
| Encrypted scripts and output | `libs/sealed_script` (`ScriptSealer`, `PageReader`), `libs/model/src/SealedOutput.cpp` | Whom it is encrypted for, and what a changed page can make a person believe |
| What the server may approve | `ServerApprover`, `AutomationApprover`, `OwnKey` in `apps/updraft-fleet-server` | Getting them to approve something else than what was asked for |
| What our programs believe | `libs/accounts/src/ServerWord.cpp`, `libs/certs/src/ReadOut.cpp` | An answer in the wrong row: shown as proven, or approved unread |

Not in it: installers of vendors, the old systems' clients (`libs/legacy`), screen sharing, network boot. Each would be a review of its own.

## Tests to start from

- `tests/fleet_server/tst_stolen_server.cpp`: the server's keys, database and answers against a real agent.
- `tests/support/LyingServer.h`: a server that answers what you like, for the console's models (`tst_console_core`) and the real `updraftctl`.
- `tests/fleet_server/tst_server_approver.cpp`, `tst_automation_approver.cpp`; `tests/agent/tst_two_people.cpp`, `tst_trust_file.cpp`; `tests/model/tst_trust.cpp`, `tst_step_back.cpp`; `tests/certs/tst_certs.cpp`; `tests/sealed_script/tst_sealed_script.cpp`.
- Mutation fuzzing of the parsers: `tests/fuzz`.

`tests/support/TestFleet.h` makes a whole fleet with keys in a few lines, so an attack is quickly written as a test. How to build and run them is in [CLAUDE.md](../CLAUDE.md#build-and-test).

## What we know already

- A stolen server chooses who is in a host group, unless the machine locks its groups; it can hold things back, and bring out versions that somebody released.
- It can hide its own account's revocation from machines that get the trust file only from it, until the certificate ends.
- Eight characters of a fingerprint can be hit on purpose ([what they are worth](stolen.md#what-the-console-believes)).
- Whoever has the root's key, or a person's key and a way into the server, has what that key may do.
- Company sign-ins count as a second factor when the provider says so.
- Tried on macOS. Windows, Linux and the old systems are written, and mostly tried only in tests.

## What we would like back

For each finding: what an attacker needs to have first, what they get, and a test that shows it if that is quick. Findings go to the owner, not into a public issue.
