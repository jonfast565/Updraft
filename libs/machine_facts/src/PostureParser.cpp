#include "updraft/machine_facts/PostureParser.h"

#include "updraft/machine_facts/PostureFact.h"

#include "updraft/base/Text.h"
#include "updraft/os_packages/Apt.h"
#include "updraft/os_packages/Dnf.h"

#include <algorithm>
#include <vector>

namespace updraft::agent
{

using base::Text;

namespace
{

const PostureFact kUnreadable = PostureFact::unknown("output");

} // namespace

// The non-empty lines, trimmed.
std::vector<std::string> PostureParser::linesOf(std::string_view text)
{
    std::vector<std::string> out;

    for (const std::string& l : Text::split(text, '\n'))
    {
        if (std::string trimmed = Text::trimmed(l); !trimmed.empty())
        {
            out.push_back(std::move(trimmed));
        }
    }

    return out;
}

// The state line, then possibly progress or deferral lines. While it still encrypts the disk is not protected yet: off,
// as BitLocker counts it.
PostureFact PostureParser::fileVault(std::string_view text)
{
    const std::vector<std::string> lines = linesOf(text);

    if (lines.empty())
    {
        return kUnreadable;
    }

    const std::string& state = lines.front();
    bool moving = false;

    for (std::size_t i = 1; i < lines.size(); ++i)
    {
        const bool progress =
            lines[i].starts_with("Encryption in progress:") || lines[i].starts_with("Decryption in progress:");

        if (!progress && !lines[i].starts_with("Deferred enablement appears to be active"))
        {
            return kUnreadable;
        }

        moving = moving || progress;
    }

    if (state == "FileVault is On.")
    {
        return PostureFact::onOff(!moving);
    }

    if (state == "FileVault is Off." || state == "FileVault is Off, but will be enabled after the next restart.")
    {
        return PostureFact::onOff(false);
    }

    const bool restart = state.starts_with("FileVault is O") && state.ends_with("but needs to be restarted to finish.");

    return restart ? PostureFact::unknown("in-progress") : kUnreadable;
}

// "Firewall is enabled. (State = 1)"; 2 blocks everything. The number decides, so a translated sentence still reads; an
// English one that contradicts it does not.
PostureFact PostureParser::macFirewall(std::string_view text)
{
    const std::vector<std::string> lines = linesOf(text);

    if (lines.size() != 1)
    {
        return kUnreadable;
    }

    const auto state = Text::numberBetween(lines[0], "(State = ", ")");

    if (!state || *state > 2)
    {
        return kUnreadable;
    }

    const bool on = *state != 0;

    if (Text::contains(lines[0], on ? "disabled" : "enabled"))
    {
        return kUnreadable;
    }

    return PostureFact::onOff(on);
}

PostureFact PostureParser::sip(std::string_view text)
{
    const std::vector<std::string> lines = linesOf(text);
    const std::string head = "System Integrity Protection status: ";

    if (lines.empty() || !lines[0].starts_with(head))
    {
        return kUnreadable;
    }

    const std::string state = lines[0].substr(head.size());

    if (Text::contains(state, "Custom Configuration"))
    {
        return PostureFact::unknown("custom");
    }

    if (lines.size() != 1)
    {
        return kUnreadable;
    }

    if (state == "enabled." || state == "enabled (Apple Internal).")
    {
        return PostureFact::onOff(true);
    }

    if (state == "disabled." || state == "disabled (Apple Internal).")
    {
        return PostureFact::onOff(false);
    }

    return kUnreadable;
}

PostureFact PostureParser::gatekeeper(std::string_view text)
{
    const std::vector<std::string> lines = linesOf(text);

    if (lines.empty() || lines.size() > 2)
    {
        return kUnreadable;
    }

    if (lines.size() == 2 && lines[1] != "developer id enabled" && lines[1] != "developer id disabled")
    {
        return kUnreadable;
    }

    if (lines[0] == "assessments enabled")
    {
        return PostureFact::onOff(true);
    }

    if (lines[0] == "assessments disabled")
    {
        return PostureFact::onOff(false);
    }

    return kUnreadable;
}

// "36 35 253:0 / / rw,relatime shared:1 - ext4 /dev/mapper/root rw": the last mount on / is the one in use.
std::optional<PostureParser::Mount> PostureParser::rootMount(std::string_view mountinfo)
{
    std::optional<Mount> root;

    for (const std::string& line : linesOf(mountinfo))
    {
        const std::vector<std::string> list = Text::words(line);
        const auto dash = std::ranges::find(list, "-");

        if (list.size() < 7 || list[4] != "/" || dash - list.begin() < 6 || list.end() - dash < 3)
        {
            continue;
        }

        root = Mount
        {
            list[2],
            *(dash + 1),
            *(dash + 2)
        };
    }

    return root;
}

PostureFact PostureParser::secureBootVariable(std::string_view bytes)
{
    if (bytes.size() != 5 || (bytes[4] != 0 && bytes[4] != 1))
    {
        return kUnreadable;
    }

    return PostureFact::onOff(bytes[4] == 1);
}

std::optional<bool> PostureParser::ufwEnabled(std::string_view conf)
{
    std::optional<bool> enabled;

    for (const std::string& line : linesOf(conf))
    {
        if (!line.starts_with("ENABLED="))
        {
            continue;
        }

        const std::string lower = Text::lower(Text::replaceAll(line.substr(8), "\"", ""));

        enabled = lower == "yes" ? std::optional(true) : lower == "no" ? std::optional(false) : std::nullopt;
    }

    return enabled;
}

// One "hook input" chain. It protects when what no rule accepted is dropped: by its policy, or by a rule with no
// condition, and no rule before that accepts everything. Other rules (a ban list, a jump) may or may not add up to a
// firewall, which is not guessed at.
PostureFact PostureParser::inputChain(std::string_view header, std::string_view rules)
{
    const bool dropped = Text::contains(header, "policy drop;");
    const std::vector<std::string> lines = linesOf(rules);

    if (lines.empty())
    {
        return PostureFact::onOff(dropped);
    }

    for (const std::string& line : lines)
    {
        std::vector<std::string> list = Text::words(line);

        if (list.size() > 5 && list[0] == "counter" && list[1] == "packets" && list[3] == "bytes")
        {
            list.erase(list.begin(), list.begin() + 5);
        }

        if (list[0] == "accept")
        {
            return PostureFact::unknown("rules"); // accepts everything that gets this far
        }

        if (list[0] == "drop" || list[0] == "reject")
        {
            return PostureFact::onOff(true);
        }
    }

    return dropped ? PostureFact::onOff(true) : PostureFact::unknown("rules");
}

PostureFact PostureParser::nftRuleset(std::string_view text)
{
    std::string family;
    std::string header;
    std::string rules;
    int depth = 0;
    bool inChain = false;
    PostureFact found = PostureFact::onOff(false);

    for (const std::string& line : linesOf(text))
    {
        if (line[0] == '#')
        {
            continue;
        }

        const int before = depth;

        depth += int(std::ranges::count(line, '{')) - int(std::ranges::count(line, '}'));

        if (depth < 0 || (before == 0 && !line.starts_with("table ")))
        {
            return kUnreadable;
        }

        if (before == 0)
        {
            family = Text::words(line)[1];
            continue;
        }

        if (before == 1 && line.starts_with("chain "))
        {
            inChain = depth > 1;
            header.clear();
            rules.clear();
            continue;
        }

        if (!inChain)
        {
            continue;
        }

        if (depth != 1)
        {
            (line.starts_with("type ") ? header : rules) += line + "\n";
            continue;
        }

        inChain = false;

        const bool input = Text::contains(header, "type filter hook input") && (family == "ip" || family == "inet");
        const PostureFact chain = input ? inputChain(header, rules) : PostureFact::onOff(false);
        if (chain.known() && chain.value.asString() == "on")
        {
            found = chain;
        }
        else if (!chain.known() && found.value.asString() != "on")
        {
            found = chain;
        }
    }

    return depth == 0 ? found : kUnreadable;
}

// Its exit code 1 also means "it went wrong", so the sentence has to agree.
PostureFact PostureParser::needsRestarting(int exitCode, std::string_view text)
{
    if (exitCode == 1 && Text::contains(text, "Reboot is required"))
    {
        return PostureFact::yesNo(true);
    }

    if (exitCode == 0 && Text::contains(text, "Reboot should not be necessary"))
    {
        return PostureFact::yesNo(false);
    }

    return kUnreadable;
}

std::optional<std::int64_t> PostureParser::bootSeconds(std::string_view procStat)
{
    for (const std::string& line : Text::split(procStat, '\n'))
    {
        std::int64_t n = 0;
        if (line.starts_with("btime ") && Text::toInt64(line.substr(6), &n) && n > 0 && n < (std::int64_t(1) << 40))
        {
            return n;
        }
    }

    return std::nullopt;
}

// 1 = encrypted in full, with its key protected. 0 also covers a suspended or half-done one. 2 = locked, cannot tell.
PostureFact PostureParser::bitLocker(std::optional<std::int64_t> protectionStatus)
{
    if (!protectionStatus)
    {
        return PostureFact::unknown("failed");
    }

    if (*protectionStatus != 0 && *protectionStatus != 1)
    {
        return kUnreadable;
    }

    return PostureFact::onOff(*protectionStatus == 1);
}

// On only when every profile is: the answer must not depend on the network the machine happens to be on.
PostureFact PostureParser::windowsFirewall(std::optional<bool> domain, std::optional<bool> privateNet,
                                           std::optional<bool> publicNet)
{
    const std::optional<bool> all[] = { domain, privateNet, publicNet };

    const auto matches = [](auto p)
    {
        return p && !*p;
    };

    if (std::any_of(std::begin(all), std::end(all), matches))
    {
        return PostureFact::onOff(false);
    }

    const auto files = [](auto p)
    {
        return !p;
    };

    if (std::any_of(std::begin(all), std::end(all), files))
    {
        return PostureFact::unknown("failed");
    }

    return PostureFact::onOff(true);
}

// A machine started by a legacy BIOS has no Secure Boot; otherwise the registry has to say so.
PostureFact PostureParser::windowsSecureBoot(std::optional<std::int64_t> enabled, bool legacyBios)
{
    if (legacyBios)
    {
        return PostureFact::onOff(false);
    }

    if (!enabled)
    {
        return PostureFact::unknown("unsupported");
    }

    return *enabled == 0 || *enabled == 1 ? PostureFact::onOff(*enabled == 1) : kUnreadable;
}

PostureFact PostureParser::counted(const os_packages::WaitingUpdates& updates)
{
    return updates.count ? PostureFact::of(double(*updates.count)) : PostureFact::unknown(updates.why);
}

PostureFact PostureParser::aptSimulation(std::string_view text)
{
    return counted(os_packages::Apt().waitingFrom(std::string(text), 0));
}

PostureFact PostureParser::dnfCheckUpdate(int exitCode, std::string_view text)
{
    return counted(os_packages::Dnf().waitingFrom(std::string(text), exitCode));
}

} // namespace updraft::agent
