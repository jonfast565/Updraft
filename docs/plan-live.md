# Plan: a live, easier Updraft

A proposal for review. Sizes are S, M and L.

**Built since:** P2, P2b and P3, as one [live channel](live.md) for agents and consoles. It differs from P2b below in one point: on every
transport it carries hints only, never commands or reports. So all three mean the same, an agent that has only long polling lacks nothing,
and commands keep their one checked way in. The price is one more request per change.

## Where it stands

- **Pushes wait for the next report.**
  - Commands arrive only in the reply to `POST /v1/report` (`ReportOutbox::onReply`, `FleetServer::handleReport`).
  - Agents report every `checkIntervalMinutes`: 240 by default, ±10% jitter (`AgentConfig.h`, `AgentEngine::scheduleNext`). A push, `check-now` included, can therefore wait about 4.4 hours.
  - The one fast path is accidental. Every queued record (script output, install-log line, result) flushes the outbox, so a busy agent polls about every 2 s while an idle one polls every 4 h.
- **Presence and telemetry.**
  - A machine is Stale after 3 intervals (12 h) and Offline after 10 (40 h).
  - Telemetry is sent at most once per interval and at most hourly, and the server keeps 500 points per metric.
- **The console polls.**
  - Every 15 s it makes four full GETs: machines, compliance, fleet, commands. There is no ETag or cursor, and it keeps polling while only the tray shows (`FleetClient.cpp`).
  - Script output and install logs poll every 3 s, so output lags about 2-6 s.
  - Each refresh resets `MachinesModel` and scrolls the selection back into view, so the table flickers and the scroll jumps.
- **What the HTTP server can do.**
  - It can hold a request and answer it later, so long-poll needs no transport change.
  - It has no chunked bodies and serves one request per connection, so server-sent events or WebSocket would need a new connection API in both transports.
  - The event loop is a single `poll()`.
  - The Qt transport has no request timer at all.
- **Trust gaps found along the way.**
  - The console and CLI take the next serial from the server's own command list (`PushPlanner::highestSerial`, `updraftctl` `Fleet.cpp`). A relay that hides commands makes the publisher sign a serial the agents have already seen, and the agents refuse it without a word.
  - There is one fleet-wide report token, and each agent states its own machine hash. Any token holder can fetch commands aimed at other machines, script bodies included: commands are signed, not encrypted.
- **Missing in the console and tray.**
  - There is no cancel or withdraw for a push, and no "push to selected" on Machines.
  - Agents don't report what they accept (scripts, downloads, packages, key fingerprint).
  - The tray app shows nothing about the fleet.
- **Setup takes many manual steps:**
  - `keygen`;
  - two server tokens;
  - a hand-written `agent.json`;
  - the console's Settings page;
  - `--server` and `--token` on every CLI call, with the token visible in `ps`.

## Proposals

**P1. A command poll apart from the policy check (S).**
- Adds a new opt-in setting, `report.poll_seconds`, with a 60 s minimum. A second timer only flushes the outbox: no policy fetch and no GitHub calls.
- It pauses on a metered network and backs off ×2 on failure, up to the check interval.
- **Value:** pushes arrive in minutes.
- **Costs:** about 1,440 small POSTs a day at 60 s. Presence becomes minute-level, which shows when a laptop is open, so it stays opt-in and documented.

**P2. A wake channel by long-poll (M).**
- `GET /v1/wait?machine=&after=<serial>` with the report token is held for up to about 280 s, below typical NAT timeouts. It answers `{"wake":true}` when something deliverable is queued, otherwise 204.
- The wake carries no command. The agent then makes its normal signed report, so a hostile server gains only the power to make an agent ask sooner.
- **Agent side:**
  - its own call, outside `ReportOutbox`;
  - at most one wake-triggered report per 10 s;
  - jittered reconnects and backoff;
  - `report.live: off|ac|always`, default off.
- **Server side:**
  - waiters are capped by `--max-waiters`; past the cap it answers 503 with `Retry-After`, and agents fall back to P1 or the interval;
  - wakes for an all-machines push are spread over about 30 s.
- **Value:** pushes arrive in seconds.

**P2b. The live channel: WebSocket, then SSE, then long-poll (L), replacing P2's transport.**
- **Agents say what they can do.** Each agent lists in its report the channels it can use, worked out at run time:
  - `ws` when libcurl offers `wss` (`curl_version_info`; stable from 8.11);
  - `sse` with any libcurl, since it is only a streamed GET;
  - `longpoll` always.
  The server answers with the channels it offers and their URLs, and the agent takes the best one both sides support.
  Older platforms still work: macOS's own libcurl (8.7.1) gets SSE, and any agent gets long-poll.
- **Falling back.** The agent steps down a rung when a rung fails, then tries the better rung again later:
  - a refused upgrade (a proxy) drops to SSE;
  - a stream a proxy buffers (no heartbeat within 2 intervals) drops to long-poll;
  - repeated failures drop to the timed poll (P1) or the check interval.
- **What each rung carries.**
  - **WebSocket**, both ways:
    - from the server: signed commands, watch requests and wakes;
    - from the agent: reports, script output, install-log lines, results and delivery acknowledgements.
  - **SSE:** the server-to-agent part only. The agent still POSTs its reports.
  - **Long-poll:** a wake only (P2).
  - Every command stays signed and is verified as now, so the server is still an untrusted relay. A hostile server can only force a slower rung.
- **The console** uses the same ladder (Qt WebSockets, then SSE, then P3's long-poll).
- **Server:** the std transport moves onto Boost.Asio. Beast then serves HTTP, SSE (a streamed response with heartbeats) and WebSocket (`beast::websocket`, TLS through `asio::ssl`). The loop holds one connection per machine; agents send pings every 30-60 s with jitter.
- **Auth and opt-in.**
  - The report token is sent at the upgrade or the SSE request, never in the URL.
  - The channel stays opt-in (`report.live`).
  - Per-machine enrollment matters more once commands travel on a socket.
- **Tests:**
  - choosing a channel from what each side offers;
  - each fallback (refused upgrade, buffered SSE, dropped socket);
  - fuzz tests for the event and frame parsers;
  - Windows with vcpkg's curl `websockets` feature on;
  - macOS with the system curl (SSE).

**P3. A console event stream (M).**
- The server keeps an event ring with a cursor. Events:
  - a machine reported;
  - presence changed (a 30 s sweep);
  - a command was queued, or its result came in;
  - script output or an install-log line arrived;
  - telemetry or the rules changed.
- `GET /admin/events?after=N` is held about 25 s. If the cursor has fallen out of the ring, it answers "resync" and the client refreshes everything.
- Events are hints: the paged output endpoints stay the source of truth, so reconnects and back-pressure reduce to "drop and resync".
- The full poll slows to 120 s while the stream is healthy, and the output views subscribe instead of polling.
- It adds ETags to the four lists, and pauses while the window is hidden.
- **Privacy:** nothing new leaves the server.

**P4. A console that updates in place (S-M).**
- Machines updates by key instead of resetting, and keeps its scroll position.
- A freshness indicator reads "Live", "Updated 12 s ago" or "Offline". It is never shown as the machine being Online.
- **A push timeline per machine:** Sent, Queued, Handed to agent (the relay says), Running, then Applied, Refused or Failed (the agent reported). A machine that never answers is "No answer", never success.
- An estimate of when each machine will pick a push up.
- A "Push finished" notification through `notify::Notifier`, for example "41 applied, 2 failed, 3 no answer".

**P5. Bulk actions, keyboard and search (S-M).**
- "Push to N selected" on Machines.
- ⌘K jumps to a machine or command, ⌘⇧P opens a push, and Esc cancels.
- Filters on Rollouts.
- A machine filter written in the rule language, where Unknown does not match.
- Empty and error states that each offer the next step.

**P6. Undo, withdraw, cancel (S, then M).**
- (a) **Local undo:** the console holds a signed push for 8 s before it goes to the server.
- (b) **Withdraw:** `DELETE /admin/commands/<id>` stops further delivery. It is best effort, and the console says so.
- (c) **A signed Cancel command with a new serial:**
  - it stops a running script or a queued fetch;
  - packages and VM operations are refused once they have started.
- **The serial fix goes with this item:** keep a local high-water mark beside the signing key, and sign max(local, server) + 1.

**P7. Live telemetry while someone watches (M, after the sparklines).**
- Opening a machine asks for a sample every ≥10 s, for ≤15 min per watch and ≤60 min a day. The agent sets those limits, which bounds a hostile server.
- It needs a new opt-in, `report.live_telemetry`, because finer CPU and RAM data shows usage patterns.
- The samples live in a memory ring only, outside the 500-point history.

**P8. The tray app shows the fleet (S-M).**
- The tray shows: "Managed by fleet.example.com · reported 2 min ago · 0 queued".
- It also shows "Your administrator is running a script (1 m 20 s)", never with the script text.
- The owner is notified of admin actions, and can stop a running admin script locally (privileged).

**P9. Setup and enrollment (M; per-machine identity L).**
- `updraftctl fleet init` writes:
  - the key pair;
  - random tokens in a 0600 file;
  - an `agent.json` with every opt-in explicitly off;
  - a console connection file.
- `updraftctl fleet doctor` checks an agent: reachability, the token, the trust file, which opt-ins are on, the last report and the queue.
- **CLI:**
  - a profile file and `UPDRAFT_FLEET_SERVER`;
  - `--token-file` or stdin, so the token stays out of `ps`;
  - `fleet push --wait`, whose exit code is the outcome;
  - `fleet watch`.
- **A first-run checklist in the console:**
  - server reachable;
  - token accepted;
  - first machine seen;
  - machines accept commands;
  - key fingerprint matches.
- Agents report what they accept (commands, interpreters, downloads, packages, VMs, netboot, key fingerprint) under the telemetry opt-in. The push dialog can then say "will refuse: scripts off (8) · can't tell (3)".
- The admin token and signing key move to the Keychain (done: `libs/keys`, [approval-keys.md](approval-keys.md)).
- **Later (L):** per-machine enrollment with a device key. That closes the shared-token gap.

## Order

1. **Quick wins (S):**
   - P1;
   - ETags;
   - P4 in-place updates and the freshness indicator;
   - P5 "push to selected";
   - P6a undo and the serial high-water mark;
   - P9 `push --wait` and the CLI profile.
2. **P3, the console event stream:** output and logs go live. Starts after the script-history work lands.
3. **P2b, the live channel:**
   - first the server on Asio and Beast, with long-poll;
   - then SSE;
   - then WebSocket.

   It comes with the P4 push timeline and "Push finished".
4. **P8 tray status; P9's capability facts, checklist, `fleet init` and `doctor`.**
5. **P7 live telemetry; P6b withdraw and P6c signed Cancel.**
6. **Later:**
   - per-machine enrollment;
   - the Keychain;
   - a streaming connection API, only if long-poll costs show;
   - kqueue or epoll once fleets pass a few thousand agents.

## Open questions

1. Should `report.live` and `report.poll_seconds` stay off by default, or should they default to "on AC power"?
2. What hold time and wake budget are acceptable on battery? About 280 s holds cost roughly 300 TLS handshakes and 2 MB a day per agent.
3. Should the console keep the signing key unlocked for a session (say 15 minutes), or ask on every push as now?
4. Accept the shared report token for now, documented, or do per-machine enrollment before the push channel?
5. May a signed Cancel stop a running package or VM operation, or only scripts and fetches?
6. Should owner notifications of admin actions be on by default, and may the owner stop an admin's script?
7. What fleet size is the target? It decides when the event loop and the waiter cap need work.
