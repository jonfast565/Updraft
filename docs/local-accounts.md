# Accounts of the machines

Who can sign in on a machine, who administers it, and changing that from the console. These are the local accounts of the machines, not those of the console
([accounts.md](accounts.md)) and not those of a directory: LDAP, a Windows domain and Entra have their own tools.

Two switches, both off until somebody turns them on:

| Setting | Level | What it does |
|---|---|---|
| `"report": {"accounts": true}` | everyday | sends each account's name, whether it can be used, whether it is an administrator, and its last sign-in |
| `"accounts": {"enabled": true}` | protected | lets an approved command lock and unlock accounts and give or take administrator rights |

## What is reported

When it changed and once a day, looked at hourly and right after a change that a command made. At most 64 accounts; services are left out.

| | Can be used | Administrator | Last sign-in |
|---|---|---|---|
| Linux | not expired, has a login shell, and has a password or an `authorized_keys` file | root, or in a group (or itself) that `sudoers` allows everything | `/var/log/lastlog`; systems with `lastlog2` don't say |
| macOS | `pwpolicy` | member of `admin`, nested groups too | the system's own record |
| Windows | the account is not disabled | in Administrators, which is found by its SID, not by its name | as Windows has it |

**Unknown is said, not guessed.** Sudo rules other than plain ones for everything make those they are about unknown: a rule for one program may well lead to a root shell. Aliases,
rules from a directory (`sudoers: files sss`) and `doas` make everybody unknown who is not plainly an administrator. A domain controller and Haiku report no accounts.

Rules can ask for `accounts.admins` and `accounts.enabled`: how many there are, without root. Example: `accounts.admins <= 2`. Both are unknown unless they are certain. New and former
administrators are on the machine's **History** tab. Switched off, the server forgets all of it.

## Changing one

In the console: a machine's **Accounts** tab, or **Send…**, **Lock or change an account**, for several machines. On the command line:

```bash
updraftctl fleet push --server URL --machine ID --action local-account --op lock --account anna
```

`--op` is `lock`, `unlock`, `admin` or `no-admin`. Administrator rights can be [for a time](self-service.md#administrator-for-a-time). A machine that is off does it when it is back, as long as the command is valid.

- **It needs a person's approval** with the right `command:local-account`. A service account can't have it, and with `updraftctl cert mode two-people` it needs two people.
- **For a time**, up to 7 days, or for good with the right [`unlimited-time`](central-control.md#rights) as well.
- **No password** is set, asked for or sent, in either direction.
- **Lock** on Linux ends the account (`usermod -L -e 1`) and not only its password, because SSH keys work without one. **Unlock** removes an end date the account had before.
- Who is signed in stays signed in, and what they started goes on. Restart the machine to end that.
- The machine looks at the account again afterwards. When it isn't as wanted, the result is `failed` with `not-changed`, whatever the system's tool said.

A machine refuses:

| Code | Why |
|---|---|
| `accounts-off` | its owner has not turned it on |
| `no-account` | no such local account |
| `system-account`, `own-account` | root, or the account the agent runs as |
| `last-admin` | no administrator who can sign in would be left |
| `admin-unknown` | it can't tell whether the account is an administrator |
| `sudo-rules` | the right comes from a sudo rule for this account, or from its main group: its owner has to change that |
| `no-admin-group` | no group there that `sudoers` allows everything |
| `domain-controller`, `unsupported` | it has no local accounts, or none that can be changed |
| `old-system` | clients for [old systems](old-systems.md) report and change no accounts |
