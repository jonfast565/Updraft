# Virtual machines

An agent on a Mac with VMware Fusion, UTM or Tart, on Linux with libvirt (QEMU/KVM), on Windows with Hyper-V, or on any of them with VirtualBox or the use of a Proxmox VE server, can be a **VM host**: an approved `vm` command creates, starts, stops and deletes
virtual machines there. With the boot server role on the same agent (`netboot` with `"dhcp": "none"`), a new VM boots from
a small iPXE disk, chains to the agent's `/boot.ipxe`, installs itself from its netboot profile, gets its hypervisor's guest
tools and the Updraft agent, and enrolls.

## Why a boot disk

Fusion's and UTM's networks already have a DHCP server (Fusion's vmnet DHCP, Apple's for UTM), and a second one would clash.
So no DHCP options point the VM at the boot server. Instead each VM gets a FAT disk image holding iPXE's EFI loader
(`EFI/BOOT/BOOTAA64.EFI` or `BOOTX64.EFI`) and an `autoexec.ipxe` that takes an address from the hypervisor's DHCP and
chains to `http://<serve_as>:<http_port>/boot.ipxe`, trying again every 5 seconds. No dnsmasq and no root are needed. The
agent sets no boot order. The UEFI firmware passes over the VM's empty disk, which has no EFI loader, and boots the boot
disk. The installer then registers its own boot entry, which comes first from then on. A VM with nothing to install gets
`exit` from the boot server, and the firmware moves on to the next disk.

## The owner's settings

VMs belong to the per-user agent: the system agent refuses them (`needs-user`), except on a Proxmox VE server.

```json
"vms": {
  "enabled": true,
  "hypervisors": ["fusion", "utm"],
  "dir": "/Users/me/Virtual Machines.localized/Updraft",
  "templates": {"debian-base": "/Users/me/Virtual Machines.localized/Debian.vmwarevm/Debian.vmx"},
  "networks": {"lab": {"fusion": "vmnet8", "utm": "shared"}},
  "max_vms": 8, "max_memory_mib": 8192, "max_disk_gib": 128, "max_cpus": 8,
  "max_snapshots": 3, "max_snapshot_gib": 32, "pictures": false
},
"netboot": {"enabled": true, "dhcp": "none", "interface": "bridge101", "address": "172.16.31.1", "http_port": 8069,
            "ipxe": {"arm64": {"name": "ipxe-arm64.efi", "sha256": "..."}}}
```

The netboot `interface` is the Mac's own interface, not the hypervisor's network name. It is whichever `bridge10x` carries
the network's host address (`ifconfig | grep -B3 172.16.31.1`). Fusion's subnets are listed in
`/Library/Preferences/VMware Fusion/networking`.

**The boot server must be on the VM's network.** It listens on one address, and that address is baked into each VM's
boot disk. Fusion's and UTM's networks do not reach each other: a UTM guest on the shared network cannot open
Fusion's 172.16.31.1, and iPXE keeps printing "the boot server is not answering yet". So point netboot at the network
the VMs use: Fusion's NAT `bridge10x`, or UTM's shared network at 192.168.64.1. UTM creates that bridge only while one
of its VMs is running, and netboot does not start while its interface is missing. A machine that should report to the
fleet over the same network needs the fleet server, or a relay, there too.

UTM VMs made this way have no display, only a serial console. Read it with
`osascript -e 'tell application "UTM" to get address of serial ports of virtual machine named "lab01"'` and `cat` the
TTY it names.

- `networks` maps an owner name to Fusion's `nat`, `hostonly`, `bridged` or `vmnetN`, and to UTM's `shared`, `host` or
  `bridged:<interface>`. A command names only the owner's name.
- With the other hypervisors the network and the tools are named like this:

```json
"vms": {"enabled": true, "hypervisors": ["libvirt"], "networks": {"lab": {"libvirt": "bridge:virbr0"}}}
"vms": {"enabled": true, "hypervisors": ["hyperv"],  "networks": {"lab": {"hyperv": "Lab Switch"}}}
"vms": {"enabled": true, "hypervisors": ["tart"],       "networks": {"lab": {"tart": "shared"}}}
"vms": {"enabled": true, "hypervisors": ["virtualbox"], "networks": {"lab": {"virtualbox": "bridged:en0: Wi-Fi"}}}
"vms": {"enabled": true, "hypervisors": ["qemu"],       "networks": {"lab": {"qemu": "user"}}}
"vms": {"enabled": true, "hypervisors": ["proxmox"],    "networks": {"lab": {"proxmox": "vmbr0"}}, "proxmox": {...}}
```

  Tart's are `shared`, `host` (macOS 26 or newer) or `bridged:<interface>`. VirtualBox's are `nat`, or one of `natnetwork:`, `hostonly:`,
  `hostonlynet:` and `bridged:` followed by the name VirtualBox knows it by (`VBoxManage list bridgedifs`, `hostonlyifs`, `hostonlynets`, `natnets`).
  libvirt's are `user` (the VM reaches out, nothing reaches it) or `bridge:<interface>`; Hyper-V's is a virtual switch's name; QEMU's is `user` and nothing else. Proxmox's is a bridge, or `<bridge>:<vlan tag>`; the server itself is described [below](#a-proxmox-ve-server).
  `virsh`, `qemu_img`, `powershell`, `tart` (`/opt/homebrew/bin/tart`) and `vboxmanage` give other paths to the tools, `qemu` the folder of the `qemu-system-…` programs (Homebrew's `bin`).
- `max_snapshots` (0 to 16) and `max_snapshot_gib`: per VM, see [Snapshots](#snapshots). 0 snapshots turns them off.
- `pictures`: an approved `collect` command may ask what a VM's screen shows ([collect.md](collect.md#pictures-of-vm-screens)). Fusion, libvirt, VirtualBox and QEMU only.
- `templates`: VMs to clone (a Fusion `.vmx` path, a UTM, Tart, libvirt or VirtualBox VM name, a Hyper-V `.vhdx` path, a Proxmox VM's number, the folder of a QEMU VM the agent made).
- `images`: disk images a new VM may start from, by a name of your own: `"debian-13": {"file": "/srv/images/debian-13.qcow2", "seed": "/srv/images/user-data"}`.
  See [From a disk image](#from-a-disk-image).
- `copy_any`: approved commands may copy **any** VM this agent can see, not only templates and its own. Off by default.
  **Whoever can approve VM commands can then get at everything that is in your VMs**, by copying one and starting the copy. See [From any VM](#from-any-vm-on-the-host).
- `qemu_img`: where `qemu-img` is; by default `/usr/bin/qemu-img`, on a Mac Homebrew's.
- The boot disk's loader is the netboot `ipxe` pin for the VM's architecture, taken from the downloads folder only while
  it still has the pinned hash.

- `manage_others`: approved commands may take over VMs that somebody else made, on Proxmox only. Off by default. See [Permanent VMs](#permanent-vms).
- `pools`: VMs that are made for one GitHub job each, with no approval for each: [build pools](build-pool.md).

The agent keeps a record of the VMs it created: the `.vmx` path for Fusion, the VM's name and a random mark in its folder for Tart, the VM's number and hardware UUID for Proxmox, the VM's id for the others. It starts, stops and deletes only
those (`not-ours` otherwise). Template VMs and anything else on the machine are never touched.

### A Proxmox VE server

Proxmox is reached over its REST API, so the agent can run on any machine that reaches the server, or on the server itself.
The per-user agent and the system agent can both do it, because the token decides what they may do there, not the account
they run as. A system agent on the server can be the [boot server](netboot.md) of an isolated bridge too. One agent
then makes the VMs and installs them; tried with Debian 13 on an arm64 server.

```json
"proxmox": {"url": "https://pve.lab:8006", "node": "pve", "storage": "local-lvm", "pool": "updraft",
            "page": "https://192.168.1.10:8006", "ca_file": "/Users/me/.updraft/pve-root-ca.pem", "token": "agent@pve!updraft=SECRET"}
```

- `node` and `storage` are where new VMs go. `pool` (optional) is a pool they are put in, so the token needs rights on nothing else.
- `page` (optional) is the address at which a browser reaches Proxmox's pages. Only when it is set does the agent tell it to the fleet, with the numbers of its VMs there, and the console has
  **Open in Proxmox…**: the VM's own page in the browser, with its screen, also while its system doesn't start. Proxmox asks for its own sign-in.
- `ca_file`: a server that still has Proxmox's own certificate needs its `/etc/pve/pve-root-ca.pem` here. An untrusted
  certificate is always refused; there is no setting to skip the check. The `url` has to use a name the certificate holds.
- `token` is a secret: keep the config readable by the agent's user only (root for the system agent). Use a token of its own
  user with the rights below, never one of `root@pam`: that one may do everything on the server. No proxy is used for this server.
- `updraftd proxmox-setup` does all of this on the server: see [below](#setting-up-a-proxmox-ve-server). By hand, these rights are enough. Name your own storage and each bridge in `networks`; a template to copy has to be in the pool too:

```
pveum pool add updraft
pveum user add agent@pve
pveum role add UpdraftVms -privs "VM.Allocate VM.Audit VM.Clone VM.Config.CPU VM.Config.Disk VM.Config.HWType VM.Config.Memory VM.Config.Network VM.Config.Options VM.PowerMgmt VM.Snapshot"
pveum role add UpdraftStore -privs "Datastore.AllocateSpace"
pveum role add UpdraftNet -privs "SDN.Use"
pveum acl modify /pool/updraft -user agent@pve -role UpdraftVms
pveum acl modify /storage/local-lvm -user agent@pve -role UpdraftStore
pveum acl modify /sdn/zones/localnetwork/vmbr0 -user agent@pve -role UpdraftNet
pveum user token add agent@pve updraft -privsep 0
```

### Setting up a Proxmox VE server

With the agent's [package](../README.md#install) installed on the server and its config in `/etc/updraft/agent.json` (`root_certificate`, source, report),
run as root:

```
apt install --no-install-recommends dnsmasq-base ipxe   # only for --netboot; without the option, a boot menu entry comes along
updraftd proxmox-setup --bridge vmbr1 --address 10.20.0.1/24 --nat vmbr0 --netboot --dry-run
updraftd proxmox-setup --bridge vmbr1 --address 10.20.0.1/24 --nat vmbr0 --netboot
systemctl restart updraftd
```

- It makes the pool, the user `agent@pve` with the rights above, and its token, and puts them in the config's `vms`. The token is not shown.
- `--address` makes the bridge, without a physical port, and brings up only that one. The old network file is kept as
  `/etc/network/interfaces.before-updraft`. Without `--address` it uses a bridge that is there.
- `--nat` lets the machines on the new bridge reach out through another one. **This turns IP forwarding on for the whole server.**
- `--netboot` makes the agent the [boot server](netboot.md) on that bridge, with Debian's iPXE. It refuses a bridge with a physical
  port, since it would answer DHCP on your network.
- Everything is checked before anything is changed, and `--dry-run` shows the steps. Run it again to change something; it keeps the token.
  With another `--storage`, `--bridge` or `--pool` the rights on the old one stay: take them away with `pveum acl delete`.
- To let new machines enroll, add `netboot.agent_config` yourself, with an `enroll_code`: it goes over plain HTTP on that bridge.
- `--builds BRIDGE` makes a network for [build pools](build-pool.md#1-a-network-for-builds) instead.

To undo it: `pveum user delete agent@pve`, `pveum pool delete updraft`, `pveum role delete` for `UpdraftVms`, `UpdraftStore` and `UpdraftNet`,
and take the bridge out in Proxmox's page.

## The command

```json
{"vms": [
  {"op": "create", "name": "lab01", "hypervisor": "fusion", "mac": "00:50:56:00:12:34", "network": "lab",
   "boot": "ipxe-disk", "start": true,
   "spec": {"arch": "arm64", "cpus": 2, "memory_mib": 2048, "disk_gib": 20, "guest": "debian"}},
  {"op": "delete", "name": "lab00"}
]}
```

```
updraftctl fleet vm example --hypervisor fusion --dir lab        # vms.json, profiles.json and the preseed, with the same MAC
updraftctl fleet push ... --action netboot --profiles lab/profiles.json --machine VM_HOST_ID
updraftctl fleet push ... --action vm --vms lab/vms.json --machine VM_HOST_ID
```

The console has a form for this list, **Send… → Virtual machines**: it shows only the fields an
operation takes, checks them as you type, and offers the VMs and snapshots that machines reported. **Open…** and **Save as…** read and
write the same `vms.json`.

- `create` takes one source: a `spec` (an empty disk, or with `image` a filled one), a `template`, `copy_of` or `from_vm` (all below). Names are lower-case words of up to 40 characters, and MACs are lower case.
  **Fusion only accepts static MACs from `00:50:56:00:00:00` to `00:50:56:3f:ff:ff`.** The others take any unicast MAC.
- `copy_of` names a VM this agent made, on the same hypervisor: `{"op": "create", "name": "lab02", "hypervisor": "fusion", "copy_of": "lab01", "mac": …, "network": "lab",
  "boot": "disk"}`. The original must be shut down (`source-on`), its disk within `max_disk_gib` (`source-disk`), and there must be room for the copy and 1 GiB more
  (`disk-space`). The copy is whole and has its own disk: the original may be deleted. Its iPXE boot disk and its snapshots do not come along. CPUs and memory are the original's.
  Nothing is left of a copy that failed. In the console: tick the VM, **Copy…**. On the command line:
  `updraftctl fleet push ... --action vm --op copy --vm lab01 --as lab02 --as lab03 --hypervisor fusion --network lab`.
- After creating a VM, the agent reads its MAC back. If the hypervisor gave it another one, the entry fails with `mac` and
  the VM is kept (as the agent's own) so it can be deleted. The netboot profile would never match it.
- `shutdown` asks the system in the VM to shut down and counts as done once the VM is off: up to 5 minutes, then it fails with `still-on`. `stop` takes the power away
  (the console says **Power off**), and `reset` is the reset button, for one that hangs. What isn't saved in the VM is lost with both.
  UTM has no `reset` (`reset-unsupported`), Tart neither of the two (`shutdown-unsupported`).
- `start`, `stop`, `shutdown`, `reset`, `suspend`, `resume` and `delete` name a VM the agent made or took over, nothing else. The agent records what it
  last did to each VM (shown on the host in the console through the `vm.<name>` telemetry fact); that is not the
  VM's state, since someone may have used the hypervisor since.
- `snapshot`, `revert` and `delete-snapshot` name a VM and a snapshot: see [Snapshots](#snapshots).
- Entries run in order, one command at a time. The first failure stops the rest (`skipped`). There is one output line per
  VM, then the result.

## Permanent VMs

A VM that is to stay is made permanent, and then no command deletes it (`permanent`) until somebody releases it. A VM you made yourself, on Proxmox, is taken over and is
permanent from the start:

```json
{"vms": [{"op": "adopt", "name": "xp", "hypervisor": "proxmox", "from_vm": "Windows XP"}]}
{"vms": [{"op": "keep", "name": "lab01"}]}
{"vms": [{"op": "release", "name": "xp"}]}
```

- On the command line: `updraftctl fleet push ... --action vm --op adopt --vm "Windows XP" --as xp --hypervisor proxmox`, and `--op keep`, `--op release`, `--op shutdown`, `--op reset` with `--vm xp`.
- On the Proxmox server, as root, first give the agent the rights to it, by its number: `updraftd proxmox-setup --adopt 105` (several: `105,106`), then `systemctl restart updraftd`.
  The role `UpdraftKept` lets the agent see, start, stop and snapshot this VM. It has no right to delete or change it, so **Proxmox itself refuses that**, whoever asks with the agent's token.
  The command also makes the VM start with the server, and turns `manage_others` on. A VM in the agent's own pool is refused, since the agent may delete what is in there.
- Then take it over: in the console **Take over…** under the machine's virtual machines. `from_vm` is the name Proxmox shows, `name` what it is called here. Nothing is changed on the VM.
- The agent knows it by its number and its hardware UUID together, so a number that is used again never leads to another VM. One without a UUID, and a template, can't be taken over.
- It counts toward no limit for new VMs. It can be copied only while `copy_any` is on.
- `release` leaves a VM that was taken over to you. One the agent made stays its own and can be deleted again.
- When the owner turns `manage_others` off, nothing but `release` is done to the VMs that were taken over (`adopt-off`).
- Old Windows needs nothing special here: starting, powering off and snapshots are Proxmox's. A system without ACPI (Windows 95, NT 4) doesn't hear `shutdown`.

| Code | Means |
|---|---|
| `adopt-off`, `adopt-unsupported` | the owner's `manage_others` is off; not on Proxmox (refused) |
| `no-such-vm`, `source-ambiguous`, `adopted-already` | no VM of that name that the token may see; several; the agent has it already |
| `permanent`, `not-permanent` | it can't be deleted; there is nothing to release (refused) |

## Snapshots

Take one before a risky push, and go back to it if the push goes wrong. **Fusion, libvirt and Proxmox only**; a command that names another VM is
refused with `snapshots-unsupported`.

```json
{"vms": [{"op": "snapshot",        "name": "lab01", "snapshot": "before-2-1-0"}]}
{"vms": [{"op": "revert",          "name": "lab01", "snapshot": "before-2-1-0"}]}
{"vms": [{"op": "delete-snapshot", "name": "lab01", "snapshot": "before-2-1-0"}]}
```

```
updraftctl fleet push ... --machine VM_HOST_ID --action vm --op snapshot --vm lab01 --snapshot before-2-1-0
updraftctl fleet push ... --machine VM_HOST_ID --action vm --op revert   --vm lab01 --snapshot before-2-1-0   # asks first
updraftctl fleet push ... --machine GUEST_ID --action install --product app --version 2.1.0 \
                          --snapshot-first before-2-1-0 --snapshot-vm lab01 --vm-host VM_HOST_ID
```

- **Names** are 1 to 32 lower-case letters, digits and `-`, starting with a letter. Nothing else belongs in such an entry.
- **A revert loses everything since the snapshot, for good.** The console and the CLI say so and ask: the console has a
  box to tick, the CLI wants the snapshot's name typed (or `--confirm NAME` in a script; no answer is a no). Deleting a
  snapshot asks too. The approved command carries the exact name.
- **A revert (or a deleted snapshot) is valid for an hour** unless `--valid-for` or the console's **Valid for** says otherwise, so a host that is away does not
  go back a day later and lose more than was agreed to.
- **A running VM is powered off before a revert**, without shutting down, after every check has passed. It is not started
  again. The result says what state it is in, as the hypervisor tells it then. libvirt continues a guest
  whose memory is in the snapshot.
- **The guest's agent goes back in time too.** It forgets which commands it already ran, so the server gives it again any
  command newer than the snapshot that is still valid, *including the push that failed*. A push sent with
  `--snapshot-first` is therefore valid for an hour unless `--valid-for` says otherwise. Wait until it has expired before
  starting the VM again, or keep the VM off the network.
- **Memory.** A VM that is off has none to save ("disk only"). For a running or suspended one the agent looks at what
  Fusion wrote: a new `...-SnapshotN.vmem` file means the memory is in it. Without that file it says "not known".
  libvirt says it itself. A suspended libvirt VM is refused: its saved memory would not be in the snapshot. Going back discards that memory.
- **Checks, before anything is changed** (for every snapshot entry before the first entry of the command runs): the list
  could be read whole, the name is there exactly once (or not at all, for a new one), the VM's state is known, the limits
  and the free space suffice. `delete-snapshot` is refused while the VM runs. Later snapshots are kept: `andDeleteChildren`
  is never used.
- **Limits.** `max_snapshots` counts every snapshot of the VM, also ones made by hand. `max_snapshot_gib` bounds the space
  its snapshots take, and `max_disk_gib` its whole folder with them; the guest's memory is added when the VM is not off. This
  is measured when a snapshot is taken: **a snapshot's disk grows afterwards as the VM writes, and the agent does not stop
  that.** An old snapshot is never deleted to make room.
- **Failures** (`tool`) say what the VM is doing now and whether the snapshot is listed. After a failed revert the disk may
  or may not have gone back: check it before use. The tool may take up to two hours before it is stopped.
- **What the agent knows.** It keeps name, time, size when taken and memory of the snapshots it took, and how many the VM
  has in all, as the hypervisor listed them after its own last snapshot work. With `report.telemetry` on, that goes into
  the `vmsnaps.<vm>` and `vmsnap.<vm>.<snapshot>` facts (the newest 12 per machine). Names of snapshots made by hand are never
  reported; a VM that has not had snapshot work since this version is "not known".
- **`--snapshot-first`** approves the snapshot as its own command, waits up to an hour for it, and sends the push only once it
  was taken. It then waits for the machines the push names and prints the command that goes back, as the next step when the push
  failed. It never goes back by itself, and an unknown result is not reported as a failure. A push to groups or
  everyone is not waited for. An install's own failure is only seen with `report.install_logs` on; otherwise the
  result says the install was accepted.

| Code | Means |
|---|---|
| `snapshots-off`, `snapshots-unsupported` | the owner's `max_snapshots` is 0; the VM is not on Fusion, libvirt or Proxmox (refused) |
| `snapshot-exists`, `no-snapshot`, `snapshot-ambiguous` | the name is taken; missing; there twice |
| `snapshot-limit`, `disk-space` | an owner's limit; too little free space |
| `vm-running`, `vm-state` | stop or suspend it first; the VM's state or its list of snapshots could not be read |

**libvirt** keeps a snapshot inside the VM's own files, so all of them have to be qcow2: the disks, the iPXE boot disk and the UEFI boot variables.
`vm create` makes them so. A VM made before this version, or on a libvirt that cannot keep boot variables in qcow2, says so when a snapshot is
asked for; make it anew. Deleting a snapshot frees room inside the files, which do not get smaller.

**Why not Hyper-V or VirtualBox.** Theirs have not been tried.

**Why not Tart.** It has no snapshot command.

**Proxmox** takes them where the storage of every disk can: LVM-thin, ZFS, Ceph, or qcow2 files. Otherwise it says so and nothing is taken. The memory of a running VM goes along. Proxmox doesn't
say how large a snapshot is, so its size is "not known", `max_snapshot_gib` counts only saved memory, and the free space is that of the storage of the VM's first disk.
A server set up before needs `updraftd proxmox-setup` once more, for the right `VM.Snapshot`.

**Why not UTM.** UTM 4.7.5's scripting dictionary and `utmctl --help` have no snapshot command (UTM saves and loads QEMU
snapshots inside, for its own suspend, but offers none of it to scripts). Taking one with `qemu-img` in the VM's qcow2
files is not something this agent can show to be safe: scripting does not say where the files are, and they are in another
app's own folder; UTM's program carries `file.locking=off` among its QEMU options, so QEMU's lock may not stop a write
under a running VM; UTM appears to keep the UEFI variables apart from the disk images; and the `qemu-img` in UTM is a library, not a
program.

### From a disk image

`"image": "debian-13"` beside a `spec`, with `"boot": "disk"`: the new VM's disk starts as a copy of the image and is made as large as `disk_gib` says (`image-size` when the image is larger).
CPUs, memory and network come from the command as usual. The image itself is only read.

- **Formats:** qcow2, raw, vmdk and vhdx. The format is what the file's name ends in; for a name like `.img`, which may be anything, say `"format": "qcow2"`. It is never guessed from the
  content, and an image that refers to another file (a backing file, a data file, a second extent) is refused with `image-file`: it could pull in any file of the host.
- **Tools:** `qemu-img` for Fusion, UTM, libvirt and VirtualBox (on a Mac: `brew install qemu`; VirtualBox's own tool does not read every image). Hyper-V converts by itself and takes `.vhdx` only.
  Not on Tart, which cannot import a disk.
- **A cloud image lets nobody in** until something tells it who may. `seed` is a [cloud-init](https://cloudinit.readthedocs.io/) `user-data` file of yours, which the agent puts on a small
  second disk (`CIDATA`) with the VM's name as host name. It can also install and join the agent:

```yaml
#cloud-config
users:
  - name: lab
    ssh_authorized_keys: [ssh-ed25519 AAAA…]
```

- The seed disk stays with the VM and may hold secrets, so only your account can read it. A copy of the VM does not get it, but one of its own that says only the
  copy's name: cloud-init ties a system's network to the MAC address it had first, and would leave a copy offline. With it, the copy also gets its own host name and SSH host keys.
  A template or another VM of the host that cloud-init set up gets none: run `cloud-init clean` in it before it is shut down and copied.
- **Proxmox:** the image is a volume of the server, `"proxmox": "local:import/debian-13.qcow2"` (put it there on the server's page: storage, *Import*). The storage has to
  allow the content *Import*, and the token needs one right more, to read from that storage: `pveum role add UpdraftImages -privs "Datastore.Audit"` and
  `pveum acl modify /storage/local -user agent@pve -role UpdraftImages`. `seed` works there and on Hyper-V not at all
  (`image-seed`); give those an image that is ready for use.

### From any VM on the host

`"from_vm": "Windows 11"`, the name exactly as the hypervisor shows it, with `"boot": "disk"`. Only while the owner's `copy_any` is on (`copy-off` otherwise).

- The original has to be shut down and is only read. It never becomes the agent's own: it can't be started, stopped or deleted by a command. The copy can.
- Two VMs of that name: `source-ambiguous`; none: `no-source`.
- Folders that the original's owner shares with it are not shared with the copy (Fusion, VirtualBox).
- With `report.telemetry` the console is told the names of at most 32 of the host's VMs, only while the switch is on. UTM is asked only while it runs.
- Fusion has no list for scripts: the agent reads Fusion's own list and looks in *Virtual Machines* in the home folder.
- Hyper-V: generation 2, one disk, no checkpoints. Proxmox: VMs of the agent's node that its token may copy; `proxmox-setup` gives it no right to others' VMs, that is yours to add
  (`VM.Audit` and `VM.Clone` on `/vms/<number>`).

## How each hypervisor is driven

- **Fusion:**
  - Creating: `vmcli VM Create -n NAME -d DIR/NAME.vmwarevm -c arm-debian12-64`. vmcli also makes a 20 GB disk the
    `.vmx` does not use, which is replaced by `vmcli <vmx> Disk Create` at the size asked for. Then one
    `vmcli <vmx> ConfigParams SetEntry` per setting: memory, CPUs, EFI, the NVMe disk, the network (`e1000e`, a static
    MAC) and the boot disk as SATA. A bundle that `VM Create` left half made is removed; it did not exist before.
  - The boot disk: the raw image is copied into the VM's folder and attached through a `monolithicFlat` descriptor.
  - Cloning a template or copying a VM: `vmrun clone ... full`. Of a copied VM the iPXE boot disk, which Fusion copies too, is taken out.
  - Then `vmrun -T fusion start <vmx> nogui`, `stop <vmx> hard`, `suspend <vmx> hard` and `deleteVM`; resuming a
    suspended VM is `start` again. deleteVM leaves files the `.vmx`
    does not name (logs), so the bundle is then removed; the agent made it for this VM alone. Its snapshots go with it.
  - Snapshots: `vmrun -T fusion listSnapshots <vmx>`, `snapshot <vmx> NAME`, `revertToSnapshot <vmx> NAME` and
    `deleteSnapshot <vmx> NAME`; `vmrun -T fusion list` says whether the VM runs.
- **UTM:**
  - Every operation is a fixed AppleScript run by `osascript`, whose values come in as `on run argv` arguments, never as
    script text. `utmctl` cannot set a MAC, which is why AppleScript is used.
  - Creating: `make new virtual machine` (QEMU backend, a new drive of the given size, the boot image as a second drive,
    one network interface with the MAC).
  - Cloning a template or copying a VM: `duplicate`, then `update configuration` for the MAC and network, and without the boot disk. UTM does not say how large a disk
    is for the guest, so `max_disk_gib` is not checked again for a copy.
  - Suspending: `suspend virtual machine id … with saving` (the state is saved to disk); resuming is `start`, which UTM
    documents as starting or resuming a suspended VM.
  - **The first command makes macOS ask whether the agent may control UTM** (System Settings, Privacy & Security,
    Automation). Until the owner says yes, the result is `automation`.

- **libvirt:**
  - Always the user's own session (`qemu:///session`), never root's. The user needs access to `/dev/kvm`; without it, or for
    another architecture, the VM is emulated, which is very slow.
  - Creating: `qemu-img create`, then a description written with an XML library and given to `virsh define`: UEFI without
    Secure Boot, virtio disks and network, a serial console (`virsh -c qemu:///session console lab01`) and the guest agent's channel.
    Every VM has a VNC screen on a socket only the user can open, never a port. Windows guests (amd64 only) get SATA and an e1000e network card.
  - Snapshots: `virsh snapshot-create-as --atomic`, `snapshot-list`, `snapshot-revert`, `snapshot-delete`; sizes from `qemu-img info`. Pictures: `virsh screenshot`.
  - Cloning a template: it must be shut off and have one hard disk, which is copied whole. The copy has its own id and MAC,
    and its own copy of the UEFI variables, which hold what an installed system starts from.
  - Then `virsh start`, `destroy` (power off), `managedsave` (suspend) and `undefine`.
  - `bridge:` needs QEMU's bridge helper to allow that bridge (`/etc/qemu/bridge.conf`), which is the administrator's to set.
- **Hyper-V:**
  - The agent's user must be in *Hyper-V Administrators*. Fixed PowerShell scripts do the work; values reach them as environment
    variables, never as script text.
  - Generation 2, fixed memory, no automatic checkpoints, Secure Boot off (iPXE is not signed for it), the host's own
    architecture only (`arch` otherwise).
  - `"boot": "disk"` only. An empty disk makes the VM start from the network, so installing one needs a boot server that answers on
    its switch ([netboot.md](netboot.md)); there is no iPXE boot disk.
  - A template is a `.vhdx`, copied whole; the VM gets 2 CPUs and 2 GiB. A copy of a VM gets the original's. One with checkpoints is refused.
- **QEMU** (on a Mac, `brew install qemu`):
  - A VM is a folder under `dir`: its disk, the firmware's memory, `vm.json` with what it is, and QEMU's last words in `qemu.log`. Only your account can open it. QEMU itself
    keeps no list, so [any VM on the host](#from-any-vm-on-the-host) finds nothing here.
  - A running VM is the `qemu-system-…` process. The agent starts it apart from itself, so the VM goes on when the agent stops. State, power off and pictures go
    over QEMU's control socket in the VM's folder. The system allows such a path about 100 characters, so a long `dir` is refused.
  - The Mac's own architecture runs on Apple's hypervisor. The other one is emulated, which is very slow.
  - Network `user`: the VM reaches out, nothing reaches it. QEMU's shared and bridged networks need root on a Mac, which this agent doesn't have.
  - No snapshots and no `suspend`. No VNC and no window: the screen is there for pictures.
- **Tart:**
  - **From a template only, with `"boot": "disk"`.** iPXE crashes the VM as soon as it starts under Apple's firmware (`ipxe.efi` of December
    2026: "Internal Virtualization error"), and that firmware has no network driver for `snponly.efi` to use. So an empty VM could not
    install itself, and a `spec` is refused.
  - The host's own architecture only: Linux or macOS, no Windows.
  - Creating: `tart clone`, then `tart set` for the MAC. VMs live in Tart's folder (`~/.tart/vms`), not under `dir`.
  - A template is a local Tart VM that is stopped (`tart clone`). A name Tart does not have is refused, since Tart would fetch it from a
    registry: `tart clone` it by hand first. Tart is told not to clear the owner's cached images away to make room.
  - A running VM is the `tart run` process. The agent starts it apart from itself, so the VM goes on when the agent stops. Tart does not keep
    the network, so it is written beside the VM and given again at each start. Its output is `updraft-run.log` there.
  - A start counts once the VM has stayed running for 3 seconds: Tart says "running" before the VM really starts, and macOS allows only two
    macOS guests at a time.
  - No sound and no shared clipboard.
  - **`suspend` is refused.** Tart ends a VM that was not started for suspending, losing its work, and one that was has no source of random
    numbers, which an installer wants.
- **VirtualBox:**
  - The host's own architecture only; Arm needs VirtualBox 7.1 or newer.
  - Creating: `VBoxManage createvm` with a UUID the agent chose, `modifyvm` (UEFI, memory, CPUs, network, MAC), then a VDI disk and the boot
    disk, converted from the raw image, on a SATA controller.
  - A template must be off; `clonevm` copies its disks, and network cards after the first are taken out. It needs `"boot": "disk"`.
  - Then `startvm --type headless`, `controlvm poweroff`, `savestate` (suspend) and `unregistervm --delete`. That last one deletes every disk the VM
    uses, so a VM with a disk from outside its own folder is not deleted until somebody detaches it.
  - On `nat` the boot server can use this host's address on its own network. To keep it on the host alone (`"interface": "lo0"`, `"address": "127.0.0.1"`,
    `"serve_as": "10.0.2.2"`), make the VM with `"start": false` and allow it by hand before the first start:
    `VBoxManage modifyvm NAME --nat-localhostreachable1 on`. The guest then reaches everything that listens on the host's 127.0.0.1.
  - **Do not count on VirtualBox keeping guests off the host's 127.0.0.1:** 7.2.24 says no for a new VM but does not save that, and says yes once its
    service has started again.
  - **Slow lookups on `nat`:** when the host has IPv6 name servers, VirtualBox 7.2.24 gives the guest wrong IPv4 addresses for them, first in the
    list. Every lookup then waits 8 seconds, and its first questions go to an address that is not one of yours. VirtualBox's DNS proxy and
    host resolver settings do not change that. See the wrong addresses in the guest's `/etc/resolv.conf`, then take them out in the preseed:
    `d-i preseed/early_command string sed -i '/WRONG.ADDRESS/d' /etc/resolv.conf`. The installed system gets them again from DHCP. Or use another network.
- **Proxmox VE:**
  - `"boot": "disk"` only: the iPXE boot disk would be on the agent's machine. An empty VM starts from the network by itself, so installing one needs
    a boot server that answers on its bridge ([netboot.md](netboot.md)).
  - Creating: UEFI without Secure Boot, a virtio disk and network card (Windows, amd64 only: SATA and e1000e), a serial console, and on amd64 the CPU type `x86-64-v2-AES`. `arch` has to be
    the node's own.
  - A template is a VM's number; it must be off, and is copied whole. The copy's first network card keeps its kind, the others are taken out.
  - Then `start`, `stop` (power off), `suspend` to disk and delete. Each is a task on the server, and the agent waits for its end: 5 minutes, 2 hours
    for a copy. Past that the result is a failure that says Proxmox goes on with it.
  - **A VM is known by its number and its hardware UUID together**, looked at before every step: Proxmox gives a deleted VM's number to the next one.
    A VM that was moved to another node of its cluster is found there.
  - Deleting removes the disks the VM's description names, not others that carry its number.
- **libvirt's, Hyper-V's and VirtualBox's files** are in a folder per VM under `dir`, with a mark that names the VM. Deleting a VM removes that folder only
  while the mark is right.

## A clone is a new machine

A copy of a VM with the agent in it is a new machine to the fleet. Linux and Windows keep their machine id in a file, which is copied too, so the agent remembers
the UUID of the VM's virtual hardware (hashed, in `hardware.json` in its state folder). When that has changed at a start:

- it takes a new machine id, made of the old one and the new UUID;
- the original's key, certificate and settings from the fleet are deleted, and so is what the original was asked to do and had not finished or reported.
  An installation that was cut short is recovered, since its files were copied as well;
- the settings in `agent.json` stay, also the switches of the machine's owner, and so do the numbers of the commands it has seen: it does not run again what the original ran before;
- it has to join by itself. Its log says why, and `updraftctl status` shows `"copiedVm": true`.

**Joining a copy.** Run `updraftd enroll --code CODE` in it. Or let copies join on their own: put an `enroll_code` for several machines into the original's `agent.json`
**after** the original has joined. Joining takes the code out of the file, and an agent that has joined leaves a new one alone. Whoever can read that file or copy the VM can
then add machines, up to the code's number and end date.

This also happens to a VM that was restored **into a new VM** or registered anew with another UUID. It does not happen, and a copy still looks like its original,
- on a physical computer: one with a new mainboard stays who it is;
- when the UUID can't be read: an agent that does not run as root on Linux, one in a container, and a VirtualBox guest on Arm, which gets none;
- when the original's agent never ran in a version that remembers the UUID.

There, install the agent on first boot (`{{agent_install}}` in the answer file) rather than in the template. A Mac's id is its hardware's, so a copied Mac is always a new machine.

## What is verified

The argument lists and AppleScripts are checked by the test suite against fake tools. Run end to end on Apple silicon
(Fusion 25, UTM 4.7) with arm64 Debian 13 guests:
- an approved `vm create` built the VM and its iPXE boot disk;
- iPXE chained to the boot server, and Debian installed from the preseed with its guest tools (open-vm-tools;
  qemu-guest-agent and spice-vdagent);
- the agent's package and config were installed, and the VM enrolled with the fleet, reporting `machine.hypervisor`
  (vmware, qemu) and `machine.guest_tools = running`;
- `vm stop`, `vm start` and `vm delete` worked.

Copying a VM the agent made was tried for real with empty VMs on Fusion, UTM, VirtualBox, Tart, libvirt, QEMU and Proxmox: the copy had its own id and MAC, started, and could be deleted,
and the original stayed as it was. `UPDRAFT_UTM_TESTS=1 tst_vm_hosts` does UTM's part again, with VMs of its own.

**From an image:** Debian 13's arm64 cloud image with a `seed` was started for real on Fusion, UTM, VirtualBox, QEMU and libvirt (that one emulated, without KVM). The guest read its seed, had the
larger disk, and called back over the network; a copy of it did too, with its own name and MAC. Its hardware UUID stayed the same over a restart and was a new one in the copy, except on
VirtualBox, where an Arm guest has none. On Proxmox the image was imported, resized and started, but nobody looked into the guest.
`UPDRAFT_IMAGE_TESTS=<hypervisor> tst_vm_hosts` does it again.

**In a fleet:** on QEMU, approved commands made a VM from that image, whose seed installed the agent and joined it, then copied and started it. The original and the copy were online as two
machines, each with its own id and key. Copying the running VM was refused.

**From any VM:** tried for real on Proxmox only, with an empty VM of the server's owner that the token could see and copy. The other hypervisors are checked against stand-ins.

QEMU (Homebrew's, on Apple silicon): arm64 with Apple's hypervisor and amd64 emulated started, stopped, were pictured and copied; iPXE started and got an address. No system was installed over the
network in one. `UPDRAFT_QEMU_TESTS=1 tst_qemu` does it again.

libvirt (11.3, QEMU 10, user session, in a Debian container without KVM) made, started, suspended, resumed, stopped, cloned and deleted real VMs, took and
deleted snapshots of them off and running, went back to both, and pictured their screens;
no guest was installed in one. Hyper-V is checked against a stand-in only: **no VM was made with it yet**. On a Windows host nothing makes boot disks and seed disks yet. On Windows its scripts are also
read by PowerShell's own parser. `UPDRAFT_LIBVIRT_TESTS=1 tst_vm_hosts` does all that with a real VM where libvirt's session works.

Fusion (on Apple silicon) took snapshots of an empty VM off and running, went back to both, deleted one and pictured its screen:
a running guest's memory is saved (`...-SnapshotN.vmem`), and going back to it leaves the VM suspended, so `resume` goes on from there.
`UPDRAFT_FUSION_TESTS=1 tst_vm_hosts` does it again with a VM of its own.

Tart (2.43, on Apple silicon): an approved `vm create` copied a template with Debian 13 on it, the copy came up on the `shared` network with its MAC and
answered over SSH, went on running while the agent was stopped, and `vm stop`, `vm start` and `vm delete` worked. The template was installed by hand,
from a boot disk with the Debian installer's own kernel, since iPXE crashes there. On `host` and `bridged:` a VM started, but without a system in it, so
traffic was not checked. macOS guests were not tried.
`UPDRAFT_TART_TESTS=1 UPDRAFT_VM_LOADER=wait.efi tst_vm_hosts` does it again in a Tart folder of its own; `tests/agent/vm_wait_loader.c` says how to
build `wait.efi`, which is needed because a VM with nothing to boot powers off at once.

VirtualBox (7.2.24, on Apple silicon, its `nat` network): an approved `vm create` made a VM, iPXE started from its boot disk, and Debian 13 installed itself
from the preseed in a little over three minutes, once the wrong name servers were taken out (see "Slow lookups" above). The guest came up with its MAC and answered over SSH.
A copy of it as a template started with a MAC of its own, and `vm stop`, `vm start` and `vm delete` worked. The copy also has the template's port forwards.
An Arm guest gets no DMI data from the firmware, so the agent there tells VirtualBox by its PCI device (vendor 0x80ee), on Linux only.
Not tried on VirtualBox: amd64 hosts, Windows guests, the guest additions, the Updraft agent in a guest, and networks other than `nat`.
`UPDRAFT_VIRTUALBOX_TESTS=1 tst_vm_hosts` makes, runs, suspends, resumes and deletes a real, empty VM.

Proxmox VE (9.3.1 on arm64, itself in a VM): with a token limited to the rights above, an approved `vm create` made an empty VM and a copy of a template through a
real fleet server and agent; suspend, resume, stop and delete worked, also after the agent was restarted; the empty VM tried to start from the network. A VM that somebody
else had made under a number used before was left alone, and a server whose certificate is not trusted was refused. That server had no KVM, so its default was
changed to emulate guests. Not tried: an installed guest, an x86-64 server, a cluster of several nodes, VLAN tags, Windows guests.
On the same kind of server with 0.47.0: `proxmox-setup --adopt` for a VM made by hand, then with the agent's own token taking it over, snapshots with and without memory, going back, deleting them, `reset`, and `shutdown` of a small Linux that listens for its power button.
Deleting it was refused by Proxmox itself (403), and so was anything with a VM that was not handed over. Commands from a fleet, a Windows VM, and a click on **Open in Proxmox** were not tried there; the link's form is from Proxmox's own code.

`UPDRAFT_PROXMOX_TESTS=<an agent's config> tst_proxmox` does it again on the server that config names, with `UPDRAFT_PROXMOX_IMAGE=<volume>` and `UPDRAFT_PROXMOX_OTHER=<a VM's name>` also from those, and with `UPDRAFT_PROXMOX_ADOPT=<a VM's name>` the one that was handed over.

Not verified: copies of Windows guests, snapshots of a guest with an installed system, Intel Macs, VMware Workstation and ESXi.
