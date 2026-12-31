#include "updraft/machine_facts/SystemHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <algorithm>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;
using uds::Files;

namespace
{

constexpr std::int64_t kMostText = 256 * 1024;
constexpr const char* kSystemctl = "/usr/bin/systemctl";

}

bool SystemHost::has(const std::string& path) const
{
    return Fs::existsAny(m_root + path);
}

std::optional<std::string> SystemHost::ask(const std::string& program, const Args& args) const
{
    const auto result = m_exec(program, args);

    return result.ok() ? std::optional(result.output) : std::nullopt;
}

std::string SystemHost::tell(const std::string& program, const Args& args) const
{
    const auto result = m_exec(program, args);

    if (result.ok())
    {
        return {};
    }

    const std::string said = Text::trimmed(Text::sanitizeUtf8(result.output));

    return !result.started   ? "no-tool"
           : result.timedOut ? "timeout"
           : said.empty()    ? "failed"
                             : Text::leftUtf16(Text::replaceAll(said, "\n", " "), 200);
}

Json SystemHost::text(const std::string& path, std::string* why) const
{
    std::string out;

    if (!has(path))
    {
        return {};
    }

    if (!Files::readFileLimited(m_root + path, kMostText, &out, why))
    {
        if (why->empty())
        {
            *why = "failed";
        }

        return {};
    }

    return out;
}

std::string SystemHost::write(const std::string& path, const Json& text) const
{
    const std::string file = m_root + path;

    if (text.isNull())
    {
        return !has(path) || Files::removeFileOrLink(file) ? "" : "cannot remove " + path;
    }

    std::string why;
    Files::Rights rights;

    if (has(path) && !Files::rightsOf(file, &rights, &why))
    {
        return why;
    }

    return Files::ensureParent(file, &why) && Files::replaceFile(file, text.asString(), rights, &why) ? "" : why;
}

std::vector<std::string> SystemHost::list(const std::string& folder) const
{
    bool ok = false;

    if (!Files::isDir(m_root + folder))
    {
        return {};
    }

    auto names = Files::list(m_root + folder, &ok);

    const auto matches = [&](const std::string& n)
    {
        return Files::isDir(m_root + folder + "/" + n);
    };

    std::erase_if(names, matches);
    std::ranges::sort(names);
    return names;
}

bool SystemHost::unitOn(const std::string& unit) const
{
    const auto said = ask(kSystemctl, { "is-enabled", unit });

    return said && Text::trimmed(*said) == "enabled";
}

std::string SystemHost::setUnit(const std::string& unit, bool on) const
{
    return tell(kSystemctl, { on ? "enable" : "disable", "--now", "--no-ask-password", unit });
}

} // namespace updraft::agent
