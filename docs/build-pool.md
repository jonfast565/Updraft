# Build pools

Virtual machines on your Proxmox VE server that each do one GitHub Actions job and are then deleted. A person approves a pool and its limits once; inside those limits nobody is asked again.

**Tried** so far: everything against made-up answers of GitHub and Proxmox, the network on a real Linux, both template scripts in real VMs with a made-up runner, and [an old machine as a step](#an-old-machine-as-a-step) with Mac OS 9.2 in an emulator. **Not tried:** the whole of it with GitHub itself and a real Proxmox server.

## The life of a build VM

1. The agent makes a linked copy of your template, on the network for builds, and starts it.
2. Once its guest agent answers, the agent asks GitHub for a registration that is good for **one job**, and Proxmox writes it into the VM as a file. Nothing at home has to be reachable from the VM.
3. A service in the VM takes the file away, does one job as a user without rights, and switches the VM off.
4. The agent deletes the VM and makes the next one.

A job that takes longer than `max_minutes` is ended. A VM that waited 12 hours is replaced; GitHub has to take its runner off first, so no job that has just begun is lost.

## Setting it up

You need a Proxmox VE server with the agent, set up with [`proxmox-setup`](vms.md#setting-up-a-proxmox-ve-server), and a GitHub **organization**.

### 1. A network for builds

On the server, as root:

```
apt install --no-install-recommends dnsmasq-base
updraftd proxmox-setup --builds vmbr2 --address 10.30.0.1/24 --nat vmbr0 --dry-run
updraftd proxmox-setup --builds vmbr2 --address 10.30.0.1/24 --nat vmbr0
```

Its VMs reach the internet, and nothing at home or on the server itself. `--reach 192.168.1.20:8443` opens one address and port, for the fleet server, if [an old machine is a step](#an-old-machine-as-a-step) of a build.
`--dns` names the name servers they ask (`1.1.1.1,9.9.9.9`). The network is called `builds` in the settings.

**The VMs on it see each other.** Don't let builds you trust and others share a server.

### 2. A template

Make a VM in Proxmox, in the pool `updraft`, with the **QEMU guest agent** switched on under its options. Install the system and what your builds need, and run in it:

| System | |
|---|---|
| Debian, Ubuntu | as root: `bash debian.sh build-essential cmake` (packages your builds need) |
| Windows | first the guest tools from the virtio-win disc and your build tools, then as administrator: `powershell -ExecutionPolicy Bypass -File windows.ps1` |

Both are in `tools/build-templates`. They fetch GitHub's runner and check its SHA-256. Then shut the VM down, run `qm template NUMBER` on the server, and give it a name in the settings (`vms.templates`): `"build-debian": "9000"`.

**Nothing secret belongs in a template**: every job can read it.

GitHub gives no more jobs to a runner that is too old. Make a new template every month, or let [an alert](#alerts) tell you.

### 3. The GitHub App

It may do one thing: manage the organization's runners. In GitHub, with an owner of the organization:

1. Your picture, **Your organizations**, **Settings** beside the organization. At the left **Developer settings**, **GitHub Apps**, then **New GitHub App**.
2. **GitHub App name**: any that is free, such as `basement-runners-` and your organization's name. **Homepage URL**: your organization's page.
3. Under **Webhook**, switch **Active** off.
4. Under **Permissions**, **Organization permissions**: **Self-hosted runners** to **Read & write**. Nothing else.
5. **Where can this GitHub App be installed?** **Only on this account**. Then **Create GitHub App**, and note its **Client ID**.
6. In the App's settings under **Credentials**, **New key**. A `.pem` file is downloaded.
7. **Install App**, and **Install** beside the organization.

Copy the file to the server and, as root:

```
updraftd github-setup --organization my-org --app CLIENT_ID --key app.pem --dry-run
updraftd github-setup --organization my-org --app CLIENT_ID --key app.pem
shred -u app.pem
systemctl restart updraftd
```

It asks GitHub whether key, permission and runner group are right before it writes anything. **The key stays in that machine's own settings file.** It never goes to the fleet server, into a command or a log, or into a build VM.

### 4. The runner group

In the organization's **Settings**, **Actions**, **Runner groups**. Every organization has the group `Default`; more need GitHub's Team plan.

**Leave it closed to public repositories**, as it is from the start. Anybody can send a change to a public repository, and its build would run in your house.

### 5. The pool

In the machine's settings in the console under **Virtual machines**, or in its file:

```json
"vms": {"pools": {"linux": {
  "hypervisor": "proxmox", "template": "build-debian", "network": "builds",
  "waiting": 1, "at_once": 3, "cpus": 4, "memory_mib": 8192, "max_minutes": 120,
  "github": {"organization": "my-org", "runner_group": "Default", "labels": ["basement-linux"]}}}}
```

| | |
|---|---|
| `waiting` | VMs that are ready for a job |
| `at_once` | all of them together, those that come and go included; at most 32 |
| `cpus`, `memory_mib` | of each VM |
| `max_minutes` | the longest a job may take |
| `labels` | what a workflow names in `runs-on` |

A machine has up to 8 pools. Setting or changing one always takes a person's approval. Neither the server's approver nor an automation account can, and the latter may not use `vm` at all.

In a workflow:

```yaml
jobs:
  build:
    runs-on: basement-linux
```

## Looking after it

The console shows pools with the machine's virtual machines: how many wait, work and were done, and why one stands still. **Pause** makes no new VMs; jobs that run go on. `updraftctl fleet push ... --action vm --op pause-pool --vm linux` does the same, and `resume-pool` ends it.

| It stands still because | |
|---|---|
| Three failures in a row | the reason of the last one is shown. Resume it once that is fixed |
| Too little free disk space | less than 20 GiB would be left |
| The Proxmox server or GitHub doesn't answer | it goes on by itself |
| No GitHub App | `updraftd github-setup` |
| The record of its VMs can't be read | nothing is made or deleted until a person looked at it: the agent no longer knows which VMs are its own |

It deletes only VMs in its own record, known by number and hardware UUID, and never a [permanent](vms.md#permanent-vms) one. The record is written before each step, so a power cut leaves no VM behind that nobody knows.

**To end a pool**, remove it from the settings first and wait until its VMs are gone, then remove the App. Without the App the agent can't take its runners off; GitHub forgets them after a day.

### Alerts

`examples/rules/build-pools.rules` has two rules, to be ticked under **Settings**, **Alerts**: a pool has stopped, and the runner in the template is good for less than two more weeks.

## An old machine as a step

A build can send files to an old Mac or PC, run a script there and get the result, with nobody looking. That needs [automation](central-control.md#automation) and a folder that the machine's owner names:

```json
"automation": {"enabled": true, "build_folder": "Macintosh HD:Builds"},
"files": {"enabled": true, "change": true},
"scripts": {"enabled": true, "interpreters": ["osascript"]}
```

Make the folder there yourself: Updraft doesn't, and refuses with `gone` while it is missing.

What no person approved may send into that folder and get out of it. It may not delete, copy or look around, and no link leads out. **A script is not held to the folder**: it can do what the client can. So use a machine for this that holds nothing else.

1. Grant the automation account `run-script` and `file-job` for this machine. **Update every machine to 0.48 first**: an older one refuses a trust file with that, and every later one with it.
2. Make an [access key](mcp.md#what-a-key-may-do) with the tick `run` and store it as a secret of the repository.
3. Put `updraftctl` into the template. The root certificate isn't secret and can lie in the repository.

```yaml
      - name: Build on the old Mac
        env:
          UPDRAFT_FLEET_SESSION: ${{ secrets.UPDRAFT_KEY }}
          UPDRAFT_ROOT: root.pem
          WHERE: --server https://fleet.lab:8443 --machine 3f0c... --automatic --reason build-${{ github.run_number }}
        run: |
          updraftctl fleet push $WHERE --action file-job --send src --to "/Macintosh HD/Builds" --replace --wait
          updraftctl fleet push $WHERE --action run-script --script build.applescript --wait
          updraftctl fleet push $WHERE --action file-job --get "/Macintosh HD/Builds/out/app.sit" --out out
```

- The key works for this outside of [`/mcp`](mcp.md), over https only, and for nothing else there.
- Settings have a folder as its own system writes it, commands always with `/`: `/Macintosh HD/Builds`, `C:/Builds`.
- `updraftctl` ends with an error when the machine refused or the script failed, and the step fails with it.
- **The fleet server can read what is sent**, names and contents, and the script with its output. Nobody's own key is there to lock them for. What comes back is locked for that one run.
- The automation account's certificate ends after 30 days and takes a person to renew. Then the step fails.
- On Mac OS 9, Windows 3.1 and RISC OS the client stands still while a script runs. Nobody can see its screen or stop it until the script ends.
- On Mac OS 9 a script's output is the text of its result.
