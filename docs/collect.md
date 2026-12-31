# Collecting files from machines

An approved `collect` command brings back files such as logs, and [pictures of VM screens](#pictures-of-vm-screens). It only names
entries of a list the machine's owner wrote; it can never name a path.

```json
"collect": {
  "enabled": true,
  "max_kib": 2048,
  "entries": {
    "nginx": ["/var/log/nginx/*.log"],
    "system-log": ["/var/log/syslog", "/var/log/syslog.1"]
  }
}
```

- `enabled`: off by default.
- `entries`: a name (lower-case letters, digits, `-`, `_`) and 1 to 32 absolute paths. `*` and `?` work in the file name only.
- `max_kib` (16 to 2900): the most one command sends, compressed. Longer files are cut to their newest part.

Don't list files that hold secrets, such as a password file or a private key.

```
updraftctl fleet push --server URL --action collect --entry nginx --machine ID
updraftctl fleet files --server URL --command ID --machine ID --out nginx.tar
```

In the console it is **Collect files** under **Send…**, with a tick for each list the machines reported (the `collect.lists`
fact: the names only, sent with `report.telemetry` while `collect` is on). When a machine has answered, choose the command and the machine and use
**Save files…**.

## Pictures of VM screens
A [VM host](vms.md) can send what the screen of a VM shows, for an install that hangs. Its owner allows it with
`"vms": {"pictures": true}` (off by default); `collect.enabled` is not needed.

```
updraftctl fleet push ... --machine VM_HOST_ID --action collect --vm lab01
updraftctl fleet files --server URL --command ID --machine VM_HOST_ID --out lab01.tar
```

In the console: select the VM on the Machines page and choose **Picture**, or tick VMs under **Collect files**. **Show pictures** opens them
once the approval key is chosen.

- Only VMs this agent made, while they run, on VMware Fusion, libvirt, VirtualBox or QEMU. A libvirt VM made before this version has no screen to picture.
- The archive holds them as `vm-screens/<vm>.png` (or `.ppm`), whole; a list of files cannot have that name in the same command. A VM that
  gives no picture is named in the output, and the others are still sent.
- One command names at most 16 lists and VMs together. An agent from before this refuses a command that names VMs.
- Nobody at the VM is asked or told. A picture shows whatever is on that screen.

## Who can read them
The agent encrypts the files for whoever approved the command, with the key of their certificate, and approves them with its own. The fleet server passes
them on and stores them, but cannot read them. With two approvals either person can. Without such a key they are lost; one that was replaced by a renewal still opens them.

The server does see the entry names, how many files there were and their size. File names are sealed too. The archive holds
`<entry>/<file>` and a list, `bundle.json`; the machine's folder names are left out.

The sealed files are kept and removed like a script's output (`--keep-output-days`).

## What is never taken
- Links, symbolic or hard: a user who owns a listed folder cannot point the agent at another file.
- Anything in the agent's own state folder.
- More than 200 files per entry; the newest are taken.

An owner should still list folders that only administrators can write to: whoever can replace a whole folder decides what is in it.

## Result
| Code | Meaning |
|---|---|
| `collect-off` | the owner has not turned it on |
| `not-listed` | a name is not in the owner's list |
| `vms-off`, `pictures-off` | the owner has not turned VMs, or pictures of them, on |
| `not-ours`, `hypervisor-off`, `pictures-unsupported` | this agent did not make that VM; its hypervisor is no longer listed, or gives no pictures |
| `busy` | another collect command is running |
| `nothing` | no file matched, none could be read, and no VM gave a picture |
| `too-large` | too much even when every file is cut to 16 KiB |
| `backlog` | too many reports wait for the server; try again later |
| `cancelled`, `interrupted` | stopped by an approved `job` command, or the agent stopped |

## What it does not prove
The machine's signature shows which machine sent an archive, as far as somebody [vouched](central-control.md#machines) for its key. It doesn't show that what is in it is
true: root on that machine can forge it. An archive is therefore checked like any file from outside.
