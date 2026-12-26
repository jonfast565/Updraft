# Versions with known vulnerabilities

`updraftctl` turns downloaded [OSV](https://osv.dev) records into compliance rules. A machine with an affected version then shows as
non-compliant, like with any other rule. Nothing is looked up online: you download the records, and no package list leaves
your network.

## Steps
1. Download and unpack the records of one ecosystem:
   `https://storage.googleapis.com/osv-vulnerabilities/Debian/all.zip`
2. Make the rules, and look at them:
   ```
   updraftctl fleet rules from-osv osv-debian --ecosystem Debian:13 --package openssl=libssl3t64 --package curl > vuln.rules
   ```
3. Send them:
   ```
   updraftctl fleet rules put vuln.rules --server URL --token-file FILE
   ```

Repeat with new records from time to time: the rules cover only what the files say. A rule keeps its id, so `put` replaces it. Other
rules on the server, and fix scripts, stay as they are. Update the fleet server first; an older one refuses these rules.

## Packages
- **The agent must report the package.** It reports those the catalogue has a [grant](software-portal.md#grants) for, unless `os_packages` is off there. Otherwise the
  result is *Unknown*.
- **Debian and Ubuntu records name the source package,** and the agent reports the installed one. Write both, `openssl=libssl3t64`.
  A name no record uses is an error, as it would look like a clean result.
- **One rule covers one release.** Machines with another release pass it, so make rules for each release you run.
- Versions are compared as dpkg or rpm does, whichever the machine uses. Homebrew and winget have no such order: *Unknown*.

| Ecosystem | Example |
|---|---|
| Debian | `Debian:13` |
| Ubuntu | `Ubuntu:24.04:LTS` |
| AlmaLinux, Rocky Linux | `AlmaLinux:9`, `Rocky Linux:9` |
| openSUSE, SUSE | `openSUSE:Leap 15.6` |

Ubuntu Pro and Red Hat records are not supported.

## Your own products
`--ecosystem npm --product @acme/app=acme-app` makes a rule for a product the agents manage, with semantic versions. Machines without the
product are *Unknown*; use `--group` to leave them out.

## What a pass means
The installed version has none of the vulnerabilities *that have a fix* in the records you used. The command says on the error output, and
in a comment above each rule, what it left out:
- **Vulnerabilities without a fix.** With `--unfixed` they fail too, and stay failed until there is a fix or the package is removed.
- **Records whose versions cannot be compared,** such as those that name only commits.

A record of the wrong shape stops the command with the file's name.
