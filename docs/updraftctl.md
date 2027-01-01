# updraftctl

Everything the console does, for the command line and for scripts, and what only publishers need. `updraftctl` lists its commands, `updraftctl fleet --help` and the like every option. This page shows the usual ways through it.

**Keys.** An approval key saved on this computer is used by itself: [approval-keys.md](approval-keys.md#keeping-the-key-on-your-computer). `--key FILE` or `UPDRAFT_APPROVAL_KEY` names another one.

**Servers.** `updraftctl fleet login --server URL --user NAME` (or `--sso`) signs you in, and what follows uses that server. `--server` or `UPDRAFT_FLEET_SERVER` names another one. Which one it is stands on stderr. `UPDRAFT_FLEET_PROFILE` names another file to remember the sign-in's server in, for scripts.

## A fleet's keys, once

```
updraftctl cert root "Acme"                             # the root. Its key belongs offline
updraftctl cert request alex                            # on Alex's computer; the key stays there
updraftctl cert issue alex.csr --fingerprint 1a2b3c4d --may policy,release,commands --label "Alex" --root root.pem --root-key root.key --trust trust.json
updraftctl fleet trust root.pem                         # which fleet this computer works for
updraftctl cert status                                  # who may approve, until when, what waits
updraftctl cert renew --root root.pem --root-key root.key     # what waits, about four times a year
```

`trust.json` and `trust.json.sig` go beside `channels.json`. [approval-keys.md](approval-keys.md) explains all of it, and the console does the same in windows.

## Publishing a release

```
updraftctl release create --repo acme/app dist/app-1.4.2-*.upkg                       # to GitHub
updraftctl release create --to dir:/srv/updates dist/app-1.4.2-*.upkg                 # to a folder for any web server
updraftctl release create --to server:https://fleet.example.com dist/app-1.4.2-*.upkg # to the fleet server
```

The token for GitHub comes from `$GITHUB_TOKEN`, or once from `updraftctl key github`. How packages are made is in [installers.md](installers.md), deltas are [there](installers.md#delta-updates), too.

A release that machines may go back to on a wish at the computer needs `--allow-downgrade`; `--no-undo` is for one that changes data for good: [security.md](security.md#older-versions).

## The policy

`channels.json` says which version machines get. Each change is approved and gets the next number. It is in a repository (`--repo acme/policy --push`), in a file (`--file channels.json`), or on a fleet server that approves (`--server URL`).

```
updraftctl policy promote  acme-app 1.4.2 --rollout 10 ...    # for 10 % of the machines
updraftctl policy rollout  acme-app 100 ...                   # for all
updraftctl policy recall   acme-app 1.4.2 ...                 # nobody gets it any more, who has it goes back
updraftctl policy pin | unpin | override | clear-override ... # one machine or group; one platform
updraftctl policy expire   30 ...                             # days until it ends, or never; new ones: 90
updraftctl policy show
```

**Later, or ahead** ([what decides on the machine](agent-settings.md#what-decides-when-an-update-installs)):

```
updraftctl policy promote  acme-app 2.0.0 --install-at 2026-12-20T02:00 ...     # download now, install then
updraftctl policy promote  acme-app 2.0.0 --rollout 10 --predownload on ...     # the other 90 % download it, too
updraftctl policy next     acme-app 2.1.0 ...                                   # download only, for nobody yet; "-" takes it out
updraftctl policy schedule acme-app --group lab --days sat --at 03:00 --duration 90 ...    # clear-schedule removes it
```

**Before you widen a rollout,** `--fleet-server URL` warns when the newest version fails on more than 5 % of the machines (`--max-failure-rate`). It still writes the policy. [Staged rollouts](fleet-console.md#staged-rollouts) go further.

## Machines

```
updraftctl fleet enroll-code --uses 20 --label "Office laptops"      # a code to join with, shown once
updraftd enroll --code CODE                                          # on the machine, in the server's network
updraftd enroll --code CODE --server URL --root root.pem             # on a machine elsewhere
updraftctl fleet find [--json]                                       # the fleet servers on this network
updraftctl fleet find --server URL                                   # that one has another address by now
updraftctl fleet enrolled                                            # who joined
updraftctl fleet vouch ID --fingerprint 1a2b3c4d                    # this key and name are that machine
updraftctl fleet shut-out ID | let-in ID | join-again ID

updraftctl fleet machines [--json | --csv] [--where 'disk.free < 10 GB' | --tag lab]
updraftctl fleet doctor MACHINE                                      # why it doesn't answer, and what to change
updraftctl fleet status [--product P] [--json]                       # machines per version, failures
updraftctl fleet compliance --fail-on-noncompliant                   # ends with 1 for a build system
updraftctl fleet except --rule ID --machine ID --until 2027-03-01 --reason "New disk ordered"
updraftctl fleet tag --machine ID --add lab
updraftctl fleet changes [--machine ID] [--csv]                      # what changed on them
updraftctl fleet settings set --group kiosks terminal.enabled=false install_mode=auto
updraftctl fleet wake ID                                             # over a machine that is awake there
updraftctl fleet forget ID                                           # one that is gone for good
```

`--machine` takes a whole number, its first 6 characters or more, or the exact label. One that could be several machines is refused.

## Sending commands

`fleet push` approves a [command](commands.md) and sends it. It needs exactly one target: `--all`, `--group G`, `--machine ID`, `--tag T` or `--where CONDITION`; all but `--all` can be there more than once. `--dry-run` only shows it.
Where the server says which machines are meant, it asks first.

```
updraftctl fleet push --action install --product P --version V --group lab
updraftctl fleet push --action run-script --script provision.sh --check done:output-contains:READY --timeout-min 30 ...
updraftctl fleet push --action run-script --script report.sh --when "every weekday at 09:00 and 17:00" --until 2027-03-01 ...
updraftctl fleet push --action fetch --url https://mirror.example.com/os.iso --from-file os.iso ...
updraftctl fleet push --action packages --install htop --install nginx=1.27.3 ...
updraftctl fleet push --action vm --op snapshot --vm lab01 --snapshot before-update ...
updraftctl fleet push --action job --op pause --job COMMAND_ID ...
updraftctl fleet push --action file-job --send report.pdf --to "{shared}" ...             # or --get, --copy, --move, --delete: files.md
updraftctl fleet push --action local-account --op admin --account anna --for 60 ...     # administrator for an hour
updraftctl fleet push ... --snapshot-first S --snapshot-vm NAME                         # a snapshot, and only then the push
updraftctl fleet push ... --two-people                                                  # waits for a second person
```

A script's language comes from its first line or its ending, and is said. `fleet scripts languages` lists them. More on [files](files.md#with-updraftctl). Files for virtual machines and network boot start with an example: `fleet vm example`, `fleet netboot example`.

**What came of it:**

```
updraftctl fleet push ... --wait --timeout 20m --group-output        # waits, then all machines together
updraftctl fleet results COMMAND... [--wait] [--format csv]          # the same for an earlier one; --rollout ID for a staged rollout
updraftctl fleet output --command ID --machine M --follow            # one machine, as it runs
updraftctl fleet installs --machine M                                # its installs; output --log ID shows one
updraftctl fleet schedules                                           # scripts that run by themselves
updraftctl fleet runs --command ID                                   # how one of those went
updraftctl fleet files --command ID --machine M --out logs.tar       # what collect brought
updraftctl fleet files --command ID --out FOLDER                     # what file-job --get brought, a folder for each
updraftctl fleet file-queue --machine M                              # its operations with files
```

| `results` and `push --wait` end with | |
|---|---|
| 0 | every machine succeeded |
| 3 | some failed |
| 4 | some never ran it, or never answered |
| 5 | `--timeout` was over |
| 1, 2 | an error, wrong options |

Waiting goes on while the server restarts. Text and CSV leave out what steers a terminal, unless you say `--raw`. `--root` and `--trust` say [who approved it](encrypted-scripts.md#what-automation-approved); without them it is the root this computer knows.

**For the second person:** `fleet pending`, `fleet approve ID`, `fleet deny ID`. What an AI client proposed: `fleet drafts`.

## Staged rollouts

```
updraftctl fleet rollout create --product P --version V --policy-file channels.json \
    --ring group:canary,soak=1h --ring 25%,soak=4h,max-failures=10%,min-results=5 --ring everyone
updraftctl fleet rollout create ... --script fix.sh                  # or --install NAME, a system package
updraftctl fleet rollout show ID                                     # ends with 3 when it was halted
updraftctl fleet rollout advance ID [--override REASON]              # approves one ring: the next
updraftctl fleet rollout recall ID                                   # takes the version back in every ring
```

[What a ring waits for](fleet-console.md#staged-rollouts).

## At the machine

```
updraftd install-service --config /etc/updraft/agent.json --system   # writes the service, says how to switch it on
updraftctl agent status | products | check | history | jobs
updraftctl agent install P V --wait                                  # a bar, and 1 when it fails
updraftctl agent rollback P [V]
updraftctl agent approve P [--tonight | --at "2026-12-20 02:00"]     # an update that waits; skip P leaves it out
updraftctl agent work                                                # what is under way
updraftctl agent stop | pause-work | resume-work JOB
```

## The rest

| | |
|---|---|
| `catalog` | the software people can choose, and the grants: [software-portal.md](software-portal.md#making-it) |
| `external` | vendors' installers: [external-installers.md](external-installers.md#publishing) |
| `installer` | installers for computers without Updraft: [packager.md](packager.md#installers-without-the-agent) |
| `fleet rules` | [compliance rules](rule-language.md) and [known vulnerabilities](vulnerabilities.md) |
| `fleet access-keys`, `fleet automation` | [AI clients](mcp.md) and commands without a person |
| `fleet audit` | [the server's record](fleet-server.md#its-record) |
| `verify`, `inspect` | what is in an approved file or a package |
