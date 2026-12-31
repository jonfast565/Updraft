# Network boot (PXE): installing lab machines

An agent on the lab host can be the lab network's **boot server**. It runs dnsmasq for DHCP and TFTP, and it serves iPXE
scripts, kernels, initrds, ISOs and installer answer files over its own HTTP server. An approved `netboot` command tells it
which machines, by MAC, install what. Each listed machine installs **once**. Once its installer calls back, and for any
machine that is not listed, the boot server tells the machine to boot its local disk. Ubuntu (autoinstall), Debian
(preseed) and RHEL-family (kickstart: Rocky, Alma, Fedora, RHEL) installers are supported; UEFI and BIOS clients both
boot through iPXE. Windows 11 installs through WinPE and an SMB share: see [windows.md](windows.md). Proxmox VE installs with
its own unattended installer: see [below](#a-proxmox-ve-server).

## An agent that is not root: the boot helper

DHCP and TFTP need root. If your agent runs as you, on a Mac or a Linux workstation, set up the **boot helper**: a small service of root's that runs dnsmasq
on one network, for your agent and nobody else's. The agent does everything else: it checks the approved command and the files, serves them over HTTP and reports.

```
sudo updraft-boot-helper install --interface en0 --address 192.168.1.77 --dhcp proxy --bios undionly.kpxe --efi ipxe.efi
```

It shows the network, the account and the files, and asks before it changes anything. `--dhcp proxy` is for a network with a router ([below](#beside-a-router)).
`--dhcp dnsmasq --range 10.20.0.100,10.20.0.199` is for a network of its own, where this computer gives out the addresses. `--user` names the agent's account when it is not
the one that ran `sudo`. On Linux install the package `dnsmasq-base` first. Then, in the agent's config:

```json
"downloads": {"enabled": true, "hosts": ["deb.debian.org"]},
"netboot": {"enabled": true, "dhcp": "helper"}
```

The network is the helper's to know, so its keys are refused here. `report_clients`, `agent_config` and `windows` work as described below.

- `updraft-boot-helper status` says what it serves and what is out of date. To renew or change anything, run `install` again.
- `sudo updraft-boot-helper uninstall` removes all of it.
- dnsmasq runs only while your agent is connected. When the agent stops, DHCP stops.
- Tried on macOS 27 and Debian 13, on a network inside the machine: install, an address for another "machine", iPXE over TFTP (Debian), and uninstall. Not tried: a real computer that starts through it.
- Without the helper, netboot commands are refused with `boot-helper`. The agent tries again every minute.

**Whoever controls that account decides what machines on that network start from.** On a network you share, use a system agent on a computer of its own instead.

## The lab host

The boot server answers DHCP on one network, so it belongs on a network of its own. That is usually an isolated bridge
the VMs are attached to (libvirt `virbr1`, a Proxmox `vmbr1` without a physical port, or a macOS `bridge100`), with NAT
out so installers reach their package mirrors. In the system agent's config:

```json
"downloads": {"enabled": true, "hosts": ["deb.debian.org", "boot.ipxe.org"]},
"netboot": {
  "enabled": true,
  "interface": "virbr1",
  "address": "10.20.0.1",
  "dhcp_range": ["10.20.0.100", "10.20.0.199"],
  "ipxe": {"bios": {"name": "undionly.kpxe", "sha256": "..."}, "efi": {"name": "ipxe.efi", "sha256": "..."}}
}
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | `false` | Turn the role on. |
| `dhcp` | `dnsmasq` | `dnsmasq`: this agent is the network's DHCP and TFTP server, which needs the system agent. `none`: another DHCP server (the hypervisor's) sends iPXE clients here, and only HTTP is served. `proxy`: for a network that has a DHCP server, such as a home router: see [below](#beside-a-router). `helper`: the [boot helper](#an-agent-that-is-not-root-the-boot-helper) does it. |
| `interface`, `address` | | The lab network's interface and this host's IPv4 on it. The agent refuses to start when the interface does not carry the address. |
| `netmask` | `255.255.255.0` | |
| `dhcp_range` | | `[first, last]` in the address's subnet, not including the address. |
| `router`, `dns` | the address | The default route and name servers DHCP hands out. |
| `lease_minutes` | `60` | |
| `http_port` | `8069` | Boot files and configs are served on `address:http_port`. |
| `serve_as` | the address | The address clients use to reach the server, when it differs (behind NAT). |
| `dnsmasq` | found in the usual sbin folders | An absolute path to dnsmasq. Rarely needed: see [dnsmasq on a Mac](#dnsmasq-on-a-mac). |
| `ipxe.bios`, `ipxe.efi`, `ipxe.arm64` | | `undionly.kpxe`, `ipxe.efi` and `ipxe-arm64.efi`, pinned by SHA-256, from the downloads folder. dnsmasq needs at least one of them. |
| `report_clients` | `false` | Name MACs and addresses in the command's output. Without it the output names host names only. |
| `agent_config` | | The `agent.json` that new machines get with the agent: `root_certificate`, `report.url` and, so that they [join the fleet](central-control.md#machines) by themselves, `enroll_code`. Make a code for as many machines as you install and for a few days: it is readable on the lab network. |
| `work_dir` | `<state_dir>-netboot` | dnsmasq's config, hosts file, leases and TFTP files. These are world-readable, because dnsmasq reads them after it drops root, so they sit beside the private state folder rather than in it. |

dnsmasq runs with `port=0` (no DNS) and `bind-interfaces` on that interface only, under a config the agent writes in
`work_dir`. The agent checks the config with `dnsmasq --test` before it starts dnsmasq. When dnsmasq stops, the agent
starts it again, and gives up after five stops in five minutes. If the boot server cannot start (the bridge is not up
yet, the port is taken, dnsmasq or an iPXE file is missing), the agent tries again every minute. A plan it was serving
before a restart waits for that; if the command expires first, it fails with the problem's code. Without the system
agent (`needs-system`), a plan fails at once. Plain BIOS PXE clients get `undionly.kpxe` and
UEFI x86-64 clients get `ipxe.efi`, UEFI arm64 clients `ipxe-arm64.efi`, over TFTP. iPXE clients (user class `iPXE`) get `http://address:port/pxe.ipxe`.

With `dhcp: none`, point the other DHCP server at `http://serve_as:http_port/pxe.ipxe` **for iPXE clients only**
(ISC dhcpd: `if exists user-class and option user-class = "iPXE"`). Otherwise send iPXE clients a file name served over
TFTP that holds the same lines `/pxe.ipxe` returns. The Debian installer reads an http address in the DHCP file name
as its preseed address, so handing that URL to every client stops it.

### dnsmasq on a Mac

Homebrew's dnsmasq belongs to your account, so any program of yours could replace it, and root would run the replacement. A system agent therefore doesn't start it. Give it a
copy that only administrators can change:

```
sudo updraftd protect-dnsmasq
```

It shows the file and its SHA-256 and asks first. The boot helper's setup makes the same copy by itself. The copy is not renewed when Homebrew updates dnsmasq: the agent's log and
`updraft-boot-helper status` say when it is older, and the same command renews it. A path in `netboot.dnsmasq` still counts, but the log warns when others can change that file.

### Beside a router

With `"dhcp": "proxy"` the network keeps its own DHCP server. dnsmasq hands out no addresses; it only tells PXE clients where to
boot from. It needs the system agent or the boot helper; without the helper, `interface`, `address`, `netmask` and `ipxe`, and no `dhcp_range`, `router` or `dns`:

```json
"netboot": {"enabled": true, "dhcp": "proxy", "interface": "en0", "address": "192.168.1.77", "ipxe": {"bios": {"name": "undionly.kpxe", "sha256": "..."}, "efi": {"name": "ipxe.efi", "sha256": "..."}}}
```

Every machine on that network that boots from the network gets iPXE from here, and boots its own disk unless a profile lists it.
The boot server and the machine must be on the same network, and the router must not hand out boot information of its own. Give
the boot server a fixed address. Turn Secure Boot off on the machine: iPXE is not signed for it.

**When it refuses or fails,** the answer is one word: `netboot-off` (the owner's switch), `needs-system` (it needs root, or the [helper](#an-agent-that-is-not-root-the-boot-helper)), `boot-helper`,
`interface`, `dnsmasq`, `port` or `file`: that part is missing, taken or can't be read. The command's output says more.

## A machine to install

1. Fetch the boot files to the boot server with approved `fetch` commands. You can push them all at once, because they
   download one after another. For Debian these are the netboot `linux` and
   `initrd.gz` from `deb.debian.org/debian/dists/bookworm/main/installer-amd64/current/images/netboot/debian-installer/amd64/`.
   For Ubuntu they are `vmlinuz` and `initrd` from the live-server ISO's `casper/` folder, plus the ISO itself. The
   installer loads the whole ISO into memory, so give Ubuntu machines at least 4 GiB more than the install needs. For Rocky
   they are `images/pxeboot/vmlinuz` and `initrd.img`.
2. Start a profiles file and its answer file:
   ```
   updraftctl fleet netboot example --kind debian --dir lab01
   ```
   Set the MAC and host name, put in the files' SHA-256s, and edit the answer file (users, keys, disks). The answer file
   must call `{{done_url}}` last:
   - preseed: `late_command`
   - autoinstall: `late-commands`
   - kickstart: `%post`

   Other placeholders are `{{hostname}}`, `{{mac}}` and `{{server}}`.

   To install the Updraft agent too, add `"agent": {"name": "updraft-agent_0.1.0_arm64.deb", "sha256": "..."}` to the profile
   and `agent_config` to the owner's settings; `{{agent_install}}` in the answer file then installs both. The package has to be in the
   downloads folder like the other files. [How to build it](building.md).
3. Send the profiles to the boot server:
   ```
   updraftctl fleet push ... --action netboot --profiles lab01/profiles.json --machine BOOT_SERVER_ID
   updraftctl fleet output --command ID --machine BOOT_SERVER_ID --follow
   ```
4. Power the machine on with network boot first in its boot order.

Without files, steps 2 and 3 are a form in the console: **Send… → Network boot**. It has a
field for everything a profile holds, checks each as you type, takes a file's SHA-256 from a copy on your computer, fills in an example
answer file and offers the placeholders. **Open…** and **Save as…** read and write the same `profiles.json`, with the answer file in it;
the saved file is readable only by you, since an answer file may hold a password. **Clear all profiles** is a choice of its own there.

A netboot command replaces the boot server's whole set of profiles, and `{"profiles": []}` clears it. The boot server
checks every file a profile names against its hash before it serves it. Until the files are checked, or if one does not
match, the machine boots locally. The command's output follows each machine through these steps:
- its network boot
- the installer fetching its answer file
- the installer's call back

The command is **applied** when every machine has called back. It **fails** with `file` when a file does not match, with
`timeout` when the command expires first (the call back is never assumed), and with `replaced` when a newer netboot
command arrives.

The profile's `cmdline` adds kernel arguments. It is plain text without quotes, `$`, `;`, `|`, `&`, `#` or backslashes,
because it goes into an iPXE script. RHEL-family installs need the install source there, for example
`inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/`.

## Trying it on one machine with QEMU

QEMU's user network has a DHCP and TFTP server of its own, and its NIC ROMs are iPXE. To try it, run an agent in user
scope with `"dhcp": "none", "interface": "lo0", "address": "127.0.0.1", "serve_as": "10.0.2.2"`, put the lines
`/pxe.ipxe` returns in a folder as `boot.ipxe`, and run:

```
qemu-system-x86_64 -m 1536 -nographic -netdev user,id=n0,tftp=FOLDER,bootfile=boot.ipxe \
  -device virtio-net-pci,netdev=n0,mac=52:54:00:12:34:56 -boot n
```

That boots BIOS. Homebrew's UEFI firmware (`edk2-x86_64-code.fd`) has no network boot of its own, and QEMU's NIC ROMs
only add a UEFI network driver. To try UEFI, boot iPXE's UEFI program from a FAT folder instead. Put
`https://boot.ipxe.org/x86_64-efi/ipxe.efi` at `ESP/EFI/BOOT/BOOTX64.EFI` and run:

```
cp /opt/homebrew/share/qemu/edk2-i386-vars.fd vars.fd
qemu-system-x86_64 -machine q35 -m 1536 -nographic \
  -drive if=pflash,format=raw,readonly=on,file=/opt/homebrew/share/qemu/edk2-x86_64-code.fd \
  -drive if=pflash,format=raw,file=vars.fd -drive file=fat:rw:ESP,format=raw,if=virtio \
  -netdev user,id=n0,tftp=FOLDER,bootfile=boot.ipxe -device virtio-net-pci,netdev=n0,mac=52:54:00:12:34:56,romfile=
```

Once the machine has installed, the UEFI script ends with `exit 1`, and the firmware moves on to its next boot entry. After a plain
`exit` some firmware shows its boot menu instead. `/boot.ipxe`, which the [VM boot disks](vms.md) chain to, ends that way for their sake.

## A Proxmox VE server

`"kind": "proxmox"` installs Proxmox VE on an empty machine, then the Updraft agent, and lets that agent make VMs there.
**It erases the disk the answer file names.** The machine needs a 64-bit processor with virtualization turned on, and memory for the
whole ISO (about 1.6 GB) besides the installer.

1. Prepare Proxmox's ISO once, on any Debian or Proxmox machine with their `proxmox-auto-install-assistant` and `xorriso`. The address
   is the boot server's and always ends in `/proxmox`:

   ```
   mkdir OUT
   proxmox-auto-install-assistant prepare-iso --fetch-from http --url http://BOOT_SERVER:8069/proxmox --pxe-loader ipxe --output OUT proxmox-ve.iso
   ```

2. Put the three files it writes (`vmlinuz`, `initrd.img`, the ISO) and the agent's `.deb` in the downloads folder, and `agent_config` in
   the owner's settings.
3. `updraftctl fleet netboot example --kind proxmox --dir DIR` writes a profile and the answer file. Set the MAC, the hashes, the disk, a
   password hash and your SSH key. Proxmox checks it with `proxmox-auto-install-assistant validate-answer FILE`.
4. Push it like any other profile and start the machine from the network.

The installer asks `/proxmox` for its answers and says which network cards the machine has; the profile is found by its MAC. From then on
the machine boots its own disk, so to install it again, push the profile again. At its first start it installs the agent, runs
`updraftd proxmox-setup --bridge vmbr0` and only then reports that it is done. VMs are then on the same network as the server.

The fleet server checks profiles too: update it before you push this kind.

Tried with Proxmox VE 9.3-1 on empty emulated machines: x86-64 with BIOS and arm64 with UEFI. Each installed itself, set its agent up
and called back. The `proxy` mode was tried apart from that, beside a stand-in router, up to the machine's boot script (x86-64 with BIOS and UEFI,
arm64 with UEFI). Not tried: a real machine, a full x86-64 install with UEFI,
`undionly.kpxe` started by a network card's own PXE ROM (QEMU's is iPXE already), and a Mac's dnsmasq or Wi-Fi as the boot server's side.
