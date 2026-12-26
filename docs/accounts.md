# Accounts and signing in to the fleet server

Each person who uses the fleet server can have an account of their own, with a role, instead of one admin token that
everybody shares. People sign in with a password and an authenticator code, or through their company's identity provider
(OpenID Connect).

**What signing in does and does not do.** It decides who may use the fleet server's admin API: who sees machines, reads a
script's output, edits rules, relays a command. Agents do only what an account of the fleet's [trust file](central-control.md)
approved, and never see who is signed in here, a role or a session.

**One thing an admin's sign-in can do on machines:** when the server has an [approving account of its own](central-control.md#the-servers-approver), a signed-in admin
can have it change versions, rollouts, recalls, settings and assigned software. That takes [a fresh code](#a-fresh-code-for-what-the-server-approves), because someone who takes over such a session
could do the same: move machines between versions that were already released, or change their settings. They can't run a script, open a terminal, add software or change who is trusted: those need a person's key. A server without such an account approves nothing.
A server may also have [automation](central-control.md#automation), which runs commands on a few named machines. No session can use it, only an [access key](mcp.md#commands-without-a-person) an admin made for that. An operator can stop it.

## The first account
The console makes it together with a [new fleet](fleet-console.md#a-new-fleet). For a server you started yourself:

On the machine the server runs on, with the same `--config`, `--data` or `--db-url` as the server:

```
updraftfleetd user add alice --role admin --name "Alice Example" --config server.json
updraftfleetd user list --config server.json
```

The password is asked for, or read from standard input; it is never an argument. There is no default account and no set-up
page: whoever can write the server's database makes the first admin. The server must have been started once, so that the
database exists. A server that keeps everything in memory keeps no accounts either.

More people are added the same way or on the console's **Accounts** page. There the admin chooses a first password, which has
to be changed at the first sign-in.

**Lost access**, also on the server's machine. A running server sees the change at its next request, and every session of
the account ends:

```
updraftfleetd user reset-password alice --config server.json
updraftfleetd user reset-2fa alice --config server.json
updraftfleetd user enable|disable alice --config server.json
updraftfleetd user sso-only off --config server.json          # the company's provider is gone for good
```

![Accounts](screenshots/accounts-1-signing-in-dark.png)

## Roles

| Role | May |
|---|---|
| viewer | see machines, their facts, compliance, rules, versions, which commands ran with which result, and what runs on a schedule |
| operator | also read script text, script output and install logs, relay approved commands, edit compliance rules, read the audit log (which names accounts, sign-ins and role changes) |
| admin | also manage accounts, sessions and the sign-in settings, and see requests for certificates, have the server approve, and hand it a new trust file |

One table lists every endpoint and who may call it (`libs/accounts/src/EndpointTable.cpp`). The server asks it before any
handler runs and refuses what is not listed. The console disables what a role can't do and says why; the server refuses it
whatever the console shows.

An account may carry the fingerprint of its owner's approval key, so colleagues can recognise it. That is information for
people. Nothing trusts it.

## Passwords, codes and sessions

- **Passwords** have at least 12 characters, no rules about which, and a list of common ones is refused. They are stored as
  Argon2id hashes (libsodium, 64 MiB, 3 passes) and hashed again at the next sign-in when those settings rise.
- **Second factor**, needed for [what the server approves](#a-fresh-code-for-what-the-server-approves) and otherwise recommended: codes from an authenticator app (TOTP, RFC 6238), set up under **My account** by typing the key or copying
  an `otpauth://` link (there is no QR code: no library in the project draws one). A code works once. Ten recovery codes are
  shown once and stored as hashes. An admin can require a second factor per role on the Accounts page; it is then asked for right
  after signing in, and nothing else works before. Passkeys are not supported yet; `accounts::SignInMethod` is where they would go.
- **Sessions** end after 12 hours without anyone using them (keys, clicks and changes count; the console's own polling does not) and after 7 days at
  the latest. They are listed under **My account** and can be ended one by one. A new password, a changed role and disabling the
  account end all of them. Turning on a second factor ends the others, with the access keys and connected programs.
- **Guessing** is slowed per address (20 tries, then one every 45 seconds; for IPv6 a /64, and 60 for the /48 around it) and per
  account (30, then one every 30 seconds). A computer that signed in before has ten tries that nobody else can use, and its
  sign-ins go first, so nobody can lock you out of it. When many addresses have used up an account's tries, an address that took no
  part still has three of its own; all of those together get 100 an hour. So a very large attack can keep you from signing in on a
  **new** computer while it lasts. Codes have a tighter limit (10, then one every 6 minutes).
- **A sign-in that waits for its code** ends when the password, the role or the account's state changes. Each account has at most five.
- **Only over https**, or from the server's own machine. Without TLS the server refuses sign-in and sessions from anywhere else.
- **A new password** keeps a company session a company session: it ends when it would have, and the provider is still asked.

**Behind a reverse proxy.** Name it: `"trusted_proxies": ["127.0.0.1", "10.1.0.0/16"]` in the server's settings, or `--trusted-proxies LIST`.
Then the limits above and the record go by the last address in `X-Forwarded-For` that is not one of these proxies; what a client wrote there itself never counts.
The proxy has to add the address it got the request from (nginx: `proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for`).

- Without it the server goes by the address of the connection: **all outsiders share one limit**, and a stranger who keeps guessing keeps everybody on a new device out.
- The proxy must insist on https. If it also sends `X-Forwarded-Proto`, the server refuses a sign-in that reached the proxy over plain http.
- A proxy on another machine must speak https to the fleet server. Name only machines of your own: whoever is in the list can say to be anybody.

### A fresh code for what the server approves
Whatever makes the server approve, and whatever lets somebody else do that, needs a second factor that was shown **in the last 15 minutes**: versions, rollouts, recalls, settings, assigned software, the trust file,
the tags and groups these go by, access keys that may approve or run commands, and making, promoting, enabling, linking or resetting an admin.
So do new recovery codes, demoting an admin, forgetting a machine whose tags decide what it gets, letting a machine join again under its old id, and loosening the settings of this page. Disabling an admin and ending sessions, keys and rights need none, so that they never wait.

- The console and `updraftctl` ask for the code where it is needed and go on by themselves. Signing in with a code counts as well. Each session is confirmed for itself, and a restarted server asks again.
- An admin **without** a second factor can do everything else. The server says that one is missing, and **My account** sets it up. Whoever has the password can do that, too, so set it up early.
- **Company sign-in** counts when the provider says that it used a second factor (`amr` or `acr`, see `second_factor_values`). Then it counts for as long as the sign-in stands, not for 15 minutes: the provider is asked again after `session_minutes`, and it may
  answer without asking the person. Otherwise the server approves nothing for these accounts, unless they also have a password and a second factor here.
- An [access key](mcp.md) with *let the server approve* goes on without a code, until it ends: an admin showed one when making it.
- `updraftctl` in a script has nobody to ask. Sign in shortly before, or let a program use an access key over MCP.
- After 5 wrong codes in a row the session ends.
- When a renewal of a company sign-in no longer says that there was a second factor, the sign-in stops counting, and a connected program that may approve is cut off.
- Codes that let new machines join need no fresh code, although the server then issues a certificate to that machine: a new machine gets nothing that others don't.
- With company accounts only, and a provider that never says how people signed in, make one admin with a password on the server: `updraftfleetd user add NAME --role admin`.
- **Limit:** it helps against a stolen password or session, not against a stolen server.

## The shared admin token

`--admin-token-file` also works, for a server without accounts. It can never cause an approval by the server. Whoever uses it shows as "shared admin token" wherever an action
is attributed, and the server recommends accounts when it starts. It can do everything an operator can; accounts and
settings need a person's admin account, so a leaked token cannot make itself a lasting one. Turn it off on the Accounts page or with
`updraftfleetd user shared-token off`. The server refuses that while there is no enabled admin with a password. The
machines are not concerned: each proves itself with a key of its own ([central-control.md](central-control.md#machines)).

## Access keys

A person with a password can make keys that let a program, such as an AI client, use the server's `/mcp` in their name: with ticks for what it may do, and an end date.
Ending, limits and the switch for all of them: [mcp.md](mcp.md). A key opens nothing but `/mcp`.

With `--mcp-sign-in` a program can also [send people to a page of the server](mcp.md#signing-in-instead-of-a-key), where they sign in with the same accounts, limits and second factor, and allow it. It never sees the password.
Company accounts can do that too.

## On the command line

```
updraftctl fleet login  --server https://fleet.example.com --user alice     # asks for the password, then the code
updraftctl fleet login  --server https://fleet.example.com --sso            # through the company, in the browser
updraftctl fleet whoami --server https://fleet.example.com
updraftctl fleet logout --server https://fleet.example.com
```

After that the other `fleet` commands need no `--token-file`. An explicit `--token-file` or `UPDRAFT_FLEET_TOKEN` still wins, and then the
secret store is not touched.

The console and `updraftctl` keep the session in the macOS Keychain, the Windows Credential Manager or, on Linux, the Secret
Service (GNOME Keyring, KWallet) through `libsecret`. They share it, so signing out in one signs out the other, and macOS may ask
once whether the other program may read it. Without a store the console keeps the session in memory and says so, and
`updraftctl fleet login` refuses. It is never written to a settings file. A shared token that an older console kept in its settings
file moves to the store at the first start; without a store it stays where it was. It has an entry of its own there: signing in as a person and
out again keeps it, and **Use the admin token** in the sign-in sheet, with the field left empty, uses it. **Forget the token** removes it.

## Company sign-in (single sign-on)

OpenID Connect, authorization code flow with PKCE (S256), as [RFC 8252](https://datatracker.ietf.org/doc/html/rfc8252)
describes for native apps. The console opens the system browser, never a page inside its own window, and waits on
`http://127.0.0.1:<port>/callback/<tag>` for the answer. SAML and SCIM are not supported.

**It was tried with one real provider, Keycloak 26.8.4** (2026-12-25, both on one computer); everything else only against a stand-in
in the test suite. The settings for the other providers come from their documentation, linked in each section, as read on 2026-12-21.

Set it up in the server's config file, which must be readable by the server's account only when it holds a `client_secret`:

```json
{
  "bind": "0.0.0.0", "port": 8444, "data": "fleet.sqlite", "tls": "cert.pem", "tls_key": "key.pem",
  "sso": {
    "name": "Example Corp",
    "public_url": "https://fleet.example.com:8444",
    "issuer": "https://login.example.com/realms/staff",
    "client_id": "updraft-fleet",
    "group_roles": {"it-admins": "admin", "it": "operator", "staff": "viewer"}
  }
}
```

| Key | Meaning |
|---|---|
| `name` | Shown on the button: "Sign in with Example Corp" |
| `public_url` | Needed. The https address people type for this fleet server, scheme, host and port, no path. Company sign-in works at this address only, see below |
| `issuer`, `client_id` | From the provider. The issuer must match the provider's discovery document and every token exactly |
| `client_secret` | Only when the provider wants one. It stays on the server |
| `group_roles` | Group to role; the highest match counts |
| `groups_claim` | The claim that lists the groups (default `groups`) |
| `email_domains` | When set, a **verified** address in one of these domains is needed as well |
| `hosted_domains` | When set, Google's `hd` claim must name one of these |
| `default_role` | `viewer` or `operator` for people the domains let in and no group matches. Needs one of the two lists above |
| `require_second_factor` | Refuse unless the provider says a second factor was used (`amr` or `acr`) |
| `second_factor_values` | What counts as that (default `["mfa"]`) |
| `request_amr` | Ask the provider for the `amr` claim |
| `session_minutes` | How long a sign-in stands before the provider is asked again: 5 to 60, default 15. An open screen-sharing session ends up to 6 minutes later |
| `redirect_ports` | Fixed ports for the answer, for providers that compare it (default: any free one) |
| `scopes` | Instead of `openid profile email`, plus `offline_access` where the provider offers it |

**One server, one address.** A sign-in is made for the fleet server at the address the person typed, and works nowhere else.
Otherwise a hostile fleet server that someone signs in to could pass each step on to yours and keep the session. The redirect
address ends in a tag of `public_url`, so the provider itself keeps the two apart: it sends a code only to the redirect it was asked
for. **Register that redirect address with the provider.** The server prints it when it starts, and the Accounts page shows it; below
it is written `http://127.0.0.1/callback/<tag>`. Register it exactly, without a wildcard: with one, a hostile fleet server still
gets no session on yours, as long as the provider compares the redirect address when a code is redeemed (the OAuth standard requires
it), but it may be able to redeem a code at the provider itself, learn who signed in and keep the tokens it gets. Case, a default port and a trailing dot make no difference; another name for the same machine does. Behind a proxy
`public_url` is the proxy's address, the one people type. The server never takes it from a request. Changing it changes the
redirect address.

**Who gets in.** Whoever matches `group_roles` or `default_role`. No match is no access, and nobody becomes admin without a group
that says so. The first sign-in makes an account. People are recognised by issuer and `sub`, never by e-mail address, which can
change hands. An existing local account is never joined to a company identity by itself: an admin links them on the Accounts page. A
role an admin sets by hand stays; otherwise it follows the groups.

**Losing access.** Disabling the account in Updraft works at once. Someone disabled at the provider loses access within
`session_minutes`: when that time is up the server accepts nothing from the session until the provider has confirmed the person
again, with a refresh token. If the provider refuses, or no longer meets `require_second_factor`, the session is over. (A renewed token that does not say how the
person signed in counts as what the first one said.) If it cannot be reached, the session waits. The refresh
token is stored encrypted under a key made from the session's own token, of which the server keeps only a hash, so a copy of the
database cannot use it. A provider that gives no refresh token, or no ID token when renewing, makes people sign in again after
`session_minutes`, which the browser usually does without asking anything.

**Signing out** ends the session here, revokes the refresh token where the provider offers that, and opens the provider's
own sign-out page when it has one. The token of someone who isn't let in, or no longer, is revoked as well.

**Both ways at once.** Local accounts keep working beside company sign-in. With "Company sign-in only" on the Accounts page, passwords
work only for admins, as a way in when the provider is down; the server insists that there is always
one. The second-factor requirement per role is about passwords. For company sign-in it is the provider's, see `require_second_factor`.

### Keycloak

- A client with *Standard flow* on and *Client authentication* off. Valid redirect URI `http://127.0.0.1/callback/<tag>`: Keycloak
  documents that `http://127.0.0.1` "allows any port"
  ([Securing applications: OIDC](https://www.keycloak.org/securing-apps/oidc-layers)).
- `issuer`: `https://<host>/realms/<realm>`.
- Groups: add a *Group Membership* mapper with the claim name `groups`, in the ID token. Turn *Full group path* off, or write the names
  as `/it-admins`.
- By default Keycloak doesn't say how someone signed in: no `amr`, and `acr` is `1`. For `require_second_factor`, have it give a level of
  its own to a sign-in with a second factor (*Authentication*, step-up) and name that in `second_factor_values`. Not tried.
- Signing out opens Keycloak's page, which asks once more.

### Okta

- An *OIDC, Native Application* integration with the grants *Authorization Code* and *Refresh Token*; no client secret. Okta's guide
  says the redirect must match one of the registered ones
  ([Authorization Code with PKCE](https://developer.okta.com/docs/guides/implement-grant-type/authcodepkce/main/)), and nothing in it
  exempts loopback ports. So register, for example, `http://127.0.0.1:8765/callback/<tag>` and `http://127.0.0.1:8766/callback/<tag>`, and set
  `"redirect_ports": [8765, 8766]`.
- `issuer`: `https://<your domain>` (org server) or `https://<your domain>/oauth2/<id>` (custom server).
- Groups: add a `groups` claim to the **ID token**
  ([Customize tokens with a groups claim](https://developer.okta.com/docs/guides/customize-tokens-groups-claim/main/)). The org server
  may want the `groups` scope too: `"scopes": ["openid", "profile", "email", "offline_access", "groups"]`.
- Renewing returns a new ID token ([Refresh tokens](https://developer.okta.com/docs/guides/refresh-tokens/main/)).

### Microsoft Entra ID

- An app registration for **this directory only**, platform *Mobile and desktop applications*, no client secret: public clients "must
  not use secrets" ([code flow](https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-auth-code-flow)).
- Redirect URI `http://127.0.0.1/callback/<tag>`. The portal's text box refuses it, so add it in the manifest (`replyUrlsWithType`). The port
  is ignored for loopback addresses ([Redirect URIs](https://learn.microsoft.com/en-us/entra/identity-platform/reply-url)).
- `issuer`: `https://login.microsoftonline.com/<tenant id>/v2.0`. The tenant must be pinned: `common`, `organizations` and
  `consumers` are refused, because a token from any company would do.
- Groups arrive as object ids, and not at all for people in more than 200 groups
  ([ID token claims](https://learn.microsoft.com/en-us/entra/identity-platform/id-token-claims-reference)). *App roles* are
  the better choice: `"groups_claim": "roles"` and the role values in `group_roles`.
- Don't use `email_domains`: Microsoft says never to use the `email` claim for authorization, and there is no `email_verified`.
- That page lists no `amr` or `acr` claim, so expect `require_second_factor` to refuse everyone. Require the second factor in
  Entra itself, with Conditional Access.
- Microsoft's page describes the ID token that comes with a refresh as unsigned. The server refuses an unsigned token, so if yours
  really are, people sign in again after `session_minutes`. This needs a try with a real tenant.

### Google Workspace

- An OAuth client of type *Desktop app*. Google wants a loopback address with any free port
  ([OAuth for desktop apps](https://developers.google.com/identity/protocols/oauth2/native-app)). It gives such clients a secret,
  which its documentation calls optional; if sign-in fails without it, set `client_secret`.
- `issuer`: `https://accounts.google.com`.
- Google asks for no redirect address for desktop clients, so it presumably takes any loopback path, another server's tag too. The code still
  cannot open a session on your fleet server, but a hostile fleet server that knows your client id may be able to redeem one at Google
  itself, learn who signed in and keep that person's tokens for the client. Keep the client secret on the server and out of anything you hand out.
- **Google has no groups claim** ([OpenID Connect](https://developers.google.com/identity/openid-connect/openid-connect)). Let your
  organisation in and raise people one by one on the Accounts page:
  `"hosted_domains": ["example.com"], "email_domains": ["example.com"], "default_role": "viewer"`. Google says to check `hd` to
  restrict access to an organisation; an address alone may belong to a private account.
- `amr` comes only when asked for and enabled in Google's settings: `"request_amr": true`.
- Google's list of what ends a refresh token
  ([OAuth 2.0](https://developers.google.com/identity/protocols/oauth2)) does not name a suspended account, so check how fast that
  works before you rely on it.

### A second redirect address for AI clients

Only with [`--mcp-sign-in`](mcp.md#signing-in-instead-of-a-key). That sign-in happens on a page of the server, so the provider sends the browser to `https://<your server>/oauth/company` instead of to the person's computer. **Register that address
too**, exactly; the server prints it when it starts. `--mcp-sign-in` and `public_url` must be the same address. **None of this was tried with a real provider**; it comes from their documents, as read on 2026-12-26.

- **Microsoft Entra ID**: add it under *Mobile and desktop applications*, beside the loopback one. Entra takes https addresses there
  ([Redirect URIs](https://learn.microsoft.com/en-us/entra/identity-platform/reply-url)). Under *Web* it would ask for a client secret
  ([AADSTS7000218](https://learn.microsoft.com/en-us/troubleshoot/entra/entra-id/app-integration/confidential-client-application-authentication-error-aadsts7000218)).
- **Google Workspace**: a *Desktop app* client takes no https address. Use a client of type *Web application*
  ([web server apps](https://developers.google.com/identity/protocols/oauth2/web-server)) with its `client_secret`. It compares addresses exactly, so for the console register loopback ones with their ports as well, such as
  `http://127.0.0.1:8765/callback/<tag>`, and set `"redirect_ports": [8765]`. The server asks Google for a refresh token by itself, so Google shows its consent page each time.
- **Keycloak, Okta**: add it to the client's redirect addresses.

### Checks on every sign-in

The code comes back with a `state` that works once, for ten minutes, and only the program that started the sign-in holds the PKCE
verifier. A code seen in a browser's history, or sent to someone else, is worth nothing. The **server** redeems the code, so a client
secret stays there and the ID token comes to it straight from the provider. It then checks:

- the signature, with the provider's published key: RS256 or ES256 as the key says, never `none`, never an HMAC;
- that the verifier was made for this server's `public_url`;
- issuer, audience and `azp`, expiry with a minute of tolerance, and the nonce of this very sign-in.

Before the browser opens, the program checks the address the server sent: https, exactly one `code_challenge` (S256) and one
`redirect_uri`, both its own, and no `request` or `request_uri`.

Discovery and keys are fetched over https only, with limits on size (512 KiB) and time (10 seconds); redirects are refused. An unknown
key id fetches the keys again at most once a minute.

## What is recorded

Sign-ins, failures, sessions that ended and account changes go to standard error, the server's or the local command's, one line each, with who, from where
and a fixed phrase. Refused tries can come in any number, so one network gets 20 lines, then one every 30 seconds; the rest, and
everything turned away by a limit, is recorded as a count every ten minutes. Never a password, a code, a token, or a user name that does not exist: people type passwords into that field.
The database is readable by the server's account only. It holds password hashes, and authenticator secrets in readable form, because
the server needs them to check codes. Treat its backups accordingly.
