#include "updraft/agent/OsUpdates.h"

#include "updraft/base/Text.h"

#include <chrono>

namespace updraft::agent {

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
    for (const std::string &raw : Text::split(std::string(text), '\n')) {
        const std::string line = Text::trimmed(raw);
        const bool star = line.starts_with("* Label: "), dash = line.starts_with("- Label: ");
        if (star || dash) {
            const std::string label = Text::trimmed(line.substr(9));
            if (!titled || label.empty() || label.front() == '-') return std::nullopt;   // never one that reads as an option
            items.push_back({label, {}, false});
            titled = false;
        } else if (line.starts_with("Title: ")) {
            if (titled) return std::nullopt;
            items.back().title = line.substr(7, line.find(", Version:") == std::string::npos ? std::string::npos : line.find(", Version:") - 7);
            items.back().restart = Text::contains(line, "Action:");   // restart, or one this does not know
            titled = true;
        }
    }
    if (!titled) return std::nullopt;
    const bool none = Text::contains(std::string(text), "No new software available");
    if (none == !items.empty()) return std::nullopt;   // neither or both: not the wording this knows
    return items;
}

PostureFact OsUpdates::macWaiting(std::string_view count, std::string_view lastCheck, base::TimePoint now)
{
    std::int64_t n = 0;
    if (!Text::toInt64(Text::trimmed(std::string(count)), &n) || n < 0) return PostureFact::unknown("output");
    const auto at = base::Time::parseIso(Text::trimmed(std::string(lastCheck)));
    if (!at) return PostureFact::unknown("output");
    return now - *at > std::chrono::hours(24 * kFreshDays) ? PostureFact::unknown("stale") : PostureFact::of(double(n));
}

// Left out on purpose: what asks questions, what has a licence nobody here accepted, and new versions of Windows (their category).
const char *const OsUpdates::kWindowsInstall = R"PS($ErrorActionPreference = 'Stop'
$session = New-Object -ComObject Microsoft.Update.Session
$session.ClientApplicationID = 'Updraft'
$found = $session.CreateUpdateSearcher().Search('IsInstalled=0 and IsHidden=0 and BrowseOnly=0 and Type=''Software''').Updates
$todo = New-Object -ComObject Microsoft.Update.UpdateColl
$installed = 0; $failed = 0; $left = 0; $restart = 0
foreach ($u in $found) {
  $why = ''
  if (@($u.Categories | Where-Object { $_.CategoryID -eq '3689bdc8-b205-4af4-8d4a-a63924c5e9d5' }).Count -gt 0) { $why = 'a new version of Windows' }
  elseif ($u.InstallationBehavior.CanRequestUserInput) { $why = 'it asks questions' }
  elseif (-not $u.EulaAccepted) { $why = 'its licence has to be accepted' }
  if ($why) { 'left: ' + $u.Title + ' (' + $why + ')'; $left++ } else { [void]$todo.Add($u) }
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
'updraft-updates installed=' + $installed + ' failed=' + $failed + ' left=' + $left + ' restart=' + $restart
)PS";

const char *const OsUpdates::kWindowsWaiting = R"PS($ErrorActionPreference = 'Stop'
$last = (New-Object -ComObject Microsoft.Update.AutoUpdate).Results.LastSearchSuccessDate
if (-not $last -or ((Get-Date).ToUniversalTime() - $last).TotalDays -gt 7) { 'updraft-stale'; exit 0 }
$searcher = (New-Object -ComObject Microsoft.Update.Session).CreateUpdateSearcher()
$searcher.Online = $false
'updraft-waiting ' + $searcher.Search('IsInstalled=0 and IsHidden=0 and BrowseOnly=0 and Type=''Software''').Updates.Count
)PS";

std::vector<std::string> OsUpdates::powerShellArgs(const std::string &script)
{
    return {"-NoLogo", "-NoProfile", "-NonInteractive", "-Command", script};
}

namespace {

// "name=12" off the front of `words`; nullopt for anything else.
std::optional<int> numbered(const std::string &word, const std::string &name)
{
    std::int64_t n = 0;
    if (!word.starts_with(name + "=") || !Text::toInt64(word.substr(name.size() + 1), &n) || n < 0 || n > 100000) return std::nullopt;
    return int(n);
}

std::string lastLine(std::string_view output)
{
    const std::string all = Text::trimmed(std::string(output));
    const std::size_t nl = all.find_last_of('\n');
    return Text::trimmed(nl == std::string::npos ? all : all.substr(nl + 1));
}

} // namespace

std::optional<OsUpdates::WindowsResult> OsUpdates::windowsResult(std::string_view output)
{
    const auto words = Text::split(lastLine(output), ' ');
    if (words.size() != 5 || words[0] != "updraft-updates") return std::nullopt;
    const auto installed = numbered(words[1], "installed"), failed = numbered(words[2], "failed"), left = numbered(words[3], "left"),
               restart = numbered(words[4], "restart");
    if (!installed || !failed || !left || !restart || *restart > 1) return std::nullopt;
    return WindowsResult{*installed, *failed, *left, *restart == 1};
}

PostureFact OsUpdates::windowsWaiting(int exitCode, std::string_view output)
{
    if (exitCode != 0) return PostureFact::unknown("failed");
    const std::string line = lastLine(output);
    if (line == "updraft-stale") return PostureFact::unknown("stale");
    std::int64_t n = 0;
    const std::string head = "updraft-waiting ";
    if (!line.starts_with(head) || !Text::toInt64(line.substr(head.size()), &n) || n < 0) return PostureFact::unknown("output");
    return PostureFact::of(double(n));
}

} // namespace updraft::agent
