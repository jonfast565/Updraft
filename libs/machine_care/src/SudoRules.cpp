#include "updraft/machine_care/SudoRules.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>
#include <regex>
#include <utility>
#include <vector>

namespace updraft::agent
{

using base::Fs;
using base::Text;

namespace
{

constexpr std::size_t kMostText = 1024 * 1024;
constexpr std::size_t kMostRule = 1000;
constexpr int kDeepest = 4;

} // namespace

bool SudoRules::startsWord(const std::string& s, std::string_view word)
{
    return s.starts_with(word) && s.size() > word.size() && (s[word.size()] == ' ' || s[word.size()] == '\t');
}

// A '#' starts a comment, unless a number follows: that is a user by number.
std::string SudoRules::withoutComment(const std::string& s)
{
    for (std::size_t at = s.find('#'); at != std::string::npos; at = s.find('#', at + 1))
    {
        if (at + 1 >= s.size() || s[at + 1] < '0' || s[at + 1] > '9')
        {
            return s.substr(0, at);
        }
    }

    return s;
}

SudoRules SudoRules::load(const std::string& root)
{
    SudoRules rules;

    if (Fs::existsAny(root + "/etc/doas.conf") || Fs::existsAny(root + "/etc/doas.d"))
    {
        rules.m_allUnclear = true; // another program that does the same
    }

    if (Fs::existsAny(root + "/etc/sudoers"))
    {
        rules.file(root, "/etc/sudoers", 0);
    }

    // rules may come from a directory as well
    for (const std::string& l : Text::split(Fs::readFile(root + "/etc/nsswitch.conf", kMostText).value_or(""), '\n'))
    {
        const std::string trimmed = Text::trimmed(withoutComment(l));
        if (trimmed.starts_with("sudoers:") && Text::trimmed(trimmed.substr(8)) != "files")
        {
            rules.m_allUnclear = true;
        }
    }

    return rules;
}

SudoRules SudoRules::parse(std::string_view text)
{
    SudoRules rules;

    rules.line({}, text, 0);
    return rules;
}

void SudoRules::file(const std::string& root, const std::string& path, int depth)
{
    const auto text = Fs::readFile(root + path, kMostText);

    if (!text || depth > kDeepest)
    {
        m_allUnclear = true;
        return;
    }

    line(root, *text, depth);
}

void SudoRules::folder(const std::string& root, const std::string& path, int depth)
{
    std::error_code ec;

    for (const auto& entry : std::filesystem::directory_iterator(Fs::path(root + path), ec))
    {
        const std::string name = Fs::utf8(entry.path().filename());
        if (name.find('.') == std::string::npos && !name.ends_with('~'))
        {
            file(root, path + "/" + name, depth); // sudo skips the others too
        }
    }

    if (ec && ec != std::errc::no_such_file_or_directory)
    {
        m_allUnclear = true;
    }
}

void SudoRules::line(const std::string& root, std::string_view text, int depth)
{
    std::string joined;

    for (const std::string& raw : Text::split(std::string(text), '\n'))
    {
        joined += raw;

        if (joined.ends_with('\\'))
        {
            joined.pop_back();
            continue;
        }

        const std::string trimmed = Text::trimmed(std::exchange(joined, {}));
        const bool isFolder = startsWord(trimmed, "#includedir") || startsWord(trimmed, "@includedir");

        if (!isFolder && !startsWord(trimmed, "#include") && !startsWord(trimmed, "@include"))
        {
            rule(Text::trimmed(withoutComment(trimmed)));
            continue;
        }

        const std::string path = Text::trimmed(trimmed.substr(isFolder ? 11 : 8));

        if (!path.starts_with('/') || path.find_first_of("%\"\\ ") != std::string::npos)
        {
            m_allUnclear = true;
            continue;
        }

        if (isFolder)
        {
            folder(root, path, depth + 1);
        }
        else
        {
            file(root, path, depth + 1);
        }
    }

    if (!Text::trimmed(joined).empty())
    {
        m_allUnclear = true; // it ends in the middle of a rule
    }
}

void SudoRules::rule(const std::string& text)
{
    if (text.empty() || text.starts_with("Defaults"))
    {
        return;
    }

    for (const char* alias : { "User_Alias", "Runas_Alias", "Host_Alias", "Cmnd_Alias", "Cmd_Alias" })
    {
        if (startsWord(text, alias))
        {
            return; // who uses one is unclear below
        }
    }

    static const std::regex everything(
        R"(^(%?[A-Za-z_][A-Za-z0-9_.-]*\$?)\s+ALL\s*=\s*(\(\s*(ALL|root)\s*(:\s*(ALL|root)\s*)?\)\s*)?((NOPASSWD|PASSWD|SETENV|NOSETENV|LOG_OUTPUT|NOLOG_OUTPUT)\s*:\s*)*ALL$)");
    static const std::regex about(R"(^(%?[a-z_][A-Za-z0-9_.-]*\$?)\s+[^,\s])"); // an alias starts with a capital
    std::smatch match;

    if (text.size() > kMostRule)
    {
        m_allUnclear = true;
        return;
    } // std::regex recurses with the length

    const bool known =
        std::regex_search(text, match, about) && text.find('=') != std::string::npos &&
        Text::trimmed(text.substr(std::size_t(match.length(1)), text.find('=') - std::size_t(match.length(1))))
                .find(',') != 0;
    if (!known)
    {
        m_allUnclear = true;
        return;
    }

    const std::string who = match[1].str();
    if (text.find('!') != std::string::npos)
    {
        m_denied.insert(who);
    }
    else if (std::regex_match(text, everything))
    {
        m_full.insert(who);
    }
    else
    {
        m_unclear.insert(who);
    }
}

SudoRules::May SudoRules::of(const std::string& subject) const
{
    if (m_denied.contains(subject))
    {
        return May::Unclear;
    }

    if (m_full.contains(subject))
    {
        return May::Yes;
    }

    return m_unclear.contains(subject) ? May::Unclear : May::No;
}

} // namespace updraft::agent
