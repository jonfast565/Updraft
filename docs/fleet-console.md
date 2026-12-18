# Fleet console

`updraft-fleet` is the desktop console for a fleet of Updraft agents (`updraftd`). It talks to `updraft-fleet-server`'s
admin API and shows what the fleet looks like, whether it is compliant, and lets you push software to it.

![Overview](screenshots/fleet-1-overview-light.png)

## Running it

```
updraft-fleet-server --port 8444 --data fleet.sqlite --report-token AGENTS --admin-token ADMIN
updraft-fleet --server https://fleet.example.com --token ADMIN      # or fill in Settings; it is remembered
```

Plain `http` is accepted only for `localhost`. The server address and admin token are kept in the app's settings
(not yet in the Keychain). Agents must opt in to what they share (`report.telemetry`, `report.identify`,
`report.commands`; all off by default), see the README's "Fleet reports".

## Sections (⌘1 to ⌘7)

| Section | What it is for |
|---|---|
| Overview | Online / needs attention / compliant / pending commands, how each product's versions are spread, who needs a person |
| Machines | Searchable (⌘F) and filterable table; select one for its compliance findings and evidence |
| Software | Per product: version spread and how many machines are behind; **Push update…** |
| Rollouts | Every command sent, with applied / refused / failed counts; flags a high failure rate; **Roll back…** |
| Compliance | Rules with pass / fail / can't-tell counts, the failing machines with evidence, rule editor |
| Activity | What happened in this session (connections, pushes, rule changes) |
| Settings | Server address and token |

![Machines](screenshots/fleet-2-machines-light.png) ![Software](screenshots/fleet-5-software.png)
![Rollouts](screenshots/fleet-6-rollouts.png) ![Compliance](screenshots/fleet-8-compliance.png)

## Pushing software

The **Push** wizard asks what (install a version, roll back, check now, pause, resume), who (everyone, host groups or
chosen machines, with a live count of who would receive it and who is skipped and why), then asks for your signing key.

![Review and sign](screenshots/fleet-4-push-review.png)

The command is **signed on your machine** with the publisher's Ed25519 key (a file with the base64 secret key, or
`UPDRAFT_SIGNING_KEY` for the CLI). The server only relays it and cannot forge one; agents verify the signature with their
configured public key, then expiry, a strictly increasing serial and the target, and run it through the normal engine, so
health checks, automatic rollback and the recall list still apply. A fast push does not outlive the signed policy: the next
check returns a machine to the policy's target, so make a change durable with `updraftctl policy promote/rollout`.

Delivery takes up to one `check_interval_minutes`. Machines that are offline get the command only if they are back before
it expires (1 hour, 24 hours or 7 days, your choice).

**Guard rail.** The Rollouts page flags a command when failures reach 20% of the machines that answered (at least three
answers). Refusals (window, hold, signature) are counted separately because they are not the update failing. The flag is a
warning: it does not stop a command already sent, so use **Roll back…** (a new signed command) to undo.

## Compliance

A rule is `<fact> <operator> <value>`, optionally for one host group. Agents report facts, never verdicts; a fact a machine
did not report is **Unknown**, never a pass. The editor validates with the same parser the server uses. **Copy as JSON**
exports the rules; `PUT /admin/rules` imports them.

## Scripting

```
updraftctl fleet machines   --server URL --token ADMIN [--json]
updraftctl fleet compliance --server URL --token ADMIN [--json] [--fail-on-noncompliant]
updraftctl fleet push --server URL --token ADMIN --key KEY --action install --product P --version V --group lab [--dry-run]
```

## Accessibility and look

* Light and dark follow the system palette; the style sheet is rebuilt when it changes.
* Status is never colour alone: pills carry a dot and a word, the Activity log writes "Done" or "Problem".
* Every control has an accessible name; a test fails if one doesn't. Tone colours are tested for 3:1 contrast against the
  window in both modes.
* Keyboard: ⌘1…⌘7 sections, ⌘F search, ⌘R refresh. The sidebar is a normal list, so arrow keys work.
* Screenshots: `UPDRAFT_SCREENSHOTS=dir ctest -R tst_fleet_ui` saves every view to `dir`.

## Known limits

* Rollouts are single commands to a target; there are no staged rings yet. Staged exposure still comes from the signed
  policy (`updraftctl policy rollout`).
* The admin token is stored in the app settings, not the Keychain; the signing key is read from a file each time.
* Charts are painted with Qt Widgets; no QML components are used.
* Verified on macOS only; other platforms follow the repository's "not verified" convention.
