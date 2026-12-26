# AI clients (MCP)

The fleet server can offer its console API to AI clients such as Claude Code, over the
[Model Context Protocol](https://modelcontextprotocol.io) at `https://fleet.example.com/mcp`. It is **off** until the server is started with
`--mcp`, or with `"mcp": true` in its config file. Without TLS it answers only on the server's own computer.

## Connecting one

1. Make an access key: **My account, Access keys…** in the console, or

   ```
   updraftctl fleet access-keys --make "Claude on my laptop" --days 30 --server https://fleet.example.com
   ```

   It is shown once. The server keeps only its hash.
2. Give the client the address and the key. For Claude Code (the console's **Copy command for Claude Code** copies this line with the key in it):

   ```
   claude mcp add --transport http updraft https://fleet.example.com/mcp --header "Authorization: Bearer updraft_key_…"
   ```

   The client keeps the key in its own configuration, in readable form. Give it a short life and only the ticks it needs.

## What a key may do

It acts in the name of the person who made it, and never does more than that person's role allows at that moment.

| Tick | May | Role needed |
|---|---|---|
| `read` (always on) | what a viewer sees: machines, compliance, rules, alerts, versions, which commands ran and how they ended | viewer |
| `private` | also script texts, script output, install logs, the server's record, hardware addresses | operator |
| `change` | changes that need no signature: rules, exceptions, tags, alerts, help requests, and [drafts of commands](#drafts-of-commands). **Also forgetting a machine for good**, shutting one out, and declining a command that waits for a second signature | operator, for some admin |
| `sign` | what the [server signs itself](central-control.md#the-servers-signer): versions, rollouts, recalls, settings, assigned software. **This reaches every machine without another question** | admin |

- A key ends after at most 366 days, when somebody ends it, and with all other keys of its account when that account's password, role or company
  sign-in changes, its second factor is turned off, or it is disabled.
- A person has at most 20. An admin sees and ends everybody's (**Accounts, Access keys…**) and can switch all of them off with one rule there.
- Accounts that sign in through a company have none: a key would outlive losing access at the provider.
- A key works at `/mcp` only, and a session or the shared token doesn't work there.

## What is offered

One table, `apps/updraft-fleet-server/McpTools.cpp`: each tool is one request of the console API, so rights, checks and the server's record are the
same as for the console. A client is shown only the tools its key may use. Long lists come in pages, and an answer that was cut says so.

Not offered, each with its reason in `McpTools::leftOut()`: signing in, accounts, keys and settings of the server (a leaked key must not turn itself into a lasting way
in), whatever needs a person's key or the root, live sessions, and large files. **A tool never sends a command to a machine**: it makes a draft, and a person signs.

## Drafts of commands

A key with `change` can propose a command (`draft_script`, `draft_install`, `draft_packages`, `draft_message`, ...) and has to give a reason. The draft waits on the server, and nothing
else happens. In the console it stands under **Rollouts, Waiting** with the reason, who drafted it, its targets and the whole script; **Sign and send…** and **Decline…** decide it. Or:

```
updraftctl fleet drafts                       # what waits
updraftctl fleet drafts show ID
updraftctl fleet drafts sign ID               # shows all of it, asks, and signs with your key
updraftctl fleet drafts decline ID
```

- **What is sent is a new command of the person who signs**, made on their computer from what they were shown, with their rights. The server can't change a draft unseen, only show another one: read it, as you would
  read a script from a stranger. The reason is the AI's word.
- A draft names machines by id. The console asks when nobody vouched for a machine's name.
- Not as a draft: terminals and shared screens, macros, local accounts, boot files, and deleting a VM or taking one back to a snapshot.
- At most 100 wait, for 7 days. **The server can read a draft's script**, unlike one that was sent; it is deleted when the draft is decided or expires.
- The AI sees whether its draft was sent, and with `get_command_results` how the command went. It can't read what a script printed: that is encrypted to the person who signed.
- A script can't ask for `override_window`: scripts have no maintenance window.

## What to know before using it

- **An AI may believe what it reads.** Machine names, notes, help requests and script output are written by others, and one of them could tell the AI to do something. The server tells the client
  that this is data, but can't make sure of it. A key with `private` and `sign` together lets such a text reach your fleet; prefer two keys, or none with `sign`.
- What a tool answers goes to the AI's provider.
- Everything a key does is in the server's record as `alice via key Claude on my laptop`.

## Protocol

Streamable HTTP with plain JSON answers: the stateless revision 2026-07-28, and the `initialize` handshake of 2025-11-25 and 2025-06-18. There is no session and no event
stream (`GET` gets 405). Requests from web pages (with an `Origin`) are refused. A key has 120 requests at once and then one a second. A request needs a `Content-Length`: the server takes no chunked bodies.
