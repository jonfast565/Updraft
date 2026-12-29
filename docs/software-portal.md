# The software catalogue

What a fleet offers its machines. People at a machine choose from it; what somebody chose, or was sent, is kept up to date from then on. Nothing in it installs by itself: somebody chooses it there, or an admin [assigns](#assigning) it.

Three approved files work together, all in the update folder:

| File | Says | Approved by |
|---|---|---|
| `channels.json` | which **version** each machine gets: rollouts, pins, recalls | the fleet server, or a person (`policy`) |
| `catalog.json` | what is **offered**: names, texts, categories, to whom | the fleet server, or a person (`software`) |
| the **grants** inside it | what may be installed **at all** | always a person (`grant`), once for each package |

So texts and categories can be changed by anybody who may do so on the server, and a stolen server can't let anything new in. A package's id is the product's name in `channels.json` and in commands.

## Grants

A grant is one of:

- **a release**: the product with this name. Machines of a fleet server get it from there; the grant may name a GitHub repository that [the server fetches it from](#releases-from-github). Only Updraft packages, unless it also allows **the vendor's installer** and names the servers its download may come from and the licences that are accepted;
- **a system package**: its name for each package manager (`apt`, `dnf`, `yum`, `zypper`, `brew`, `winget`, `pkgman`);
- **withdrawn**.

Each has a number that rises. A machine remembers the highest one it saw of each package, so an older grant doesn't come back.
A grant outlives the certificate that approved it: when that one is renewed, the grants in the catalogue are listed under `kept` in the trust file.

There are no lists on the machines any more. Vendors' installers and system packages, also those of products a machine's settings name, need a grant. One setting makes an exception for vendors' installers of a machine's own products: [without a grant](external-installers.md#without-a-grant), off from the start.
An owner has these switches: `external_installers.enabled`, `os_packages.enabled`, `os_packages.remove` and `portal.enabled` are **on** unless the settings say otherwise, and `locks` keeps them as that machine's own file says.

## Making it

In the console: [the Software page](fleet-console.md#the-software-page). On the command line:

```
updraftctl catalog --server URL grant fix --name "Fix" --summary "Mends things" --category utilities      # an Updraft package
updraftctl catalog --server URL grant qt --vendor-installer --vendor-host download.qt.io --license LGPL-3.0
updraftctl catalog --server URL grant firefox --system apt=firefox-esr --system winget=Mozilla.Firefox
updraftctl catalog --server URL set fix --approval on --audience lab
updraftctl catalog --server URL withdraw qt
updraftctl catalog --server URL show
```

`--folder` or `--repo` instead of `--server` publishes there, approved with your own key throughout.

- The packages `updraft`, `updraft-window`, `updraft-fleet` and `updraft-fleet-server` are [Updraft itself](self-update.md): granting one keeps it up to date on every machine that has it.
- A new catalogue starts with the categories productivity, communication, browsers, development, design, security, utilities and drivers.
- `--audience`: only for machines with one of these host groups, or values of [categories](fleet-console.md#the-software-page) such as `role.kiosk`. `--platforms`: only for these systems.
- `--listed off`: nobody sees it, but it can be sent. `--approval on`: people ask for it. `--removable off`: people can't remove it; an approved `uninstall` can.
- **Withdrawn**, or gone from the catalogue: what is installed stays, gets no updates, and can still be removed.

### Pictures

`updraftctl catalog set fix --picture FILE` takes a PNG, `.icns` or `.ico`, or the picture of a Mac application (on a Mac) or a Windows program. It makes two files from it and puts them beside the catalogue,
which names their SHA-256; that is why they need no approval of their own.

| File | For | Is |
|---|---|---|
| `icons/<icon>.png` | current systems | a square PNG, 16 to 512 pixels, at most 256 KiB |
| `icons/<icon_plain>.raw` | old systems, which read no PNG | 5120 bytes: 32×32 pixels, then 16×16, each red, green, blue, opacity; no header |

A machine checks size and hash before it draws one, and shows a plain icon otherwise.

## Where releases come from

Machines of a fleet server get every package from its library, the update folder. A package's releases get in there in one of two ways, chosen in the console under *Offer…*, *May run*, or with `--github`:

- **Uploaded:** somebody [sends each one](#sending-releases-to-the-fleet-server).
- **GitHub releases:** the server [fetches them](#releases-from-github).

Without a fleet server, machines read the releases themselves: from the folder, or from the repository the grant names.

## Releases from GitHub

```
updraftctl catalog --server URL grant fix --github acme/fix
updraftctl fleet releases --check
```

- **When:** every 15 minutes, soon after the catalogue changed, and on **Check now**. The server needs `--updates DIR --root root.pem`; `--updates-upload` is for uploads only.
- **Which:** the first time the newest release, then every newer one. Pre-releases count, drafts don't.
- **Only approved ones.** A release needs its manifest and signature (`updraftctl release create`), from an account with the right `release`, for this very package. Of any other, only those two files are read, and the console says why it can't be used.
- **Nothing is rolled out by itself.** A release lands in the library, and a person rolls it out as always.
- **Removed is removed:** a release that somebody took out of the library is not fetched again.
- **A token** is needed for private repositories only: *Settings*, *Server*, or `updraftctl fleet github-token`, for admins. It only has to read the repositories. Without one GitHub allows few requests in an hour.
- **A company's own GitHub:** `--github-api https://github.example.com/api/v3`, or `github_api` in the server's file.

## Sending releases to the fleet server

Start it with `--updates DIR --root root.pem --updates-upload`. Then, from any computer:

```
updraftctl release create --to server:https://fleet.example.com dist/fix-1.4.2-*.upkg
```

- **Who may:** operators and admins. It only gets in when it is approved by an account with the right `release`; the server checks that before it takes a byte. Pictures, and removing a release, need a person's admin account.
- **Stopped half way?** Run it again: it goes on where it was, also after a restart of the server. Nothing is handed out before everything is there and has the approved SHA-256. What nobody goes on with is removed after a week.
- **Published versions don't change.** A version can get more systems, from the same approver; anything else needs a new version.
- **Room:** at most 100 GiB (`--updates-limit GiB`), and 2 GiB of the disk stay free.
- **Removing:** `DELETE /admin/releases/<product>/<tag>`, once `channels.json` no longer names that version. `GET /admin/releases` lists them all, with who approved each.

The folder is handed out **without a sign-in**: don't put secrets in packages, notes or descriptions.

## On a machine

Anyone there may install, remove and ask without an administrator's password, as only granted software can be chosen. The machine-wide agent offers that on a socket of its own, which can do nothing else.

- **In the window** it is "Get software": icons or a list (remembered), search, the category beside it, and under **Filters** state, publisher and tag. All of them go together with the search. The page is always there, as in the old clients, and says why when it has nothing to show.
- **How a package stands** is a mark on its icon: a tick is installed, a lock needs approval, and nothing on it can be installed. Everything else is said in words below the name, and the list has words for all but what can be installed. The old clients do the same (`SoftwareOffer::Mark`).
- **A collection** shows what is in it and installs all of it with one button, which says how many first.
- **The description** may use a little Markdown (headings, lists, bold, links); it is never read as HTML. A click on the website opens the browser.
- The window works for an ordinary user who can only reach the agent's portal socket. Then it shows the software and nothing else.
- **Installing** obeys the publisher's date, recalls and pause, but doesn't wait for the maintenance window. A first install that fails leaves only the offer.
- **Removing** an Updraft package runs its uninstall. A vendor's program is removed as its manifest says, an application from an image by moving it away, a system package by the package manager. Whatever has no such way is removed by hand, and that is said first.
- What a machine's **settings** name is managed there and can't be removed here: the next check would bring it back.
- An interrupted removal is not reported as done.
- An approved `install` of a package nobody chose there chooses it, also when it needs approval. An approved `uninstall` (right `command:uninstall`, one person) removes it.

## Assigning

An admin puts software on machines without anybody there asking for it: single packages or a collection, for all machines or for host groups, values of categories, tags, smart groups and single machines, minus exceptions.

| | For | Afterwards |
|---|---|---|
| **Once** | the machines that match at that moment | whoever is there may remove it, and it stays removed |
| **Standing** | also machines that match later | the same |
| **Standing and required** | also machines that match later | nobody there can remove it; when it goes missing, it comes back |

It travels as the part `software` of each machine's approved [settings](central-control.md#settings), not as a command: `{"assigned": {"fix": {"number": 7, "required": true}}, "declined": ["figma"]}`.
The server approves it for a signed-in admin, and for machines that match later with no console open. It can only name what a person [granted](#grants).

- **Whether a machine matches can be unknown**, for example when a smart group asks for something it doesn't report. Then nothing is installed or removed.
- **Many at once.** When more than 3 machines, or a fifth of the fleet if that is more, newly match within a day, the server stops and somebody has to confirm. Making one names how many it reaches; if it would be more by then, it is refused.
- **Tags and smart groups that a standing assignment goes by** can only be changed by an admin, because they decide what is installed.
- **On the machine** it waits for the maintenance window, a pause, the publisher's date and recalls, like an update. It needs no approval and nobody has to be shown it. An installer that asks questions waits for somebody.
- **Three tries**, 30 minutes apart, then a person decides: **Try again** gives it a new number.
- **Ending** one leaves what is installed. An owner can say no with `"locks": ["assigned"]`.

**Requests** of people are approved or denied in the same place. Approved is assigned once, to that machine. Denied is told to whoever asked, for 30 days, and they can ask again.

```
updraftctl fleet assign add notes atlas --group lab --except-tag loaner
updraftctl fleet assign add --collection new-here --tag role.kiosk --standing --required
updraftctl fleet assign                      # and: assign show|confirm|retry|end NUMBER
updraftctl fleet requests                    # and: requests approve|deny NUMBER
```

On the server: `GET|POST /admin/assignments`, `POST …/preview`, `GET|DELETE …/<id>`, `POST …/<id>/confirm` and `/retry`, `POST /admin/software-requests/<id>`.

## What is reported

| Setting | Sends | |
|---|---|---|
| `report.state` | as before: products, versions, how installs and removals ended | on |
| `report.software` | the catalogue's number, which packages were chosen and whether by a person there or by the fleet; of what is assigned, what is missing and why | off |
| `report.requests` | a request: machine, package and the note somebody wrote (300 characters) | off |

No user name is sent. A note is what a person typed, so it can hold one. One request for a package a day; `GET /admin/software-requests` lists them. Without `report.requests` nobody can ask from there.

## Old systems

The [clients for old systems](old-systems.md#software-from-the-catalogue) use the same catalogue. They install releases, not system packages.
