# Machines nobody visits

For a few machines in a basement or a cupboard, without a screen: an old Mac, a Proxmox VE server with VMs on it, perhaps a file server. You switch them on once and do the rest from your own computer. This is the order to do it in.
What each part does is in its own guide.

**Nobody has done all of this on real hardware yet.** Plan an evening with a screen nearby. Pull the plug of each machine on purpose, and call it done when it comes back by itself.

## 1. What power does

Updraft can't help a machine that has no power or stands still. So first:

- Each machine starts by itself after a power cut: on a PC a setting of its firmware, often "Restore on AC power loss".
- **An old Mac or PC hangs at a switch on the network** that you can turn off and on. On Mac OS 9, Windows 3.1 and RISC OS a program that hangs stops all the others, Updraft's keeper included.
- Some Macs show no picture, or a very small one, without a screen: a display plug (an adapter that says it is a screen) helps.

## 2. The Proxmox VE server

1. Install Proxmox VE, and Updraft's agent on it: [setting up a server](vms.md#setting-up-a-proxmox-ve-server).
2. Let the VMs you have come under Updraft, by their numbers, and then press **Take over…** in the console: [permanent VMs](vms.md#permanent-vms). They start with the server, and neither the agent nor Proxmox lets the agent's token delete them.
3. Set `vms.proxmox.page` to the address of Proxmox's pages. **Open in Proxmox…** then shows a VM's screen also while its system doesn't start.
4. Install an agent in each VM, as on any computer. Shutting down, snapshots and the power are the server's agent's; software, scripts, terminal and screen are those of the agent inside.

An old Windows in a VM is two machines in the console as well: the VM, which the server starts and resets, and the [client for old systems](old-systems.md) in it.
Windows 95 and NT 4 don't shut down when Proxmox asks them to. Shut them down from inside, or take a snapshot first and use **Power off**.

## 3. The fleet server

Your own computer sleeps, so the fleet server is better off on a small Linux VM on that server, made permanent and first in Proxmox's start order.
[The fleet server](fleet-server.md) has its options and what it keeps, and [alerts](alerts.md) tell you by mail when a machine has been silent for too long.

The server can't tell you that it is gone itself: with the Proxmox server off, everything is silent at once.

## 4. The old Mac

1. In **Energy Saver**, never sleep, and start again after a power failure where the Mac offers that.
2. In **General Controls**, switch off the warning about a Mac that wasn't shut down properly: it waits for a click.
3. Give it the same address each time, in your router or in **TCP/IP**.
4. [Install Updraft](old-systems.md#installing) and put aliases of Updraft and Updraft Keeper into **Startup Items**.
5. Quit Updraft by force once and see that it comes back: [when nobody is there](old-systems.md#when-nobody-is-there).
6. Restart it from the console.

An alert of another program, or a menu somebody left open, stops the screen session until somebody answers it there.

## 5. A file server

A Debian VM with Samba is enough: install `samba` [from its packages](packages.md), and have the agent [keep its service running](system-settings.md). Its data is on a disk of its own, and [a compliance rule](rule-language.md) tells you when that is nearly full.

Mac OS 9 and Windows 95 speak only old forms of file sharing, which modern ones switch off for good reasons. Give them a share of their own with nothing valuable on it, or use [files on machines](files.md), which needs no share.

Snapshots are no backup: they are on the same disks.

## 6. Builds

The same server can do your GitHub builds, each in a VM of its own that is deleted afterwards, and the old Mac can be a step of them: [build pools](build-pool.md).

## 7. From elsewhere

Use a VPN into your network, for example the one in your router. Updraft brings none, and neither Proxmox's pages nor an old computer belongs on the open internet.
