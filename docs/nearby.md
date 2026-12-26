# Packages from a machine nearby

One machine at a site downloads a package and the others take it from there, so a site's internet line carries it once.
Both halves are off until a machine's owner turns them on.

On the machine that shares:
```json
"nearby": {"serve": {"enabled": true, "bind": "10.0.0.5", "port": 8071}}
```
On the others, up to 8 machines, asked in this order:
```json
"nearby": {"from": ["http://10.0.0.5:8071"]}
```

- `bind` is one address of that machine. "Every address" is refused, so it never answers on a network you did not name. While the
  address is missing (Wi-Fi off), the agent tries again every minute.
- Machines are named, not discovered: discovery would put addresses on the fleet server or answer strangers. One config per site is enough.

## What happens
An agent that needs a package looks in its own cache, then asks the machines nearby, then uses a delta or the full download as before.
The approved manifest's size and SHA-256 decide, so a machine nearby can waste time but never change a package. It gets one attempt: five
seconds of silence, or less than about 32 KB/s, and the next one is asked. Its answer goes into a file of its own that the real download never continues.

The request says which fleet asks: it carries this machine's certificate and is signed with its key, for that package and the next ten minutes. The sharing
machine answers only when a fleet server of its own trust file issued that certificate. The request uses no proxy and follows no redirect. `max_bytes_per_sec` does not apply to it: that limit is for the internet line.
The machine that shares sends up to 8 packages at once and tells others to go elsewhere.

`updraftctl agent history` shows `package downloaded from http://…`, or why no machine nearby had it.

## Limits
- Both machines need a certificate, so they have joined a fleet server that approves ([central-control.md](central-control.md)). One without a certificate asks nobody nearby and downloads as before.
- It is plain HTTP. Strangers can't ask for a package, but somebody who listens on that network can read one that goes by, and see which machine asks for what.
  If your packages are secret, share only on a network you trust.
- A machine that was shut out can still fetch packages here until its certificate ends: the sharing machine is not told.
- A machine shares only packages in its own cache: products and platforms it runs itself, as many as `keep_packages` keeps.
- Vendor installers are never shared.
- The sharing machine must have the package first. Put it in an earlier rollout group, or the others download it themselves.
- On a Mac, an agent running for one user may need the "local network" permission.
