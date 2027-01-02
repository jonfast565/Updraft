# Not tried yet

What is written and tested against stand-ins, but was never seen working for real. Whoever tries one of these takes it off the list.
Guides with a list of their own are at the end.

## Systems and hardware

- **Intel and AMD processors**, on Windows, Linux and Macs: everything is built for them, but tried on ARM only.
- Windows on a real computer, and with Secure Boot. It was tried in virtual machines.
- An agent that runs as **root on a Mac with System Integrity Protection on** and replaces its own window and console: [self-update.md](self-update.md#when-it-doesnt).
- Installing an app for the whole Mac as root, from a `.dmg` or a `.pkg`, and macOS's question about "App Management".
- The console, the packager and the IDE used by a person on Windows and Linux. Their tests pass there.
- A screen reader, on any system.

## Fleet

- **Many agents at once.** The console was measured with 1,000 made-up machines; the server never had that many real ones.
- A database of many gigabytes. 400 MB were tried, with 100,000 logs.
- **Company sign-in** with anything but Keycloak: Microsoft Entra ID, Okta, Google.
- Windows' Credential Manager and Linux' Secret Service with a person's real key.
- The webhook to a real service over https, `--syslog` on Linux, alerts through a real mail provider.
- An update source on a real CDN or bucket, and a fleet server behind a real TLS proxy.
- Waking a computer that really sleeps, and fetching from a machine nearby between two real ones.
- Hardware keys for approving. They are not supported.

## Installing

- A `.deb` or `.rpm` made by `updraftctl` on older systems (`rpm` 4, older `dpkg`), and from an `apt` or `dnf` repository. They carry no signature of their own.
- A **Developer ID** and notarization on macOS, a bought certificate on Windows: [releases.md](releases.md#still-open).
- A prerequisite's real installer on Windows, such as the Visual C++ runtime.
- Activation over real https, through a proxy, or where a hotel's page comes first.
- German, French and Spanish in the installer's window were translated by a machine. Somebody who speaks them has to read them.
- A computer that sleeps, or changes its time zone, while an update waits for its time. Daylight saving was tried for Berlin only.

## Work on machines

- Operating system updates really installed, hidden or forced by Updraft on Windows and macOS: [packages.md](packages.md).
- Screens with several monitors, a computer without any, and H.264 by a graphics card on Linux: [desktop.md](desktop.md#screens-nobody-sits-at).
- [Sound](desktop.md#sound) in a screen session, with real devices: only made-up ones have been heard. The code for Linux and Windows was only compiled.
- [Files on machines](files.md) on Windows NT, Windows 3.1 and a 68K Mac, and by people in an everyday fleet. Fifty machines at once were made-up ones on one computer.
- Hyper-V. Copies of Windows machines. Suspending a machine on Fusion and UTM: [vms.md](vms.md#what-is-verified).
- Permanent VMs, shutdown, reset and snapshots on a Proxmox server with KVM, and [all of the basement guide](home-lab.md) on real hardware.
- [Build pools](build-pool.md) with GitHub itself, its real runner and a real Proxmox server: GitHub and Proxmox were made up, the network and the templates were tried by themselves. An old machine as a step of a build with a real old computer: it was the client for old systems on a new one.
- Starting a real computer over the network: [netboot.md](netboot.md).

## In their guides

[Old systems](old-systems.md) (every table says it), [virtual machines](vms.md#what-is-verified), [Windows](windows.md#what-is-verified), [updating Updraft itself](self-update.md#when-it-doesnt), [self-service](self-service.md), [AI clients](mcp.md), [the packager](packager.md#not-verified).
