# AI clients (MCP)

The fleet server can offer its console API to AI clients such as Claude Code, over the
[Model Context Protocol](https://modelcontextprotocol.io) at `https://fleet.example.com/mcp`. It is **off** until the server is started with
`--mcp`, or with `"mcp": true` in its config file. Without TLS it answers only on the server's own computer.

## Connecting one

There are two ways: with an access key, below, or by [signing in](#signing-in-instead-of-a-key) without one. Both end up with the same ticks.

1. Make an access key: **Keys, New key…** in the console, or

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
| `change` | changes that need no approval: rules, exceptions, tags, alerts, help requests, and [drafts of commands](#drafts-of-commands). **Also forgetting a machine for good**, shutting one out, and denying a command that waits for a second approval | operator, for some admin |
| `approve` | what the [server approves itself](central-control.md#the-servers-approver): versions, rollouts, recalls, settings, assigned software. It can't [move a machine back](central-control.md#going-back-to-an-older-version). **This reaches every machine without another question** | admin |
| `run` | [commands without a person](#commands-without-a-person), on the machines granted for that. **Scripts run at once, with nobody looking first** | admin |

- A key ends after at most 366 days, when somebody ends it, and with all other keys of its account when that account's password, role or company
  sign-in changes, its second factor is turned on or off, or it is disabled.
- A person has at most 20. An admin sees and ends everybody's (**Keys, Access keys**) and can switch all of them off with one rule there.
- Accounts that sign in through a company have none: a key would outlive losing access at the provider. They can [sign in](#signing-in-instead-of-a-key).
- A key works at `/mcp` only, and a session doesn't work there. One exception: a key with `run` also works where [a build step](build-pool.md#an-old-machine-as-a-step) with `updraftctl` needs it, which is running commands, leaving and fetching the files of those, how they went, and which machines there are.

## Signing in instead of a key

Start the server with the address people type for it, besides `--mcp` (config file: `"mcp_sign_in"`):

```
updraftfleetd ... --mcp --mcp-sign-in https://fleet.example.com
claude mcp add --transport http updraft https://fleet.example.com/mcp
```

The client then opens a page of the fleet server in the browser. You sign in there as in the console (password and second factor, or the company), see which program asks and where the answer goes, tick what it may do, and allow it.
Only `read` is on by itself; what the program asked for is marked. The client address must be exactly the one above plus `/mcp`.

- **`run` can't be given that way**, whatever the program asks for. Commands without a person need an access key an admin made for it. `approve` can, for admins who signed in with a second factor, with a warning.
- The program gets an access token for 15 minutes and a refresh token that works once and brings the next one. It ends 30 days after its last use and after 90 days at most; then you sign in again.
- **A refresh token that is used twice ends the connection**: somebody may have a copy. Two processes of one client that renew at the same moment look the same, and have to sign in again.
- It ends with the same changes that end access keys, and the rule that switches those off stops it too. You see and end connections where access keys are listed; an admin everybody's. At most 20 for each person: the one unused the longest makes room.
- For a **company account** the provider is asked at each renewal. If it says no, or gives the person another role, the connection is over; if it can't be reached, nothing is renewed until it can.
  The provider needs [a second redirect address](accounts.md#a-second-redirect-address-for-ai-clients). If it gives no refresh token, people have to sign in again after 15 minutes at the latest.
- A password an admin set, or a second factor that a role still has to set up, is settled in the console first.

**Which programs can.** Those that publish a description of themselves at an https address and use that address as their client id
([Client ID Metadata Documents](https://datatracker.ietf.org/doc/draft-ietf-oauth-client-id-metadata-document/)). Claude, Claude Code and VS Code do. There is no registration, neither by the program
(it would let strangers write to the server's database, and the MCP specification has deprecated it) nor by an admin. A program without a description uses an access key.
**There is no list of allowed client hosts**: whoever signs in decides, so look at the host behind **Comes from**. The name is only what the program calls itself, and for one on your own computer any other program there could say the same.

The server fetches the description after you signed in, so it needs a direct way to the internet over https; a proxy is not used. It takes no private address, no redirect and at most 5 KB.

## What is offered

Files of machines are not among it: no tool looks into one, sends one or gets one.

One table, `libs/fleet_server/src/McpTools.cpp`: each tool is one request of the console API, so rights, checks and the server's record are the
same as for the console. A client is shown only the tools its key may use. Long lists come in pages, and an answer that was cut says so.

Not offered, each with its reason in `McpLeftOut`: signing in, accounts, keys and settings of the server (a leaked key must not turn itself into a lasting way
in), whatever needs a person's key or the root, live sessions, and large files. **Without the tick `run` no tool sends a command to a machine**: it makes a draft, and a person approves.

## Drafts of commands

A key with `change` can propose a command (`draft_script`, `draft_install`, `draft_packages`, `draft_message`, ...) and has to give a reason. The draft waits on the server, and nothing
else happens. In the console it stands under **Rollouts, Waiting** with the reason, who drafted it, its targets and the whole script; **Approve and send…** and **Deny…** decide it. Or:

```
updraftctl fleet drafts                       # what waits
updraftctl fleet drafts show ID
updraftctl fleet drafts approve ID               # shows all of it, asks, and approves with your key
updraftctl fleet drafts deny ID
```

- **What is sent is a new command of the person who approves**, made on their computer from what they were shown, with their rights. The server can't change a draft unseen, only show another one: read it, as you would
  read a script from a stranger. The reason is the AI's word.
- A draft names machines by id. The console asks when nobody vouched for a machine's name.
- Not as a draft: terminals and shared screens, macros, local accounts, boot files, and deleting a VM or taking one back to a snapshot.
- At most 100 wait, for 7 days. **The server can read a draft's script**, unlike one that was sent; it is deleted when the draft is decided or expires.
- The AI sees whether its draft was sent, and with `get_command_results` how the command went. It can't read what a script printed: that is encrypted to the person who approved.
- A script can't ask for `override_window`: scripts have no maintenance window.

## Commands without a person

For looking into a fault, or for an AI that works by itself. All of this is off until somebody does it:

1. The server gets a key for it: `--automate-as bot-berlin --automate-keys FOLDER` ([how, and its limits](central-control.md#on-the-fleet-server)).
2. Whoever has the root grants it, for named machines (at most 50 in all) and actions.
3. Each machine's owner turns on `automation.enabled`.
4. A person [vouches](central-control.md#machines) for each machine and its name. After a new name it takes that again; until then the AI is told to draft the command.
5. An admin makes an access key with the tick `run`.

The tools are `run_script`, `run_install`, `run_rollback`, `run_packages`, `run_action` and `control_automatic_command`; `get_automation` tells what is granted. An answer comes at once with the command's id. The AI then asks `get_command_results`,
and reads what a script printed with `get_automatic_output`: the server can open that output, and the script ([what that means](encrypted-scripts.md#what-automation-approved)). `stop_automation` ends all of it; there is no tool to turn it on again.

Name machines where a mistake costs little. **Whoever breaks into the server, or talks the AI into it, runs code there.**

## What to know before using it

- **An AI may believe what it reads.** Machine names, notes, help requests and script output are written by others, and one of them could tell the AI to do something. The server tells the client
  that this is data, but can't make sure of it. A key with `private` and `approve` together lets such a text reach your fleet; prefer two keys, or none with `approve`. With `run` it is worse: what a script prints may lead to the next script.
- What a tool answers goes to the AI's provider.
- Everything a key does is in the server's record as `alice via key Claude on my laptop`; a connected program as `alice via client Claude Code (claude.ai)`.

## Protocol

Streamable HTTP with plain JSON answers: the stateless revision 2026-07-28, and the `initialize` handshake of 2025-11-25 and 2025-06-18. There is no session and no event
stream (`GET` gets 405). Requests from web pages (with an `Origin`) are refused. A key has 120 requests at once and then one a second. A request needs a `Content-Length`: the server takes no chunked bodies.

Signing in is OAuth 2.1 as the MCP specification describes it: protected resource and authorization server metadata under `/.well-known/`, authorization code with PKCE (`S256` only) for public clients, exact redirect addresses (any port on the
own computer), `iss` in the answer, tokens for this `/mcp` only (`resource`), and revocation. A tool whose tick is missing is not listed, so there is no `insufficient_scope` step: to give a program more, connect it again.

**Tried** (2026-12-26): the pages in a browser with the description Claude Code publishes, on one computer. **Not tried:** a real client from start to end, Claude on the web, VS Code, and company sign-in on the page with a real provider.
