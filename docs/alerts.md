# Alerts

The fleet server can tell people when something is wrong, without an open console. Off until an admin switches it on: *Settings*, *Alerts* in the console.

![Settings](screenshots/settings-alerts-light.png) ![Overview](screenshots/overview-alerts-light.png)

## What raises one

| What | When |
|---|---|
| **Machines nobody hears from** | A machine with a [live line](live.md) (`report.live`): after the minutes you choose, at least 5. One without: after three of its check intervals, or your minutes when that is longer; one that doesn't say how often it asks: after three days. The form says how long that is on your fleet. *Only with the tag* leaves out laptops, for example |
| **Rules that fail** | The compliance rules you tick, each after it failed for so many minutes. There is no second language for limits: "less than 10 % free" is a rule. For [build pools](build-pool.md#alerts) two are ready |
| **Trust and certificates** | On from the start. The fleet server's own certificate, three weeks before it ends. A machine that [refuses the trust file](central-control.md#which-machines-know-it), at once; one that still reports an older one a day after the new one was published. A key that was revoked still counts there |
| **People at the machines** | What you tick: a new [request for help](self-service.md#asking-for-help), administrator rights that were given for a time, and rights that could not be taken back |

- **Unknown** neither raises an alert nor ends one.
- It ends when the machine is back or passes the rule, and that is told, too. It ends **without a message** when a person decided it: an exception, the rule deleted or no longer ticked, the machine forgotten.
- A server that was off gives every machine its whole time again, and raises nothing for the time it did not listen itself.
- At most 5,000 alerts are open at a time. Those that ended are deleted after 30 days.

## Who is told

- **By mail**, through the mail server you enter, for up to 20 addresses. STARTTLS or TLS with a certificate the server trusts; without encryption only to a mail server on the fleet server's own computer. A server that offers no encryption gets neither the password nor the mail.
- **A webhook**: `POST` with JSON to an https address, signed like the [server's record](fleet-server.md#its-record) (`X-Updraft-Signature`, HMAC-SHA256 of the exact body):

```
{"type":"alerts","sent":"...","open":3,
 "new":[{"id":7,"kind":"rule","rule":"disk","title":"Room on the disk","machine":"<id>","name":"Lobby","since":"...","evidence":"..."}],
 "over":[{"id":5,"kind":"no-contact","title":"No contact","machine":"<id>","name":"Build Mac","since":"...","ended":"..."}]}
```

**Send a test** tries what is in the form, before it is saved.

One message holds everything that is new, so a failed network is one mail and not one per machine. Two messages are at least 5 minutes apart. When the mail server or the webhook doesn't take
one, the server tries again after 1, 2, 4 minutes and so on, up to an hour, with what is true by then; nothing is lost, also over a restart. *Settings* says why it failed, and so does the server's record. The webhook may get an alert twice: go by `id`.

- **Quiet times** go by the server's own clock. What happens meanwhile comes as one message afterwards.
- **Silence…** on an alert: nobody is told about that machine, or about all with one of its tags, for an hour up to 30 days. Alerts are still raised and shown.
- **Acknowledge** says that you have seen it. Everybody sees by whom.

## Who may do what

| Role | |
|---|---|
| Viewer | sees the open alerts |
| Operator | acknowledges and silences |
| Admin, signed in as a person | chooses what raises one and whom it tells |

`updraftctl fleet alerts` lists the open ones, `--acknowledge 7` or `--acknowledge-all` says that you have seen them, `--json` prints the server's answer.

## What leaves the server

Mails and webhooks name machines as the console does (label or host name, if the machine reports one), the rule's title and what it was judged by, such as `disk.free_gb = 4`. They go to the mail server and the address you enter, and nowhere else.
The password of the mail server and the webhook's secret are kept in the server's database, which only its account can read. They are never shown again, and the password is not used for another mail server than the one it was entered for.
