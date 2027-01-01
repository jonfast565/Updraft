# The fleet server

`updraftfleetd` takes the machines' [reports](reports.md), passes on [approved commands](commands.md), hands out updates if you want, and answers the console and `updraftctl`.

**The easiest way to one** is **Set up a fleet…** in the console, on macOS and Linux: [fleet-console.md](fleet-console.md#a-new-fleet). On Windows and Linux there are packages: see [Install](../README.md#install) and, for Windows, [below](#on-windows). By hand:

```
updraftfleetd --port 8444 --data fleet.sqlite --tls cert.pem --tls-key key.pem
updraftfleetd user add alice --role admin --data fleet.sqlite     # the first person who can sign in
```

It answers on this computer only (`127.0.0.1`) until `--bind` names another address, and other computers need https. Machines join with a code: [central-control.md](central-control.md#machines). SIGINT or SIGTERM stops it cleanly.

## Options

Each can also be in the file that `--config server.json` names, with `_` in place of `-` (`tls_key`). It is made when it is missing. What stands on the command line wins. `updraftfleetd --help` lists them all.

| Option | |
|---|---|
| `--bind`, `--port` | where it listens: 127.0.0.1 and 8444 |
| `--data FILE` or `--db-url URL` | SQLite, or `postgres://user:pw@host/db`. Without either, everything is gone when it stops |
| `--tls`, `--tls-key` | certificate chain and key (PEM, RSA or EC) for TLS 1.2 and 1.3 |
| `--trusted-proxies` | proxies in front of it whose `X-Forwarded-For` counts |
| `--root root.pem` | the fleet's root, so that the server checks approvals, too. Commands of two people need it |
| `--updates FOLDER` | hands out approved updates at `/updates/`: [software-portal.md](software-portal.md#where-releases-come-from) |
| `--updates-upload`, `--updates-limit` | takes releases for it over the network, up to 100 GiB |
| `--github-api` | a company's own GitHub, for [releases from there](software-portal.md#releases-from-github) |
| `--updates-port`, `--gopher-port`, `--old-clients-port`, `--updates-bind` | plain HTTP and gopher for [old systems](old-systems.md) |
| `--no-find`, `--find-url`, `--find-port` | machines and people on the same network [find the server](finding-servers.md) by themselves, over UDP 8445. On when it has `--approve-as` |
| `--approve-as`, `--approval-keys` | approves everyday work for signed-in admins: [central-control.md](central-control.md#the-servers-approver) |
| `--automate-as`, `--automate-keys` | [commands without a person](central-control.md#automation) |
| `--desk`, `--desk-port`, `--desk-url` | passes on [screens](desktop.md#turning-it-on) and [terminals](terminal.md) |
| `--files-dir FOLDER`, `--files-limit GIB` | keeps encrypted [files](files.md) on their way to and from machines, up to 20 GiB |
| `--mcp`, `--mcp-sign-in` | lets [AI clients](mcp.md) in |
| `--keep-…`, `--max-output-mib` | [how long things are kept](#what-it-keeps) |
| `--webhook`, `--webhook-secret-file`, `--syslog` | [sends its record on](#sending-the-record-on) |
| `--metrics-token-file` | [Prometheus](#metrics-for-prometheus) |

Only in the file: `sso` ([company sign-in](accounts.md#company-sign-in-single-sign-on)), and `live`, the ways of the [live channel](live.md) it offers (`[]` for none). There `--no-find` is `"find": false`, `--approve-as` is `"approver": {"account", "keys"}`, and `--automate-as` is `"automation"` with the same two.
The server holds at most 5,000 lines open, and at most half of what `ulimit -n` allows.

## What it keeps

Everything, until you set a limit; at the start it says which are missing. `0` keeps forever, without the note.

| Option | Removes | Suggested |
|---|---|---|
| `--keep-output-days` | output of scripts, text of install logs | 30 |
| `--max-output-mib` | the oldest of these, when all together are larger | 2048 |
| `--keep-reports-days` | install reports, the list of install logs | 180 |
| `--keep-commands-days` | finished commands with scripts and results | 90 |
| `--keep-audit-days` | [its record](#its-record) | 365 |
| `--keep-changes-days` | [what changed on machines](fleet-console.md#history) | 400, also when not given |
| `--keep-help-days` | requests for help | 90, also when not given |

- **Reports and commands need at least 30 days,** and longer than your longest [staged rollout](fleet-console.md#staged-rollouts). Rollouts are judged by them: without them finished machines look as if they were waiting, and a command could go there again.
- **It never removes** rules, the latest state of a machine, its newest report and success for each product, a command that hasn't ended, or the command with the highest number.
- **Work that never ended** goes, too: a command so many days after it ended and nothing more was heard, output after so many days of silence. The size limit never takes output of unfinished work, so it can be exceeded; the record says by how much.
- **It stores at most 500 commands of people,** and 500 of automation, then refuses new ones. Ended ones count until `--keep-commands-days` is set.
- Answers and the console say what was removed, and why. A removed command is remembered for a year.

It cleans up at the start and every 15 minutes, in small steps, so that requests get through. The first start with a limit takes a while on a large database.
A SQLite file from an old version doesn't shrink by itself. To shrink it once, stop the server and run `sqlite3 fleet.sqlite "PRAGMA auto_vacuum=INCREMENTAL; VACUUM;"`; it needs as much free space as the file. Backups keep what was in them.

## Its record

The server writes down what people ask of it: commands taken or refused, changed rules, who read scripts, output or logs, sign-ins and failed ones, changed accounts, refused requests, and what each clean-up removed.
Each entry names the account. Tokens, script text, output and addresses don't go in. The same one repeated is counted, not listed.

Read it on the console's **Activity** page, with `updraftctl fleet audit [--after N] [--limit M] [--json]`, or at `GET /admin/audit?after=N&limit=M` (at most 500 at once). **It is the server's word:** whoever runs it can change it.

## Sending the record on

- `--webhook URL` posts each entry as JSON to an https address, with `X-Updraft-Signature: sha256=<hex>`: the HMAC-SHA256 of the exact body. The secret, 16 bytes or more, comes from `--webhook-secret-file` or `UPDRAFT_WEBHOOK_SECRET`.
- No answer, 408, 429 and 5xx are tried again 12 times, up to 5 minutes apart. Redirects aren't followed, and any other answer drops the entry.
- At most 1,000 entries wait, in memory. Entries are numbered (`id`), so a receiver that sees a gap can ask for the rest with `after`.
- `--syslog` writes the same JSON to syslog (facility daemon, level notice). Not on Windows.

**Alerts** for people, by mail or webhook, are set up in the console: [alerts.md](alerts.md).

## Metrics for Prometheus

`--metrics-token-file FILE` answers `GET /metrics` to whoever sends that token: machines by presence, rules, versions and command results, open lines, size of the database, the server's version.
They are totals: no machines, groups, tags or notes. Names of rules and products are in them. The token opens nothing else. An answer is kept for 15 seconds. [examples/prometheus](../examples/prometheus) has a config and three alerts.

## On Windows

The installer runs it as the service `UpdraftFleetServer`, with its settings in `%ProgramData%\Updraft Fleet Server\server.json`: readable by administrators and the service only, and made at the first start.
To serve other machines, set `bind`, `tls` and `tls_key` there and open the port in the firewall. The first account, as administrator:

```
updraftfleetd user add NAME --role admin --config "%ProgramData%\Updraft Fleet Server\server.json"
```

## Its API

The console, `updraftctl` and [AI clients](mcp.md) use the same addresses under `/admin/`. Each needs somebody [signed in](accounts.md) with the right role, or an [access key](mcp.md). `libs/accounts/src/EndpointTable.cpp` lists them all, with who may ask and what the answer is worth.
