#include "updraft/script_text/ScriptTemplate.h"

#include "updraft/base/Text.h"
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"

namespace updraft::fleet
{

ScriptTemplate ScriptTemplate::make(const char* interpreter, const char* name, const char* body)
{
    const ScriptLanguageDef* def = ScriptLanguages::find(interpreter);
    std::string text = body + 1; // each starts on its own line in the table

    if (def->eol == ScriptLanguageDef::Eol::Crlf)
    {
        text = base::Text::replaceAll(text, "\n", "\r\n");
    }

    return { interpreter, name, text };
}

std::vector<ScriptTemplate> ScriptTemplate::table()
{
    return
    {
        make("sh", "Empty, stops at errors", R"~(
#!/bin/sh
set -eu

echo "hello from $(uname -s)"
)~"),
        make("sh", "Free disk space", R"~(
#!/bin/sh
# Fails (exit 1) when the root volume is more than LIMIT percent full.
set -eu
LIMIT=${1:-90}

used=$(df -P / | awk 'NR == 2 { sub("%", "", $5); print $5 }')
echo "root volume: ${used}% used"
[ "$used" -le "$LIMIT" ]
)~"),
        make("bash", "Empty, stops at errors", R"~(
#!/bin/bash
set -euo pipefail

echo "hello from bash $BASH_VERSION"
)~"),
        make("bash", "Loop over arguments", R"~(
#!/bin/bash
set -euo pipefail

for name in "$@"; do
  if command -v "$name" >/dev/null 2>&1; then
    echo "$name: $(command -v "$name")"
  else
    echo "$name: not installed" >&2
  fi
done
)~"),
        make("bash", "Prepare a Linux desktop for remote control", R"~(
#!/bin/bash
# Installs and starts what Updraft needs to show and control a Linux desktop. Runs as root, and as often as you like.
set -euo pipefail

[ "$(uname -s)" = Linux ] || { echo "This is for Linux only." >&2; exit 1; }
[ "$(id -u)" -eq 0 ] || { echo "This has to run as root." >&2; exit 1; }

has() { command -v "$1" >/dev/null 2>&1; }
gnome=no; kde=no
if has gnome-shell; then gnome=yes; fi
if has plasmashell; then kde=yes; fi

# Wayland: PipeWire carries the picture, the portal asks the person, Xwayland keeps Updraft's banner in front. X11 needs none of it.
need="pipewire wireplumber xdg-desktop-portal"
if [ "$gnome" = yes ]; then need="$need xdg-desktop-portal-gnome"; fi
if [ "$kde" = yes ]; then need="$need xdg-desktop-portal-kde"; fi

if has apt-get; then
  missing=""
  for p in $need xwayland; do
    dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "ok installed" || missing="$missing $p"
  done
  if [ -n "$missing" ]; then
    echo "Installing:$missing"
    apt-get update -q
    DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends $missing
  fi
elif has dnf; then
  dnf install -y -q $need xorg-x11-server-Xwayland
elif has zypper; then
  zypper --non-interactive install --no-recommends $need xwayland
elif has pacman; then
  pacman -S --needed --noconfirm $need xorg-xwayland
else
  echo "No known package manager. Install these yourself: $need xwayland" >&2
  exit 1
fi

units="pipewire.socket wireplumber.service"
systemctl --global enable $units   # for everyone who signs in from now on

bad=0
for uid in $(loginctl list-users --no-legend | awk '{ print $1 }'); do
  user=$(id -nu "$uid")
  screen=$(loginctl show-user "$user" -p Display --value)
  [ -n "$screen" ] || continue      # signed in, but not at a screen
  as_user() { runuser -u "$user" -- env XDG_RUNTIME_DIR="/run/user/$uid" "$@"; }
  as_user systemctl --user daemon-reload || true
  as_user systemctl --user start $units || true
  if [ -S "/run/user/$uid/pipewire-0" ]; then
    echo "$user: PipeWire runs"
  else
    echo "$user: PipeWire does not run. See: journalctl --user -u pipewire" >&2
    bad=1
  fi
  # Wayland only. A portal that started before its GNOME or KDE part was there does not find it by itself.
  [ "$(loginctl show-session "$screen" -p Type --value)" = wayland ] || continue
  offers() { as_user busctl --user get-property org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop org.freedesktop.portal.RemoteDesktop version >/dev/null 2>&1; }
  offers || as_user systemctl --user restart xdg-desktop-portal || true
  if offers; then
    echo "$user: the desktop offers remote control. It asks them once as well; on GNOME they also turn on Allow Remote Interaction."
  else
    echo "$user: this desktop offers no remote control" >&2
    bad=1
  fi
done

exit "$bad"
)~"),
        make("zsh", "Empty, stops at errors", R"~(
#!/bin/zsh
setopt err_exit no_unset pipe_fail

echo "hello from zsh $ZSH_VERSION"
)~"),
        make("powershell", "Empty, stops at errors", R"~(
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

Write-Output "hello from PowerShell $($PSVersionTable.PSVersion)"
exit 0
)~"),
        make("powershell", "Service state", R"~(
param([string]$Name = 'Spooler')
$ErrorActionPreference = 'Stop'

$service = Get-Service -Name $Name
Write-Output "$($service.Name): $($service.Status)"
if ($service.Status -ne 'Running') { exit 1 }
exit 0
)~"),
        make("pwsh", "Empty, stops at errors", R"~(
#!/usr/bin/env pwsh
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

Write-Output "hello from PowerShell $($PSVersionTable.PSVersion)"
exit 0
)~"),
        make("cmd", "Empty", R"~(
@echo off
setlocal

echo hello from %OS%
exit /b 0
)~"),
        make("python3", "Empty, with main()", R"~(
#!/usr/bin/env python3
import platform
import sys


def main(args):
    print("hello from Python", platform.python_version())
    return 0


sys.exit(main(sys.argv[1:]))
)~"),
        make("python3", "One JSON object (for a table of results)", R"~(
#!/usr/bin/env python3
import json
import platform
import shutil

disk = shutil.disk_usage("/")
print(json.dumps({"system": platform.system(), "free_gb": round(disk.free / 1e9, 1)}))
)~"),
        make("perl", "Empty, strict", R"~(
#!/usr/bin/perl
use strict;
use warnings;

printf "hello from Perl %vd\n", $^V;
)~"),
        make("ruby", "Empty", R"~(
#!/usr/bin/env ruby
puts "hello from Ruby #{RUBY_VERSION}"
)~"),
        make("node", "Empty, with an exit code", R"~(
#!/usr/bin/env node
'use strict';

async function main() {
  console.log(`hello from Node.js ${process.versions.node}`);
}

main().catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
)~"),
        make("osascript", "Empty, with arguments", R"~(
on run argv
	return "hello from AppleScript " & (AppleScript's version)
end run
)~"),
    };
}

const std::vector<ScriptTemplate>& ScriptTemplate::all()
{
    static const std::vector<ScriptTemplate> templates = table();

    return templates;
}

std::vector<ScriptTemplate> ScriptTemplate::of(std::string_view interpreter)
{
    std::vector<ScriptTemplate> out;

    for (const ScriptTemplate& t : all())
    {
        if (t.interpreter == interpreter)
        {
            out.push_back(t);
        }
    }

    return out;
}

} // namespace updraft::fleet
