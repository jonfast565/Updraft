# Feature ideas

A proposal for review, written 2026-12-21. The table says what has been built since; the sections below are the original text. Sizes are S, M and L.

Out of scope here because they are in progress elsewhere:
- start, stop and pause for running jobs and VMs;
- the Windows `.exe` and MSI installers for the agent, server and console;
- the live channel (WebSocket, then SSE, then long-poll) and everything else in [plan-live.md](plan-live.md), P1 to P9.

Several ideas below *depend* on plan-live items (P2b live channel, P6c signed Cancel, P9 per-machine enrollment and the
Keychain). They are named as dependencies, not proposed again.

## Summary

| # | Idea | Size | Priority |
|---|---|---|---|
| A | **Screen viewing, view-only** (done as screen sharing: [desktop.md](desktop.md); pictures of lab VM consoles: [collect.md](collect.md#pictures-of-vm-screens)) | M, then M-L | Done |
| B | **Remote control** (mouse and keyboard) (done: [desktop.md](desktop.md)) | L+ | Done |
| 1 | Retention and ageing on the fleet server (done) | S | High |
| 2 | Two-person and per-operator signing for high-risk actions (done: [approval-keys.md](approval-keys.md#two-people)) | M | High |
| 3 | Security posture facts for compliance (done) | M | High |
| 4 | VM snapshots: take and revert around a risky push (done for Fusion and libvirt: [vms.md](vms.md#snapshots)) | S-M | High |
| 5 | Staged rings with automatic halt in the console (done: [fleet-console.md](fleet-console.md#staged-rollouts)) | M | High |
| 6 | End-to-end encrypted script bodies and output (done for scripts: [encrypted-scripts.md](encrypted-scripts.md)) | M | Medium |
| 7 | Server-side audit log and event export (done: [fleet-console.md](fleet-console.md#server-record)) | S-M | Medium |
| 8 | Compliance remediation: "fix the failing machines" (scripts done, see [fleet-console.md](fleet-console.md#compliance)) | M | Medium |
| 9 | Collect a diagnostic bundle (signed, owner-listed paths) (done: [collect.md](collect.md)) | M | Medium |
| 10 | OS updates and reboots with deferral (done: [packages.md](packages.md), [restarts.md](restarts.md)) | M-L | Medium |
| 11 | Known-vulnerable versions as a compliance rule (done: [vulnerabilities.md](vulnerabilities.md)) | M | Lower |
| 12 | More hypervisors: libvirt/QEMU on Linux, Hyper-V, Tart, VirtualBox, Proxmox VE (done; all but Hyper-V tried for real: [vms.md](vms.md)) | M each | Lower |

Built on 2026-12-22, not from this list: finding machines by a condition, tags and notes, exceptions from rules, compliance over time, forgetting a machine,
a notice when a ring can be signed and CSV export ([fleet-console.md](fleet-console.md)); deltas made by `release create`; packages from a machine
nearby ([nearby.md](nearby.md)); Wake-on-LAN ([wake.md](wake.md)); Prometheus metrics (README).

Built on 2026-12-25, not from this list: all disks and their health, alerts by mail and webhook ([alerts.md](alerts.md)), each machine's history, local accounts
([local-accounts.md](local-accounts.md)), and services, processes and the log ([manage.md](manage.md)). Looked at then and left out:

| Idea | Why it is worth having | Size |
|---|---|---|
| A file browser: look through a machine's folders, fetch and send files | today only files a machine's owner listed can be collected | M-L |
| Checks without an agent (ping, a port, a web page, a certificate's end, SNMP) | printers, switches and websites are not seen at all | M |
| Backup status (Time Machine, Windows Backup, restic, Borg): when the last one worked | a missing backup shows only when it is needed; it could be a fact for rules and so raise an alert | S-M |

---

## A. Screen viewing (view-only)

### What it is for
- **Watching a lab VM boot or install.** BIOS, iPXE, the Debian or Windows installer, a hang at "Waiting for network".
  Today the only signal is the netboot command's output and a `timeout` when the installer never calls back
  ([netboot.md](netboot.md), `libs/agent_work/src/BootServer.cpp`). A picture of the stuck screen answers "why" in one look.
- **Watching a vendor install.** A vendor installer that shows a dialog and waits until it times out
  (`ExternalInstaller.cpp`, 1 MiB output tail) produces no useful output. A screenshot of the dialog does.
- **A user's error dialog.** "It says something about a licence." A helpdesk wants to see the message, not run a script.

### Snapshot or live stream
| | Snapshot on a signed command | Live stream |
|---|---|---|
| Transport | Fits today's outbox (`ReportOutbox`) as one upload | Needs P2b's **WebSocket** rung. SSE carries server→agent only and long-poll carries only a wake, so neither can carry frames ([plan-live.md](plan-live.md)). The HTTP server has no chunked bodies and serves one request per connection today. |
| Signing | One command per picture, like any other: signature, expiry, serial, target | A signed session grant, then frames on a channel the grant authenticates (see B) |
| New server work | A binary upload path. Script output is plain text capped at 1 MiB (`scripts.max_output_kib`), so images need their own endpoint, size cap and retention | An Asio/Beast relay holding two sockets per session, with back-pressure |
| Codec | PNG or JPEG, one per command | Something that compresses screen content well (VP8/VP9, H.264), dirty-rectangle tracking, frame pacing |
| Size | M | L, after P2b |

Snapshots answer every use above except watching a fast boot, and a burst ("one frame every 2 s for 60 s") covers that.

### Where capture can run
The agent cannot capture the user's screen from where it runs. A system `updraftd` is a root launchd daemon, a
LocalSystem service in session 0, or a system systemd unit.
- **macOS:** ScreenCaptureKit needs the Screen Recording (TCC) grant. Per Jamf and TidBITS reports, MDM cannot
  pre-approve it. Since Sequoia, macOS asks the user again about once a month. A forum post mentions a later
  MDM key to suppress the prompts; it is unconfirmed, so check Apple's device-management repository first.
- **Windows:** the Desktop Duplication API works inside the user's session, so a session-0 service has to start a
  helper there. Microsoft states that a viewer does not see UAC prompts **by design**, and the Winlogon desktop is
  locked down to a few accounts. Expect black frames on the secure desktop. Don't work around it.
- **Linux:** X11 lets any client in the session read the screen. Wayland requires the xdg-desktop-portal ScreenCast
  interface, which asks the user and delivers frames over PipeWire. Backends differ (GNOME, KDE, wlroots).

So capture belongs in a **per-user helper**, most naturally the `updraft` tray app (`libs/ui/src/TrayController.cpp`),
which already talks to the agent over IPC (`libs/ipc`, `ui::QtAgentClient`). The new pieces are an IPC method from the
agent to the user-session app, and the capture code on each OS. That per-OS helper is the bulk of the cost.

**VMs are the exception.** The agent drives the hypervisor as the owner's user, and the VMs are its own (recorded by
`.vmx` path or UTM id, [vms.md](vms.md)). The hypervisor can show the console from the host, and no person in the guest
needs to consent. Note:
- `vmrun captureScreen` needs a guest login and running VMware Tools, so it **cannot show boot or installer screens**.
  Don't use it for this.
- Use a host-side display instead: Fusion's per-VM VNC display (`.vmx` `RemoteDisplay.vnc.*` keys), or QEMU's own
  display or `screendump` for UTM's QEMU backend. Both are **unverified on Fusion 25 and UTM 4.7**. Check before building.
  If either is enabled, bind it to `127.0.0.1` only and let the agent read it.

### Consent, indication and privacy
- **New opt-in, off by default:** `screen.view: {enabled, vms, desktop, ask}`. `vms` covers the agent's own VMs.
  `desktop` covers the logged-in user's screen. Document it in the README's "Fleet reports" with the other opt-ins.
- **Ask the person at the screen** when someone is logged in (`ask: true` by default). The tray app shows
  "Your administrator wants to see your screen: Allow once / Deny", and nothing is captured without an answer.
  Locked or logged-out machines get no capture. Facts, not verdicts: report `screen: no-session`.
- **Visible indicator.** The OS's own (the macOS recording indicator, the portal's indicator) plus a tray notice through
  `notify::Notifier` for every capture: "A screenshot was sent to your administrator at 14:02". Never silent.
- **Redaction and caps.** One display, a downscaled image (for example 1280 px wide), at most N per hour, set by the agent.
- **Storage.** Images are the most sensitive data the product would collect. The server keeps them unencrypted with no
  ageing today, the open point in [SECURITY-AUDIT.md](SECURITY-AUDIT.md) "Scripts and install logs". So ship them
  encrypted to the console (idea 6) and aged out after hours, not kept (idea 1).
- **What a leaked key can do:** take pictures of screens on machines that turned `desktop` on, which shows a person at
  their screen. That is why `ask` defaults to on and the owner can't be bypassed by a command.

### Recommendation for screen viewing
1. **Build the VM console snapshot first (M).** Done as a signed `collect`, without the burst; what follows was the plan. Add a `vm` op `screenshot` (`libs/fleet/src/Vms.cpp`, `VmRunner.cpp`)
   with a burst option. Show it in the Rollouts output pane beside the netboot lines, and on the Machines inspector for a VM
   host. It needs a binary upload, a cap and a short retention, and no end-user consent. It answers "why did the install
   hang" for labs, which is where the product is strongest.
2. **Then desktop snapshots on a signed command (M-L).** Use the tray-app helper, with `screen.view.desktop` and local
   consent. Start with macOS (ScreenCaptureKit) and Windows (Desktop Duplication in the user's session); Linux X11 is
   easy and Wayland goes through the portal.
3. **A live view only after P2b's WebSocket rung exists.** Treat it as a series of snapshots with a session grant, not
   a new protocol.

---

## B. Remote control (screen plus mouse and keyboard)

### Who would use it, and what it adds
- **Helpdesk:** walk a user through a GUI they can't describe, change a setting with no CLI, click through a
  vendor wizard that has no silent mode.
- **Lab:** finish an installer screen that the answer file missed, or log in to a VM whose network is broken.

What signed scripts, VMs and the console views can't do: **interactive, unscripted GUI work**. Everything that can be
scripted is already better as a signed, reviewable, repeatable `run-script`, and the console keeps its history
(the Scripts page).

### Costs
- **Security: it breaks the core model.**
  - Today every action is an Ed25519-signed, expiring, serial-numbered command checked by the agent; the relay can
    only drop or delay ([SECURITY-AUDIT.md](SECURITY-AUDIT.md), "Fleet console"). Live input can't be signed per
    keystroke with the publisher key; nobody will unlock an offline key per click.
  - The way to keep the model: **sign a time-boxed session grant.** It carries the target, a short expiry, the serial,
    scope (`view` or `control`), and the console's **ephemeral public key**. Then run an end-to-end authenticated
    channel to that key (libsodium is already linked, `libs/base/src/Crypto.cpp`), so the relay forwards bytes it can't
    read or inject into. That is a new trust surface: a session key in memory that grants input as the user.
  - **What a leaked key can do:** drive the desktop of every machine that turned control on, as the logged-in user.
    With a system agent the helper starts in the user's session, so it may reach an admin's session.
  - **Consent:** the person at the screen must accept, see a persistent banner, and be able to end it with one click.
    Unattended control of a logged-out machine is the riskiest mode, and the one helpdesks ask for.
- **Engineering size: L on each OS.**
  - macOS: ScreenCaptureKit plus the Accessibility grant to post events (`CGEventPost`). Both are TCC grants a user
    must give. The login window and secure input fields refuse synthetic events.
  - Windows: Desktop Duplication and `SendInput` in the user's session, a helper started from the session-0 service,
    desktop switching, and the UAC secure desktop, which is blocked by design.
  - Linux: X11 (XTest) works. Wayland needs the RemoteDesktop portal (with ScreenCast) and a user prompt, and
    compositor support varies.
- **Latency and codecs.** Every frame goes agent → relay → console, so latency is two network legs plus encode. That
  needs a real video codec, adaptive bitrate, cursor shapes, keyboard layouts, clipboard and multiple monitors.
  A remote-desktop product is mostly this work, and Updraft's server has no streaming connection API yet.

### Alternatives, best first
1. **Use the hypervisor's own console for VMs.** Fusion and UTM already show it on the VM host. Updraft can make it
   reachable (idea A's VNC display on `127.0.0.1`) instead of re-implementing it.
2. **Broker an existing tool over a tunnel the agent opens on a signed command.** The grant names the local port
   (3389 RDP, 5900 VNC or Apple Screen Sharing), an expiry and the console's ephemeral key. The agent connects only
   to `127.0.0.1:<port>` and only to ports the owner listed (`tunnel.ports`). The console launches the OS's own client.
   - Apple Screen Sharing can't be turned on by script since macOS 12.1 (`kickstart` no longer enables it; Apple
     says to use MDM), so the owner or MDM must turn it on.
   - The existing tools handle codecs, input, multiple monitors and the secure desktop's rules. Updraft adds the
     signed, expiring, audited access.
3. **Embed an established library**, if a built-in viewer is wanted later:
   | Project | Licence | Fit |
   |---|---|---|
   | FreeRDP | Apache-2.0 | RDP client and server libraries; best licence fit |
   | Apache Guacamole | Apache-2.0 | Clientless gateway (RDP, VNC, SSH); a model for the relay |
   | noVNC | MPL-2.0 (core) | Browser VNC client |
   | LibVNCServer | GPL-2.0-or-later | VNC server library; linking makes a derivative work |
   | RustDesk | AGPL-3.0 | Complete product; network copyleft |
   | MeshCentral | Apache-2.0 | Complete self-hosted device management with remote desktop; a reference design |

   Updraft has no LICENSE file yet. Copyleft constrains embedding GPL or AGPL code, so decide the project's licence
   before choosing.
4. **View-only snapshots** (A) cover "show me the error" without input.
5. **A remote shell** is `run-script` today. An interactive shell has the same per-keystroke signing problem as
   control, and the same session-grant fix, at a fraction of the size. It needs P2b too.

### Recommendation
**Don't build remote control into Updraft now.** The unique value is small next to signed scripts plus screen
snapshots. The cost is L on each OS, and it replaces the product's best property, "the relay can't do anything a
signed command didn't say", with a live session key.

If demand appears, the smallest valuable slice is **a signed, expiring tunnel grant to a local RDP or VNC port
the owner listed**, end to end encrypted to the console's ephemeral key, with a tray banner and an audit entry. It needs
P2b's WebSocket rung. Build A first; it is part of the same path.

---

## Other ideas

### 1. Retention and ageing on the fleet server (S)
- **Value:** the server's database stops growing without limit, and sensitive output doesn't stay forever.
- **Gap:** "no retention limit yet: old reports are never deleted" (README, "Fleet reports"); script output "does not
  age it out yet" ([SECURITY-AUDIT.md](SECURITY-AUDIT.md)). Only telemetry history is pruned
  (`libs/server_stores/src/MachineStore.cpp`).
- **Builds on:** `ReportStore.cpp`, `MachineStore.cpp`, `libs/db` (both SQLite and PostgreSQL); a periodic sweep on the
  server's event loop. Flags such as `--keep-output-days`, `--keep-reports-days`, and per-type caps.
- **Privacy:** an improvement. Default to a short window for output and images.

### 2. Two-person and per-operator signing for high-risk actions (M)
- **Value:** one stolen laptop key no longer means remote code execution on the fleet. Who signed what becomes visible.
- **Gap:** "a leaked publisher key becomes remote code execution on every machine that enabled scripts"; one key signs
  policies, manifests and commands (O11).
- **Design:** agent config `command_keys: [{key, actions, label}]` (built, since replaced by [accounts](central-control.md)) and `require_cosign: [run-script, netboot, vm,
  packages]`. The command carries two signatures over the same bytes. The agent checks both, so the server is still a
  relay. The console adds a "waiting for second signature" state.
- **Builds on:** `libs/fleet/src/CommandSigner.cpp`, `Command.cpp` (envelope), `AgentConfig.cpp`, `SendDesk.cpp`.
  It pairs with plan-live P9's Keychain storage.
- **Security:** strictly tighter. An agent that doesn't know the new envelope must refuse it, not ignore the second
  signature.

### 3. Security posture facts for compliance (M)
- **Value:** the most-asked compliance questions: is the disk encrypted, the firewall on, the OS current, a reboot pending.
- **Gap:** [rule-language.md](rule-language.md) has no posture facts at all, only agent, OS version, hardware load and
  product and package versions.
- **Facts:** `security.disk_encryption` (FileVault via `fdesetup status`, BitLocker, LUKS), `security.firewall`,
  `security.sip`/`gatekeeper` (macOS), `security.secure_boot`, `os.updates_pending`, `os.reboot_pending`, `os.last_boot`.
  Each is `on`, `off` or `unknown`; unknown is never a pass.
- **Builds on:** `libs/rule_lang/RuleSchema` (then regenerate the table with `updraftctl fleet rules reference`),
  `TelemetryCollector.cpp`, `base::SystemStats`, `ComplianceDesk`.
- **Privacy:** scalars only, but posture tells an attacker where to aim. Put it behind its own opt-in,
  `report.posture`, and document it.

### 4. VM snapshots: take and revert around a risky push (S-M)
- **Value:** test a push on a lab VM, and revert to a clean state in seconds instead of reinstalling over netboot.
- **Gap:** VM ops are only `create`, `start`, `stop`, `delete` (`libs/fleet/src/Vms.cpp:13`).
- **Builds on:** `Vms.cpp`, `VmRunner.cpp`, `VmHost.cpp`. Fusion has `vmrun snapshot`, `revertToSnapshot` and
  `deleteSnapshot`. UTM's support needs checking; QEMU qcow2 snapshots of a stopped VM are a fallback.
- **Security:** same boundary as VMs today: only VMs this agent created, and names checked by the parser. A snapshot
  uses disk, so count it against the owner's disk limit.

### 5. Staged rings with automatic halt in the console (M)
- **Value:** "5%, then 25% after 4 healthy hours, then everyone", with a stop when failures pass the guard rail.
  Today you push one command at a time and watch.
- **Gap:** "Rollouts are single commands to a target; there are no staged rings yet" ([fleet-console.md](fleet-console.md),
  Known limits). The 20% guard rail only warns.
- **Builds on:** `libs/model/src/Rollout.cpp` and `policy rollout` (durable rings stay in the signed policy),
  `StagedDesk`, `PushPlanner`. The console proposes the next ring and the publisher signs it; the server never
  advances a ring alone, because it holds no key.
- **Security:** unchanged. Each ring is an ordinary signed policy edit or command.

### 6. End-to-end encrypted script bodies and output (M)
- **Value:** the relay, its database and backups no longer hold scripts, output, logs or (later) screenshots in clear text.
- **Gap:** "commands are signed, not encrypted", and the server can read script bodies
  ([plan-live.md](plan-live.md)). The server stores output unencrypted ([SECURITY-AUDIT.md](SECURITY-AUDIT.md)).
- **Design:** seal output to the console's X25519 key (libsodium sealed boxes), named in the signed command. Script bodies
  are sealed to the target machines' keys, which needs plan-live P9's per-machine device key.
- **Builds on:** `libs/base/src/Crypto.cpp`, `ScriptRunner.cpp`, `InstallLogStream.cpp`, `OutputFeed`, `ResultText`.
- **Privacy:** a large improvement. The Scripts page then shows "sealed to another console" for commands signed elsewhere.

### 7. Server-side audit log and event export (S-M)
- **Value:** a durable record of who pushed, signed and changed rules, plus alerts into Slack, a SIEM or syslog without
  a console open.
- **Gap:** the Activity page is "What happened in this session" only (`libs/fleet_ui/src/ActivityDesk.cpp`).
- **Builds on:** plan-live P3's event ring (when it lands) as the source; `updraftfleetd` adds
  `--webhook URL` (HMAC-signed bodies) and `--syslog`. Each signed command already names its serial; add the key
  fingerprint.
- **Privacy:** export only what the server already holds, with no output bodies by default. The audit log is the relay's
  own record, so it can be wrong. Label it that way, as the Scripts page does.

### 8. Compliance remediation: "fix the failing machines" (M)
- **Value:** from a failing rule, one click prepares a signed script or package push to exactly the failing machines.
- **Gap:** compliance only reports (`ComplianceDesk`, `RuleEngine.cpp`). Pushing to a filtered set means building the
  target by hand.
- **Builds on:** a rule's optional `remediation` (a script file and interpreter, or a packages op) stored with the rules;
  `PushPlanner` targets the failing machine hashes; the publisher signs as usual. "Unknown" machines are never included.
- **Security:** the server can suggest a remediation but never sign one. The console shows "The server's copy" for
  remediation text it didn't author, exactly as the Scripts page does.

### 9. Collect a diagnostic bundle (M)
- **Value:** "send me the logs" without writing a script that cats files into the 1 MiB output.
- **Gap:** `fetch` only downloads to agents; install logs are the only files that come back.
- **Design:** a signed `collect` command naming entries from the owner's list, `collect.paths` (globs), with a size cap.
  The agent tars and compresses them (`libs/package/src/Tar.cpp`, `Zstd.cpp`). Shares the binary upload path with A.
- **Privacy:** heavy. Off by default, owner-listed paths only, no path from the command, sealed to the console (idea 6),
  aged out (idea 1).

### 10. OS updates and reboots with deferral (M-L)
- **Value:** patch the OS itself, which is what most fleets need, inside the maintenance windows Updraft already has.
- **Gap:** `packages` installs named packages; there is no "apply OS updates" and no reboot action. UDS already has a
  `RebootRequired` flag (`libs/uds_lang/src/OpTable.cpp`).
- **Builds on:** `libs/os_packages` (apt/dnf `upgrade`), `softwareupdate` on macOS, the Windows Update Agent API;
  `Schedule.cpp` for windows; the tray app for "Restart now / in 1 hour / tonight" through `notify::Notifier`.
  New owner gates: `os_updates.enabled` and `reboot.enabled`, with a maximum deferral.
- **Security:** a leaked key can then restart machines, so keep reboots inside owner windows. A deadline comes from the
  owner's config, never from the command.

### 11. Known-vulnerable versions as a compliance rule (M)
- **Value:** "machines running a vulnerable OpenSSL" without writing version rules by hand.
- **Builds on:** `package.<name>.version` and `product.<name>.installed` facts already exist. The console imports an
  OSV-format feed offline and compiles it into ordinary rules (`RuleLanguage.cpp`), so the agent learns nothing new.
- **Privacy:** none on the agent side; matching happens in the console. Distro backports make version matching
  approximate, so report "may be affected" rather than a verdict.

### 12. More hypervisors: libvirt/QEMU on Linux, Hyper-V (M each)
- **Value:** lab hosts that aren't Macs.
- **Gap:** `kHypervisors = {"fusion", "utm"}` (`libs/fleet/src/Vms.cpp:15`). [vms.md](vms.md) lists Linux hosts as not verified.
- **Builds on:** `VmRunner`'s argument-list design (`virsh`, `virt-install`; PowerShell `New-VM` on Windows with every
  value as an argument). The boot-disk path (`BootDisk.cpp`) carries over.
- **Security:** the same "only VMs this agent created" rule. libvirt's system socket is root, so prefer the user session
  (`qemu:///session`), as for Fusion.

### Smaller gaps noticed (not ranked)
- **Windows updates held back, released and forced:** done ([packages.md](packages.md#holding-windows-updates-back-and-forcing-them)).
- **Open:** snapshots on UTM, Hyper-V, VirtualBox and Proxmox, pictures on UTM, Hyper-V and Proxmox, an iPXE boot disk on Proxmox, Parallels Desktop as a VM host, a burst of pictures.
- **Policy expiry (O7):** done (`updraftctl policy expire`, `min_policy_serial`).
- **Authenticode for vendor installers on Windows:** done ([external-installers.md](external-installers.md)).
- **Tray Change/Repair menu:** done.
- **OS updates on macOS and Windows** (rest of 10): done ([packages.md](packages.md)), except macOS versions, which need somebody at the Mac.
- **Compliance fixes that are an operation on packages:** done ([fleet-console.md](fleet-console.md)).

---

## Sources
- VMware `vmrun captureScreen` needs a guest login: [VMware community](https://communities.vmware.com/t5/VIX-API-Discussions/VixVM-CaptureScreenImage-Login-Required/td-p/2534387),
  [Fusion vmrun authentication flags](https://docs.vmware.com/en/VMware-Fusion/13/com.vmware.fusion.using.doc/GUID-24F54E24-EFB0-4E94-8A07-2AD791F0E497.html)
- Screen Sharing can't be enabled by `kickstart` from macOS 12.1: [Apple, Enable remote management](https://support.apple.com/guide/remote-desktop/apd8b1c65bd/mac),
  [Apple, kickstart](https://support.apple.com/101439)
- Sequoia's recurring screen-recording prompts and MDM limits: [9to5Mac](https://9to5mac.com/2024/08/14/macos-sequoia-screen-recording-prompt-monthly/),
  [TidBITS](https://tidbits.com/2024/08/19/apple-reduces-excessive-sequoia-permission-requests-shifts-to-monthly),
  [Jamf community (forum source for the suppression key)](https://community.jamf.com/general-discussions-2/beyondtrust-remote-support-sequoia-remote-desktop-35321)
- Windows: [Desktop Duplication API](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/desktop-duplication-api),
  [Windows Desktop Sharing: viewers don't see UAC prompts by design](https://msdn.microsoft.com/en-us/library/aa373260(v=vs.85)),
  [Sessions, desktops and window stations](https://techcommunity.microsoft.com/blog/askperf/sessions-desktops-and-windows-stations/372473)
- Linux: [xdg-desktop-portal ScreenCast](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.impl.portal.ScreenCast.html),
  [RemoteDesktop portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.RemoteDesktop.html)
- Licences: [LibVNCServer (GPL-2.0-or-later)](https://github.com/LibVNC/libvncserver),
  [Apache Guacamole (Apache-2.0)](https://guacamole.apache.org/), [noVNC README (MPL-2.0)](https://raw.githubusercontent.com/novnc/noVNC/HEAD/README.md),
  [MeshCentral (Apache-2.0)](https://github.com/Ylianst/MeshCentral), FreeRDP (Apache-2.0) and RustDesk (AGPL-3.0) per
  [Comparison of remote desktop software](https://www.wikipedia.org/wiki/Comparison_of_remote_desktop_software)
