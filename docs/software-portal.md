# The software catalogue

What a fleet offers its machines. People at a machine choose from it; what somebody chose, or was sent, is kept up to date from then on. Nothing in it installs by itself.

Three signed files play together, all in the update folder:

| File | Says | Signed by |
|---|---|---|
| `channels.json` | which **version** each machine gets: rollouts, pins, recalls | the fleet server, or a person (`policy`) |
| `catalog.json` | what is **offered**: names, texts, categories, to whom | the fleet server, or a person (`software`) |
| the **grants** inside it | what may be installed **at all** | always a person (`grant`), once for each package |

So texts and categories can be changed by anybody who may do so on the server, and a stolen server can't let anything new in. A package's id is the product's name in `channels.json` and in commands.

## Grants

A grant is one of:

- **a release**: the product with this name, from the update folder or from one GitHub repository. Only Updraft packages, unless it also allows **the vendor's installer** and names the servers its download may come from and the licences that are accepted;
- **a system package**: its name for each package manager (`apt`, `dnf`, `yum`, `zypper`, `brew`, `winget`);
- **withdrawn**.

Each has a number that rises. A machine remembers the highest one it saw of each package, so an older grant doesn't come back.
A grant outlives the certificate that signed it: when that one is renewed, the grants in the catalogue are listed under `kept` in the trust file.

There are no lists on the machines any more. Vendors' installers and system packages, also those of products a machine's settings name, need a grant.
What an owner has is the switch: `external_installers.enabled`, `os_packages.enabled`, `os_packages.remove` and `portal.enabled` are **on** unless the settings say otherwise, and `locks` keeps them as that machine's own file says.

## Making it

```
updraftctl catalog --server URL grant fix --name "Fix" --summary "Mends things" --category tools      # an Updraft package
updraftctl catalog --server URL grant qt --vendor-installer --vendor-host download.qt.io --license LGPL-3.0
updraftctl catalog --server URL grant firefox --system apt=firefox-esr --system winget=Mozilla.Firefox
updraftctl catalog --server URL set fix --approval on --audience lab
updraftctl catalog --server URL withdraw qt
updraftctl catalog --server URL show
```

`--folder` or `--repo` instead of `--server` publishes there, signed with your own key throughout.

- `--audience`: only for machines with one of these host groups. `--platforms`: only for these systems.
- `--listed off`: nobody sees it, but it can be sent. `--approval on`: people ask for it. `--removable off`: people can't remove it; a signed `uninstall` can.
- **Withdrawn**, or gone from the catalogue: what is installed stays, gets no updates, and can still be removed.

## On a machine

Whoever sits there may install, remove and ask; no administrator's password, because only granted software can be chosen. The machine-wide agent offers that on a socket of its own, which can do nothing else.

- **Installing** obeys the publisher's date, recalls and pause, but doesn't wait for the maintenance window. A first install that fails leaves only the offer.
- **Removing** an Updraft package runs its uninstall. A vendor's program is removed as its manifest says, an application from an image by moving it away, a system package by the package manager. Whatever has no such way is removed by hand, and that is said first.
- What a machine's **settings** name is managed there and can't be removed here: the next check would bring it back.
- A removal that was interrupted is never called done.
- A signed `install` of a package nobody chose there chooses it, also when it needs approval. A signed `uninstall` (right `command:uninstall`, one person) removes it.

## What is reported

| Setting | Sends | |
|---|---|---|
| `report.state` | as before: products, versions, how installs and removals ended | on |
| `report.software` | the catalogue's number, which packages were chosen and whether by a person there or by the fleet | off |
| `report.requests` | a request: machine, package and the note somebody wrote (300 characters) | off |

No user name is sent. A note is what a person typed, so it can hold one. One request for a package a day; `GET /admin/software-requests` lists them. Without `report.requests` nobody can ask from there.

## Old systems

The [clients for old systems](old-systems.md#software-from-the-catalogue) use the same catalogue. They install releases, not system packages.
