#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet/ScriptLint.h"

#include "updraft/base/Text.h"

namespace updraft::fleet {

namespace {

ScriptTemplate make(const char *interpreter, const char *name, const char *body)
{
    const ScriptLanguageDef *d = ScriptLanguages::find(interpreter);
    std::string text = body + 1;   // each starts on its own line in the table
    if (d->eol == ScriptLanguageDef::Eol::Crlf) text = base::Text::replaceAll(text, "\n", "\r\n");
    return {interpreter, name, text};
}

std::vector<ScriptTemplate> table()
{
    return {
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

} // namespace

const std::vector<ScriptTemplate> &ScriptTemplate::all()
{
    static const std::vector<ScriptTemplate> templates = table();
    return templates;
}

std::vector<ScriptTemplate> ScriptTemplate::of(std::string_view interpreter)
{
    std::vector<ScriptTemplate> out;
    for (const ScriptTemplate &t : all()) if (t.interpreter == interpreter) out.push_back(t);
    return out;
}

} // namespace updraft::fleet
