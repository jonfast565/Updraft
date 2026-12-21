# Virtual machines

An agent on a Mac with VMware Fusion or UTM can be a **VM host**: a signed `vm` command creates, starts, stops and deletes
virtual machines there. With the boot server role on the same agent (`netboot` with `"dhcp": "none"`), a new VM boots from
a small iPXE disk, chains to the agent's `/boot.ipxe`, installs itself from its netboot profile, gets its hypervisor's guest
tools and the Updraft agent, and enrols.

## Why a boot disk

Fusion's and UTM's networks already have a DHCP server (Fusion's vmnet DHCP, Apple's for UTM), and a second one would clash.
So no DHCP options point the VM at the boot server. Instead each VM gets a FAT disk image holding iPXE's EFI loader
(`EFI/BOOT/BOOTAA64.EFI` or `BOOTX64.EFI`) and an `autoexec.ipxe` that takes an address from the hypervisor's DHCP and
chains to `http://<serve_as>:<http_port>/boot.ipxe`, trying again every 5 seconds. No dnsmasq and no root are needed. The
agent sets no boot order. The UEFI firmware passes over the VM's empty disk, which has no EFI loader, and boots the boot
disk. The installer then registers its own boot entry, which comes first from then on. A VM with nothing to install gets
`exit` from the boot server, and the firmware moves on to the next disk.

## The owner's settings (user scope only)

```json
"vms": {
  "enabled": true,
  "hypervisors": ["fusion", "utm"],
  "dir": "/Users/me/Virtual Machines.localized/Updraft",
  "templates": {"debian-base": "/Users/me/Virtual Machines.localized/Debian.vmwarevm/Debian.vmx"},
  "networks": {"lab": {"fusion": "vmnet8", "utm": "shared"}},
  "max_vms": 8, "max_memory_mib": 8192, "max_disk_gib": 128, "max_cpus": 8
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
- `templates`: VMs to clone (a Fusion `.vmx` path, or a UTM VM name).
- The boot disk's loader is the netboot `ipxe` pin for the VM's architecture, taken from the downloads folder only while
  it still has the pinned hash.

The agent keeps a record of the VMs it created: the `.vmx` path for Fusion, UTM's VM id. It starts, stops and deletes only
those (`not-ours` otherwise). Template VMs and anything else on the Mac are never touched.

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

- `create` takes a `spec` or a `template`. Names are lower-case words of up to 40 characters, and MACs are lower case.
  **Fusion only accepts static MACs from `00:50:56:00:00:00` to `00:50:56:3f:ff:ff`.** UTM takes any unicast MAC.
- After creating a VM, the agent reads its MAC back. If the hypervisor gave it another one, the entry fails with `mac` and
  the VM is kept (as the agent's own) so it can be deleted. The netboot profile would never match it.
- Entries run in order, one command at a time. The first failure stops the rest (`skipped`). There is one output line per
  VM, then the result.

## How each hypervisor is driven

- **Fusion:**
  - Creating: `vmcli VM Create -n NAME -d DIR/NAME.vmwarevm -c arm-debian12-64`. vmcli also makes a 20 GB disk the
    `.vmx` does not use, which is replaced by `vmcli <vmx> Disk Create` at the size asked for. Then one
    `vmcli <vmx> ConfigParams SetEntry` per setting: memory, CPUs, EFI, the NVMe disk, the network (`e1000e`, a static
    MAC) and the boot disk as SATA. A bundle that `VM Create` left half made is removed; it did not exist before.
  - The boot disk: the raw image is copied into the VM's folder and attached through a `monolithicFlat` descriptor.
  - Cloning a template: `vmrun clone ... full`.
  - Then `vmrun -T fusion start <vmx> nogui`, `stop <vmx> hard` and `deleteVM`. deleteVM leaves files the `.vmx`
    does not name (logs), so the bundle is then removed; the agent made it for this VM alone.
- **UTM:**
  - Every operation is a fixed AppleScript run by `osascript`, whose values come in as `on run argv` arguments, never as
    script text. `utmctl` cannot set a MAC, which is why AppleScript is used.
  - Creating: `make new virtual machine` (QEMU backend, a new drive of the given size, the boot image as a second drive,
    one network interface with the MAC).
  - Cloning a template: `duplicate`, then `update configuration` for the MAC and network.
  - **The first command makes macOS ask whether the agent may control UTM** (System Settings, Privacy & Security,
    Automation). Until the owner says yes, the result is `automation`.

## A clone is a new machine

A VM cloned from a template, or a disk image copied from another VM, starts with the same Updraft machine id as the
original if the agent was installed before the copy. Install the agent through the answer file (`{{agent_install}}`) on
first boot rather than baking it into templates.

## What is verified

The argument lists and AppleScripts are checked by the test suite against fake tools. Run end to end on Apple silicon
(Fusion 25, UTM 4.7) with arm64 Debian 13 guests:
- a signed `vm create` built the VM and its iPXE boot disk;
- iPXE chained to the boot server, and Debian installed from the preseed with its guest tools (open-vm-tools;
  qemu-guest-agent and spice-vdagent);
- the agent's package and config were installed, and the VM enrolled with the fleet, reporting `machine.hypervisor`
  (vmware, qemu) and `machine.guest_tools = running`;
- `vm stop`, `vm start` and `vm delete` worked.

Not verified: Intel Macs, VMware Workstation and ESXi, Linux hosts, Windows guests (next slice).
