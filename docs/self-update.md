# Updating the agent

An agent keeps itself up to date like any other software, once a person has granted the package `updraft`.

```
cmake --build build/release --target updraft_agent_package                          # updraft-<version>-<platform>.upkg (Linux, macOS)
updraftctl release create updraft-1.3.0-linux-x64.upkg --to dir:/path/to/updates     # approve it like every release
updraftctl catalog --server URL grant updraft --name "Updraft"                       # once
```

Then put a version of `updraft` in the policy, on the console's Software page or with `updraftctl policy promote`. Channels, staged rollouts, recalls and maintenance windows work as for other products.
On Windows the package is the one that `UpdraftSetup.exe` is made of.

## On a machine

- The agent checks the package, starts its helper `updraft-swap` and stops. The helper replaces the files and starts the new agent. When that one isn't up within 3 minutes, the helper puts the old one back. How this works: README, "Self-update".
- Nothing has to be added to `agent.json`. `"self_update": {"enabled": false}` switches it off for one machine; the fleet can set it too, and `locks` keeps it as it is.
- The console lists it with the machine's software. People at the machine don't see it in **Get software** and can't remove it.
- It installs to the folder the agent runs from, so the settings, the service and the state stay as they are.

## When it doesn't

| | |
|---|---|
| The agent came with an `.msi` | a newer `.msi` updates it. Windows Installer would undo anything else |
| The program isn't in a folder named `bin` | nothing: such an agent wasn't installed by a package |
| `agent.json` has a product with `"self": true`, or one called `updraft` | that one counts |
| Old systems | they replace themselves with a `self` product: [old-systems.md](old-systems.md) |

**Not tried yet:** a real service restarted by the helper after such an update, and any of it on Windows and Linux. The tests replace an agent's files on macOS with a stand-in for the service.
