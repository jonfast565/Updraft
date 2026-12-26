# Plan: strengthening the trust model

Status: decided by the owner on 2026-12-26, steps 1 to 4 are built, the others are not.

## Why
The model holds where machines check for themselves. It is weaker in six places:

| Weakness | Today | After this plan |
|---|---|---|
| The server's signer can move machines back | A stolen server, or an admin's stolen session, can lower a channel to any older release | Machines go back only with a person's signature |
| Signing needs only a password | A second factor is a recommendation | Needed for whatever makes the server sign |
| Revocation takes time | A machine that hears nothing trusts a revoked key until its certificate ends (up to 90 days), and nobody is told which machines are behind | Shown, with an alert, and with the last possible day |
| Automation can be granted widely | Up to 5,000 machines | At most 50, checked by every machine |
| Our own programs believe the server | Found one by one, in reviews | Every answer is listed with what proves it, and tested against a lying server |
| People take shortcuts | Fingerprints can be clicked away; a saved root key stays for good | The fingerprint is typed; a saved root key is forgotten again |

What it does not change: whoever has the root's key, or a person's key, has what that key may do.

## Decided by the owner
1. **Going back to an older version:** only with a person's signature.
2. **Second factor:** required for whatever makes the server sign. This replaces the earlier decision that it is only recommended.
3. **Automation:** at most 50 machines, over all automation accounts together.
4. **A saved root key:** forgotten after 30 days, with a notice while it is there.

## Steps
Each step is a change of its own, merged after build and tests. The order is by how much it gains.

### 1. Machines don't go back on the server's word (built)
How it works now: [central-control.md](central-control.md#going-back-to-an-older-version).
- When the policy's signer is a service account, an agent refuses `Resolution::Action::Downgrade` (`libs/model/src/Policy.cpp`; the signer comes from `Trust::verifyPolicy`). That covers lowered channels, pins, platform overrides and recalls.
- A person allows it with a small signed document of a kind of its own, `step-back`: product, from, to, end date. It is carried inside the policy with its own signature, so there is no further file to fetch or keep; it needs the right `policy`, and refuses a service account. So the server may go on signing
  the policy, and the permission survives that.
- The agent keeps the last version it had of each product. Removing a product and installing an old one is going back, too.
- Not affected: the rollback after a failed health check, a person's own `rollback` command, and undoing a recent update at the machine.
- **Cost:** *Recall* still stops new installs at one click. Moving machines off a bad release now takes a person's key. The console asks for that in the same step, with a saved key silently.
- The clients for old systems get the same check, in shared code (`libs/model`, `libs/legacy`).

### 2. A second factor for what the server signs (built)
How it works now: [accounts.md](accounts.md#a-fresh-code-for-what-the-server-approves).
- `Access::Approving` needs an account with a second factor, confirmed in the last 15 minutes (`AccountsApi::allowed`, `mayApprove`). The console asks for the code in place and goes on with what was asked.
- Company sign-in: the provider has to confirm it (`require_second_factor`). Otherwise the server says that signing is off for these accounts.
- Its review found that a password alone could make recovery codes, and so a second factor. That and the ways around it by demoting, linking and the settings are closed.
- Access keys with `approve` stay as they are: an admin ticked that. Making one, and granting `approve` over OAuth, needs the fresh code.
- **No app of our own is needed:** the server uses the standard six-digit codes, so any authenticator app works, on a phone or in a password manager.
  Should one be wanted anyway (computers without a phone, no outside app allowed), it is a dead simple one, `apps/updraft-codes`: a list of names with their code and a countdown, *Add…* and *Remove*. Names and settings lie in a local SQLite file, through `libs/db`;
  the secrets lie in the system's key store (`libs/secret_store`), because a copied file would otherwise be the second factor. No network, no account, no sync. It says at setup that on the same computer as the console it protects against a stolen password, not against a stolen computer.
- **Limit:** it helps against a stolen password or session, not against a stolen server. Step 1 is for that.

### 3. Revocation that can be seen (built)
How it works now: [central-control.md](central-control.md#which-machines-know-it).
No end date for the trust file: certificates already end, and a second date would let a lost root stop a whole fleet.
- Machines already report the serial of their trust file (`MachineStore::storeTrust`). The console shows on **Accounts, Approvals** how many are behind, and which.
- Revoking says what is left: "14 of 210 machines don't know yet. For them the key ends on 3 March at the latest."
- An alert when a machine is behind for more than a day although it reports, and when one refuses a trust file.
- Shorter certificates are the real lever. The renewal form offers 30 days for accounts that may run code, with 90 as it is today.
- **Limit:** the figures come through the server, and a stolen one can hide them. The last day doesn't depend on it.

### 4. Automation stays small (built)
- `Account::kMaxAutomated = 50`, refused by `TrustFile::parse`, so every machine enforces it.
- `RightsForm` warns, by name, about machines that host virtual machines or run the fleet server.
- Two automation accounts can't be used to get around it: the limit counts the machines of all of them together.

### 5. What the server says is listed, and tested (built)
The three problems found last were of one kind: our own programs believed an unsigned answer.
- One table, `accounts::ServerWord`: each endpoint the console and `updraftctl` read, with what proves its answer (signature, machine's signature, vouch) or that it is only shown. A test fails for an endpoint without a line, as for `McpTools`.
- `tst_stolen_server` gets a server that lies: it swaps ids, names, actions, marks and outputs. The real `updraftctl` and the console's models run against it. None may show it as proven, or sign something other than what the person saw.
- One page, [who has what](stolen.md): what a thief gets with the server, an admin's session, an access key, automation's key, a person's key, a machine, the root.
- `CLAUDE.md`: a new kind of account, or a new exception to who may approve, is the owner's decision.

### 6. The safe way is the easy one (built)
- **Fingerprints:** a request without proof is granted only after typing the first eight characters as read on the other computer. The form doesn't show the fingerprint before that; `updraftctl cert issue` takes it as an option and refuses without.
- **A saved root key** is forgotten after 30 days, with a notice on the Overview page while it is there.
- Setting up a fleet ends with saving the root's key somewhere else, and checks that the copy can be read. Without a copy the saved key is not forgotten, because the fleet could never be changed again: the notice asks for a copy instead.

### 7. Somebody else looks at it (prepared)
Before production: a review by somebody outside the project of `libs/certs`, `libs/model/Trust*`, `CommandVerifier`, `ScriptSealer`, `PageReader` and the two approvers. [What a reviewer needs to start](outside-review.md) lists the claims, the code, the tests and what is known.
Finding and paying them is up to the owner.

## Order on a real fleet
Steps 1 and 4 change what machines accept. Update agents and the clients for old systems first, then the server. There is no code for a mix of old and new.

## Checks
- **Step 1:** `tst_stolen_server`: lowered channel, pin, recall, remove and install again; each refused, and each allowed with a person's `step-back`. One that has ended, is for another product, or is signed by a service account counts for nothing. Fuzz test for its parser.
- **Step 2:** `tst_accounts_api`: every `Approving` endpoint without a factor, with an old and with a fresh confirmation, and with company sign-in.
- **Step 3:** a machine behind for a day alerts once, and stops when it has caught up.
- **Step 4:** 50 and 51 machines, in one account and in two; `tests/legacy` too.
- **Step 5 and 6:** the lying server above; a wrong fingerprint grants nothing.
- All: full `ctest --preset mac-debug -E native`, screenshots in light and dark, a security review after steps 1, 2 and 5. Windows, Linux and old systems are named as untried unless run there.
