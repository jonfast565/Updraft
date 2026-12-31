# Ideas

What was thought of and not built. Nothing here is promised.

| Idea | Why |
|---|---|
| **Finding a server by itself** on the local network, and again when its address changes: [discovery-plan.md](discovery-plan.md) | nobody types an address |
| A file browser: look through a machine's folders, fetch and send files | today only files that the machine's owner listed can be collected |
| Checks without an agent: ping, a port, a web page, a certificate's end, SNMP | printers, switches and websites are not seen at all |
| Backup status (Time Machine, Windows Backup, restic, Borg), as a fact for rules and alerts | a missing backup shows only when it is needed |
| Processor and memory every few seconds while somebody looks at a machine, with a switch of its own | today a value comes once an hour at most |
| Taking a command back that no machine has fetched yet, for people as it is for automation | today only a new command helps |
| ⌘K to jump to any machine or command | fewer clicks |
| Snapshots on UTM, Hyper-V, VirtualBox and Proxmox; pictures on UTM, Hyper-V and Proxmox; a boot disk on Proxmox | [only some hosts](vms.md) have them |
| Parallels Desktop as a host for virtual machines | |
| Several pictures of a virtual machine's screen in a row | to watch a fast start |
| Proxy, the token of an update source, the Proxmox server and network boot set by the fleet, approved by a person | they are in each machine's own file today |
| HEVC and AV1 for screen sharing, and the pointer apart from the picture on Wayland | less data |
| macOS versions installed without somebody at the Mac | [macOS doesn't allow it](packages.md) to a program like this |
| A review by somebody outside the project: [outside-review.md](outside-review.md) | before it guards a fleet that matters |
