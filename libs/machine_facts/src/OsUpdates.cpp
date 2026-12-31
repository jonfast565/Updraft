#include "updraft/machine_facts/OsUpdates.h"

#include "updraft/base/Text.h"
#include "updraft/machine_facts/UpdateHolds.h"
#include "updraft/rule_lang/Packages.h"

#include <chrono>
#include <set>

namespace updraft::agent
{

using base::Text;

OsUpdates::Os OsUpdates::here()
{
#if defined(_WIN32)
    return Os::Windows;
#elif defined(__APPLE__)
    return Os::Mac;
#else
    return Os::Linux;
#endif
}

// * Label: Safari27.3-27.3
// 	Title: Safari, Version: 27.3, Size: 1KiB, Recommended: YES, Action: restart,
std::optional<std::vector<OsUpdates::MacItem>> OsUpdates::macList(std::string_view text)
{
    std::vector<MacItem> items;
    bool titled = true;

    for (const std::string& raw : Text::split(std::string(text), '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const bool begins = line.starts_with("* Label: ") || line.starts_with("- Label: ");

        if (!begins && !line.starts_with("Title: "))
        {
            continue;
        }

        if (begins != titled)
        {
            return std::nullopt; // each label has one title, right after it
        }

        titled = !begins;

        if (!begins)
        {
            const std::size_t version = line.find(", Version:");

            items.back().title = line.substr(7, version == std::string::npos ? std::string::npos : version - 7);
            items.back().restart = Text::contains(line, "Action:"); // restart, or one this does not know
            continue;
        }

        const std::string label = Text::trimmed(line.substr(9));

        if (label.empty() || label.front() == '-')
        {
            return std::nullopt; // never one that reads as an option
        }

        items.push_back({ label, {}, false });
    }

    if (!titled)
    {
        return std::nullopt;
    }

    const bool none = Text::contains(std::string(text), "No new software available");
    if (none == !items.empty())
    {
        return std::nullopt; // neither or both: not the wording this knows
    }

    return items;
}

PostureFact OsUpdates::macWaiting(std::string_view count, std::string_view lastCheck, base::TimePoint now)
{
    std::int64_t n = 0;

    if (!Text::toInt64(Text::trimmed(std::string(count)), &n) || n < 0)
    {
        return PostureFact::unknown("output");
    }

    const auto at = base::Time::parseIso(Text::trimmed(std::string(lastCheck)));

    if (!at)
    {
        return PostureFact::unknown("output");
    }

    return now - *at > std::chrono::hours(24 * kFreshDays) ? PostureFact::unknown("stale") : PostureFact::of(double(n));
}

// Left out on purpose: what asks questions, what has a licence nobody here accepted, and new versions of Windows (their
// category).
const char* const OsUpdates::kWindowsInstall = R"PS($ErrorActionPreference = 'Stop'
$only = @($env:UPDRAFT_WU_ONLY -split ';' | Where-Object { $_ })
$skip = @($env:UPDRAFT_WU_SKIP -split ';' | Where-Object { $_ })
$session = New-Object -ComObject Microsoft.Update.Session
$session.ClientApplicationID = 'Updraft'
$searcher = $session.CreateUpdateSearcher()
$query = 'IsInstalled=0 and IsHidden=0 and BrowseOnly=0 and Type=''Software'''
if ($only.Count -gt 0) { $query = 'IsInstalled=0 and Type=''Software''' }
$found = $searcher.Search($query).Updates
$seen = @()
$todo = New-Object -ComObject Microsoft.Update.UpdateColl
$installed = 0; $failed = 0; $left = 0; $missing = 0; $restart = 0
foreach ($u in $found) {
  $kbs = @($u.KBArticleIDs | ForEach-Object { 'KB' + $_ })
  if ($only.Count -gt 0 -and @($kbs | Where-Object { $only -contains $_ }).Count -eq 0) { continue }
  $seen += $kbs
  $why = ''
  if (@($kbs | Where-Object { $only -notcontains $_ -and $skip -contains $_ }).Count -gt 0) { $why = 'held back' }
  elseif (@($u.Categories | Where-Object { $_.CategoryID -eq '3689bdc8-b205-4af4-8d4a-a63924c5e9d5' }).Count -gt 0) { $why = 'a new version of Windows' }
  elseif ($u.InstallationBehavior.CanRequestUserInput) { $why = 'it asks questions' }
  elseif (-not $u.EulaAccepted) { $why = 'its licence has to be accepted' }
  if ($why) { 'left: ' + $u.Title + ' (' + $why + ')'; $left++ } else { if ($u.IsHidden) { $u.IsHidden = $false }; [void]$todo.Add($u) }
}
foreach ($kb in $only) {
  if ($seen -contains $kb) { continue }
  if (@(Get-HotFix | Where-Object { $_.HotFixID -eq $kb }).Count -gt 0) { 'installed already: ' + $kb } else { 'not offered to this machine: ' + $kb; $missing++ }
}
if ($todo.Count -gt 0) {
  $installer = $session.CreateUpdateInstaller()
  if ($installer.IsBusy) { 'updraft-busy'; exit 0 }
  if ($installer.RebootRequiredBeforeInstallation) { 'updraft-restart-first'; exit 0 }
  foreach ($u in $todo) { 'downloading: ' + $u.Title }
  $downloader = $session.CreateUpdateDownloader()
  $downloader.Updates = $todo
  [void]$downloader.Download()
  $ready = New-Object -ComObject Microsoft.Update.UpdateColl
  foreach ($u in $todo) { if ($u.IsDownloaded) { [void]$ready.Add($u) } else { 'not downloaded: ' + $u.Title; $failed++ } }
  if ($ready.Count -gt 0) {
    $installer.Updates = $ready
    $installer.ForceQuiet = $true
    $r = $installer.Install()
    for ($i = 0; $i -lt $ready.Count; $i++) {
      $code = $r.GetUpdateResult($i).ResultCode
      if ($code -eq 2) { 'installed: ' + $ready.Item($i).Title; $installed++ } else { 'failed: ' + $ready.Item($i).Title + ' (result ' + $code + ')'; $failed++ }
    }
    if ($r.RebootRequired) { $restart = 1 }
  }
}
'updraft-updates installed=' + $installed + ' failed=' + $failed + ' left=' + $left + ' missing=' + $missing + ' restart=' + $restart
)PS";

const char* const OsUpdates::kWindowsPolicy = "HKLM:\\SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate";

// The pause is the one group policy sets, for monthly fixes (Quality) and new versions (Feature) alike. A setting that
// is not one of OURS belongs to somebody else and stays as it is.
const char* const OsUpdates::kWindowsHolds = R"PS($ErrorActionPreference = 'Stop'
$hide = @($env:UPDRAFT_WU_HIDE -split ';' | Where-Object { $_ })
$show = @($env:UPDRAFT_WU_SHOW -split ';' | Where-Object { $_ })
$ours = @($env:UPDRAFT_WU_OURS -split ';' | Where-Object { $_ })
$start = $env:UPDRAFT_WU_PAUSE
$key = $env:UPDRAFT_WU_POLICY
function Read-Policy($name) { if (Test-Path -LiteralPath $key) { (Get-Item -LiteralPath $key).GetValue($name) } }
$foreign = $false
foreach ($kind in 'Quality', 'Feature') {
  $was = Read-Policy ('Pause' + $kind + 'UpdatesStartTime')
  $switch = Read-Policy ('Defer' + $kind + 'Updates')
  if (($was -or $null -ne $switch) -and $ours -notcontains $was) { $foreign = $true }
}
$pause = 'none'
if ($foreign -and ($start -or $ours.Count -gt 0)) { $pause = 'managed' }
elseif ($start) {
  if (-not (Test-Path -LiteralPath $key)) { [void](New-Item -Path $key -Force) }
  foreach ($kind in 'Quality', 'Feature') {
    [void](New-ItemProperty -LiteralPath $key -Name ('Pause' + $kind + 'UpdatesStartTime') -Value $start -PropertyType String -Force)
    [void](New-ItemProperty -LiteralPath $key -Name ('Defer' + $kind + 'Updates') -Value 1 -PropertyType DWord -Force)
  }
  $pause = 'set'
}
elseif ($ours.Count -gt 0) {
  foreach ($kind in 'Quality', 'Feature') {
    foreach ($name in ('Defer' + $kind + 'Updates'), ('Pause' + $kind + 'UpdatesStartTime')) {
      if ($null -ne (Read-Policy $name)) { Remove-ItemProperty -LiteralPath $key -Name $name }
    }
  }
  $pause = 'cleared'
}
$held = 0; $failed = 0; $seen = @()
if ($hide.Count + $show.Count -gt 0) {
  $session = New-Object -ComObject Microsoft.Update.Session
  $session.ClientApplicationID = 'Updraft'
  $searcher = $session.CreateUpdateSearcher()
  $searcher.Online = ($env:UPDRAFT_WU_ONLINE -eq '1')
  foreach ($u in $searcher.Search('IsInstalled=0 and Type=''Software''').Updates) {
    $kbs = @($u.KBArticleIDs | ForEach-Object { 'KB' + $_ })
    $want = $null
    if (@($kbs | Where-Object { $hide -contains $_ }).Count -gt 0) { $want = $true }
    elseif (@($kbs | Where-Object { $show -contains $_ }).Count -gt 0) { $want = $false }
    if ($null -eq $want) { continue }
    $seen += $kbs
    try {
      if ($u.IsHidden -ne $want) { $u.IsHidden = $want }
      if ($want) { 'held back: ' + $u.Title; $held++ } else { 'released: ' + $u.Title }
    } catch { 'not changed: ' + $u.Title + ' (' + $_.Exception.Message + ')'; $failed++ }
  }
}
$waiting = 0
foreach ($kb in $hide) { if ($seen -notcontains $kb) { 'not offered here now: ' + $kb; $waiting++ } }
'updraft-holds held=' + $held + ' waiting=' + $waiting + ' failed=' + $failed + ' pause=' + $pause
)PS";

const char* const OsUpdates::kWindowsWaiting = R"PS($ErrorActionPreference = 'Stop'
$last = (New-Object -ComObject Microsoft.Update.AutoUpdate).Results.LastSearchSuccessDate
if (-not $last -or ((Get-Date).ToUniversalTime() - $last).TotalDays -gt 7) { 'updraft-stale'; exit 0 }
$searcher = (New-Object -ComObject Microsoft.Update.Session).CreateUpdateSearcher()
$searcher.Online = $false
$found = $searcher.Search('IsInstalled=0 and IsHidden=0 and BrowseOnly=0 and Type=''Software''').Updates
foreach ($u in $found) { foreach ($kb in $u.KBArticleIDs) { 'updraft-kb KB' + $kb } }
'updraft-waiting ' + $found.Count
)PS";

std::vector<std::string> OsUpdates::powerShellArgs(const std::string& script)
{
    return { "-NoLogo", "-NoProfile", "-NonInteractive", "-Command", script };
}

// "name=12" off the front of `words`; nullopt for anything else.
std::optional<int> OsUpdates::numbered(const std::string& word, const std::string& name)
{
    std::int64_t n = 0;

    if (!word.starts_with(name + "=") || !Text::toInt64(word.substr(name.size() + 1), &n) || n < 0 || n > 100000)
    {
        return std::nullopt;
    }

    return int(n);
}

std::string OsUpdates::lastLine(std::string_view output)
{
    const std::string all = Text::trimmed(std::string(output));
    const std::size_t nl = all.find_last_of('\n');

    return Text::trimmed(nl == std::string::npos ? all : all.substr(nl + 1));
}

std::optional<OsUpdates::WindowsResult> OsUpdates::windowsResult(std::string_view output)
{
    const auto words = Text::split(lastLine(output), ' ');

    if (words.size() != 6 || words[0] != "updraft-updates")
    {
        return std::nullopt;
    }

    const auto installed = numbered(words[1], "installed");
    const auto failed = numbered(words[2], "failed");
    const auto left = numbered(words[3], "left");
    const auto missing = numbered(words[4], "missing");
    const auto restart = numbered(words[5], "restart");

    if (!installed || !failed || !left || !missing || !restart || *restart > 1)
    {
        return std::nullopt;
    }

    return WindowsResult
    {
        *installed,
        *failed,
        *left,
        *missing,
        *restart == 1
    };
}

std::optional<OsUpdates::WindowsHolds> OsUpdates::windowsHolds(std::string_view output)
{
    const auto words = Text::split(lastLine(output), ' ');

    if (words.size() != 5 || words[0] != "updraft-holds" || !words[4].starts_with("pause="))
    {
        return std::nullopt;
    }

    const auto held = numbered(words[1], "held");
    const auto waiting = numbered(words[2], "waiting");
    const auto failed = numbered(words[3], "failed");
    const std::string pause = words[4].substr(6);

    if (!held || !waiting || !failed || (pause != "none" && pause != "set" && pause != "cleared" && pause != "managed"))
    {
        return std::nullopt;
    }

    return WindowsHolds
    {
        *held,
        *waiting,
        *failed,
        pause
    };
}

PostureFact OsUpdates::windowsPaused(std::optional<std::int64_t> status, std::string_view policyStart,
                                     std::string_view settingsEnd, base::TimePoint now)
{
    const auto start = base::Time::parseIso(std::string(policyStart) + "T00:00:00Z");
    const auto end = base::Time::parseIso(settingsEnd);

    return PostureFact::yesNo(
        (status && *status == 1) ||
        (start && now >= *start && now - *start < std::chrono::hours(24 * UpdateHolds::kPauseDays)) ||
        (end && now < *end));
}

PostureFact OsUpdates::windowsWaitingKbs(int exitCode, std::string_view output)
{
    const PostureFact count = windowsWaiting(exitCode, output);
    if (!count.known())
    {
        return count;
    }

    std::set<std::string> kbs;

    for (const std::string& raw : Text::split(std::string(output), '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::string head = "updraft-kb ";
        if (line.starts_with(head) && fleet::Packages::validKb(line.substr(head.size())) && kbs.size() < kMaxKbs)
        {
            kbs.insert(line.substr(head.size()));
        }
    }

    return PostureFact::of(kbs.empty() ? std::string("none") : Text::join({ kbs.begin(), kbs.end() }, ", "));
}

PostureFact OsUpdates::windowsWaiting(int exitCode, std::string_view output)
{
    if (exitCode != 0)
    {
        return PostureFact::unknown("failed");
    }

    const std::string line = lastLine(output);

    if (line == "updraft-stale")
    {
        return PostureFact::unknown("stale");
    }

    std::int64_t n = 0;

    const std::string head = "updraft-waiting ";
    if (!line.starts_with(head) || !Text::toInt64(line.substr(head.size()), &n) || n < 0)
    {
        return PostureFact::unknown("output");
    }

    return PostureFact::of(double(n));
}

} // namespace updraft::agent
