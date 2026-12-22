# Restarting machines

A signed `restart` command restarts a machine. The command says nothing about when: that is the machine owner's to decide.

```json
"restart": {
  "enabled": true,
  "defer_hours": 8,
  "warn_minutes": 10,
  "window": {"start": "22:00", "end": "05:00", "days": ["mon", "tue", "wed", "thu", "fri"]}
}
```

- `enabled`: off by default. Only a machine-wide agent (root, SYSTEM) takes the command.
- `defer_hours` (0 to 168): how long after the command the person at the machine may put it off. 0: not at all.
- `warn_minutes` (1 to 120): how long the last warning stands before the machine restarts.
- `window`: the only time it may happen, in local time. Without it the `maintenance_window` counts; without either, any time.

```
updraftctl fleet push --server URL --token T --key publisher.key --action restart --group lab
```

In the console it is **Restart the machine** in the Push wizard. **Stop** in the Scripts page calls a planned one off.

## At the machine
The tray app says when a restart is planned and lists it in its menu. For the last `warn_minutes` a window stays in view, with
**Postpone 1 hour** and **Postpone to** the latest time the owner allows. Without the tray app (a server), the plan shows in
`updraftctl agent status`, and an administrator can put it off with `updraftctl agent postpone-restart 60`. People working over
SSH are not told.

![The last warning](screenshots/restart-1-warning.png)

The person at the screen uses a socket of its own (`<ipc_name>-restart`) that carries the plan and the postponing, nothing else.

## Rules
- The warning always stands for its whole time. A machine that slept past the hour warns again, inside the window.
- An install, the package manager or a script that is running is never cut off: the restart waits, then warns again.
- Postponing never goes past `defer_hours`, except to the next time the owner's window opens.
- Unsaved work can be lost. On Windows a program may hold the restart up; the result is then `not-restarted`.

## Result
`applied` (`restarted`) is only said after the agent has seen that the machine started again: another boot id on Linux and macOS, an
uptime that began again on Windows. A restart by hand in the meantime counts. Otherwise:

| Code | Meaning |
|---|---|
| `restart-off` | the owner has not turned it on |
| `needs-system` | the agent runs for one user only |
| `already-planned` | another restart command is waiting |
| `cancelled` | stopped by a signed `job` command |
| `exit` | the system's own tool refused |
| `not-restarted` | the machine was told to, and was still running 10 minutes later |

The output says when the restart is planned and that it was put off, not by whom.
