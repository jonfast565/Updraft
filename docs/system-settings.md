# The operating system's settings

Say once how machines should be: firewall on, screen locked, a service running, a file with this text. The agent sets it, looks every half hour, puts back what somebody changed, and reports what it can't do.
They are ordinary [settings](central-control.md#settings) below `system`: for all machines, a category, a group or one machine, put together and signed for each one, on trial first, and a machine's owner can lock them.

**Update all agents first.** An agent from before this version refuses a whole settings file that has a name it doesn't know.

| Setting | Approved by | |
|---|---|---|
| `system.apply` | person | `off` (the default), `watch`: only say what differs, `keep`: set it and put it back |
| `system.firewall` | server | `on` or `leave` |
| `system.screen_lock` | server | after 1 to 60 minutes, or `leave` |
| `system.updates` | server | `automatic` or `leave` |
| `system.give_back` | person | which of those three get the value from before |
| `system.services` | person | a service that runs and starts with the system, or is stopped and stays so |
| `system.files` | person | a file with this text, who may read it, and a service to restart afterwards |
| `system.registry` | person | a value below `HKEY_LOCAL_MACHINE` |
| `system.preferences` | person | a value of a file in `/Library/Preferences` |

The last four are lists of entries with names, and layers merge **entry by entry**: a group can change or switch off the one entry `motd` and keep the others. A lock covers a whole list.

```sh
updraftctl fleet settings set system.firewall=on system.screen_lock=10
updraftctl fleet settings set --group web system.apply=keep
```
In the console: **Machines, Settings**, section *Operating system*. Before saving it says how many machines that reaches, afterwards on how many it is in place, with the others by name.

## What it does
- **The value from before is written down first,** then the new one is set, then it is read again. Only what was read back counts as in place.
- **Taking a service, file, registry value or preference away** brings the value from before back, if the machine still has ours. What somebody else made of it stays.
- **The server alone never makes a machine looser.** Taking `firewall`, `screen_lock` or `updates` away, `leave`, or more minutes only end the keeping. `system.give_back`, or somebody at the machine, brings the earlier value back. A machine that is stricter already stays as it is.
- **`system.apply` off, a lock, or removing the agent** changes nothing back. It just isn't kept any more.
- **Changed by something else three times in a day:** the agent stops putting it back, says so, and tries again a day later.
- **New settings are on trial.** Only an answer of the server to a report sent *after* they were applied proves them. Without one, after three starts or half an hour, the settings and the values from before come back.
- **The firewall goes on only when that cuts nothing off.** The agent lists who listens for SSH, remote desktops and Updraft's own services. If one of them has no rule that lets it in, the firewall stays as it is and the reason names the program.
- **A file's service that doesn't come up** with the new text gets the old file back.

## How it stands
| State | |
|---|---|
| In place | it was read back |
| Differs | it isn't so, and `watch` changes nothing |
| Could not be set | with the reason; tried again after six hours |
| Changed back | by something else, too often |
| Managed elsewhere | a domain, a profile or device management sets it |
| Not possible | this system has nothing like it |
| After a restart | it is set and counts then |
| Unknown | it couldn't be read. Never taken for "in place" |

Shown on the machine's page, in the console's settings, in the agent's window, by `updraftctl fleet settings MACHINE` and the MCP tool `list_system_settings`. The machine's history has what was put back, given back and undone.
[Rules](rule-language.md) can ask for it, so alerts work too:

```
rule firewall-kept "Firewall is kept": setting.firewall.state == "in-place"
rule all-kept "Everything is as set": kept.differing == 0
```
`kept.differing` counts those that are not as they should be. A file's entry `motd` is `setting.file.motd.state`.

**What a machine reports:** names, states and reasons, while `system.apply` isn't `off`. Never a value, a path or what is in a file. It needs no switch of its own, because a person approved `system.apply`.

## Limits
- At most 64 entries in a list, 16 KiB in a file, 48 KiB in all files together. A file that would be replaced may have 1 MiB.
- **Not for secrets.** The fleet server and its database have the text.
- Refused whoever approved it: Updraft's own files, services, preferences and registry keys, a path over a link, registry keys outside `SOFTWARE` and `SYSTEM\CurrentControlSet`, and what a ready-made setting already sets.
- An agent that runs as a user can set none of it, and says so.
- **On Linux the screen lock knows only what the system says to everybody.** A longer time than that is never set, but somebody who chose a shorter one for themselves gets the fleet's.
- **`give_back` left in place** lets the server bring back a firewall that was off, by no longer asking for it. Take it away once it has done its work.
- **A Mac preference's value** can be seen for a moment by whoever is signed in there, in the list of running programs.
- When the agent's record of the values from before is damaged, it changes nothing of the operating system and says "Not known", until somebody deletes `system.json` in its state folder. Those values are gone then.
- In a folder that others can change, the clients for old systems keep no file. The top of a disk is the exception: on Windows 2000 everybody may change it.
- **macOS 27 always looks for updates** and takes `AutomaticCheckEnabled` out of `com.apple.SoftwareUpdate` again. The other values decide what it installs by itself: tried on macOS 27.3, where its own update framework says what the agent wrote.
- **A Mac's service that is to be stopped** is taken out of `launchd`, which would start one with `KeepAlive` again. Starting it loads its file from `/Library/LaunchDaemons`.
- **Windows** 11 Pro was tried: firewall, screen lock, a file, a registry value and a service were set, put back after somebody changed them, and given back. Windows Home may not follow the update policy.
- The agent looks every 30 minutes, and when it starts.
- It doesn't delete files or values, and has nothing for single users, Wi-Fi, certificates, printers or disk encryption.

## Systems
| | Windows | macOS | Linux |
|---|---|---|---|
| Firewall | Windows' own, all three profiles | the application firewall | `ufw` or `firewalld`, whichever is there |
| Screen lock | the machine's inactivity limit, after a restart | not possible: it takes the user's password or device management | GNOME and KDE |
| Updates | Windows Update's policy | `com.apple.SoftwareUpdate` | `unattended-upgrades` or `dnf-automatic`; a missing one is named |
| Services | yes | launchd | systemd |
| Files | yes | yes | yes |
| Others | registry | preferences | |

Haiku: files. [Old systems](old-systems.md#the-operating-systems-settings): files on Windows 95 to 8.1 and old Mac OS X, the registry on Windows, services on NT.
