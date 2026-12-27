#include "updraft/agent/SystemHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;
using uds::Files;

namespace
{

constexpr std::int64_t kMostText = 256 * 1024;
constexpr const char *kSystemctl = "/usr/bin/systemctl", *kDefaults = "/usr/bin/defaults";

}

bool SystemHost::has(const std::string& path) const
{
    return Fs::existsAny(m_root + path);
}

std::optional<std::string> SystemHost::ask(const std::string& program, const Args& args) const
{
    const auto o = m_exec(program, args);
    return o.ok() ? std::optional(o.output) : std::nullopt;
}

std::string SystemHost::tell(const std::string& program, const Args& args) const
{
    const auto o = m_exec(program, args);

    if (o.ok())
    {
        return {};
    }

    const std::string said = Text::trimmed(Text::sanitizeUtf8(o.output));
    return !o.started     ? "no-tool"
           : o.timedOut   ? "timeout"
           : said.empty() ? "failed"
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
    std::erase_if(names,
                  [&](const std::string& n)
                  {
                      return Files::isDir(m_root + folder + "/" + n);
                  });
    std::sort(names.begin(), names.end());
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

// ---- key=value -------------------------------------------------------------------------------------------------------------------------

namespace
{

std::string groupIn(const std::string& line)
{
    return line.size() > 2 && line.front() == '[' && line.back() == ']' ? line.substr(1, line.size() - 2)
                                                                        : std::string();
}

bool remark(const std::string& line)
{
    return line.empty() || line[0] == '#' || line[0] == ';';
}

}

IniText::Groups IniText::read(const std::string& text)
{
    Groups all;

    std::string group;
    for (const std::string& raw : Text::split(text, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::size_t eq = line.find('=');

        if (remark(line))
        {
            continue;
        }

        if (const std::string name = groupIn(line); !name.empty())
        {
            group = name;
        }
        else if (eq != std::string::npos)
        {
            all[group][Text::trimmed(line.substr(0, eq))] = Text::trimmed(line.substr(eq + 1));
        }
    }

    return all;
}

std::string IniText::with(const std::string& text, const std::string& group, const std::string& key,
                          const std::string& value)
{
    std::vector<std::string> out;
    std::string now;
    const std::string line = key + "=" + value;
    bool done = false;
    auto lines = Text::split(text, '\n');

    while (!lines.empty() && Text::trimmed(lines.back()).empty())
    {
        lines.pop_back();
    }

    for (const std::string& raw : lines)
    {
        const std::string one = Text::trimmed(raw);

        if (const std::string name = remark(one) ? "" : groupIn(one); !name.empty())
        {
            now = name;
        }

        const std::size_t eq = one.find('=');
        const bool same =
            now == group && !remark(one) && eq != std::string::npos && Text::trimmed(one.substr(0, eq)) == key;

        if (!same)
        {
            out.push_back(raw);
        }

        if (!done && now == group && (same || groupIn(one) == group))
        {
            out.push_back(line);
            done = true;
        }
    }

    if (!done)
    {
        out.push_back("[" + group + "]");
        out.push_back(line);
    }

    return Text::join(out, "\n") + "\n";
}

// ---- preferences of a Mac ---------------------------------------------------------------------------------------------------------------

// "There is no such value" in the words of macOS up to 26, and of 27. Everything else is a failure, and what is there stays unknown.
bool MacPreferences::saysNone(const std::string& said)
{
    return Text::contains(said, "does not exist") || Text::contains(said, "Could not find key '") ||
           (Text::contains(said, "Error: Domain '") && Text::contains(said, "' not found"));
}

MacPreferences::Value MacPreferences::get(const std::string& file, const std::string& key) const
{
    const std::string path = "/Library/Preferences/" + file;
    const auto kind = m_host.exec()(kDefaults, { "read-type", path, key });

    if (!kind.started || kind.timedOut || kind.cancelled)
    {
        return { false, {} };
    }

    if (!kind.ok())
    {
        return { saysNone(kind.output), {} };
    }

    const auto value = m_host.ask(kDefaults, { "read", path, key });

    if (!value)
    {
        return { false, {} };
    }

    const std::string type = Text::trimmed(Text::replaceAll(kind.output, "Type is ", ""));
    return
    {
        true,
        Json().set("type", type).set("value", value->ends_with('\n') ? value->substr(0, value->size() - 1) : *value)
    };
}

std::string MacPreferences::set(const std::string& file, const std::string& key, const Json& value) const
{
    const std::string path = "/Library/Preferences/" + file, type = value["type"].asString(),
                      text = value["value"].asString();

    if (value.isNull())
    {
        return get(file, key).now.isNull() ? "" : m_host.tell(kDefaults, { "delete", path, key });
    }

    static const std::map<std::string, std::string> flags
    {
        {
            "string",
            "-string"
        },
        {
            "integer",
            "-int"
        },
        {
            "float",
            "-float"
        },
        {
            "boolean",
            "-bool"
        }
    };

    const auto flag = flags.find(type);

    if (flag == flags.end())
    {
        return "other-kind";
    }

    return m_host.tell(
        kDefaults, { "write", path, key, flag->second, type == "boolean" ? (text == "1" ? "true" : "false") : text });
}

bool MacPreferences::managed(const std::string& file, const std::string& key) const
{
    const std::string path = "/Library/Managed Preferences/" + file;
    return m_host.has(path + ".plist") && m_host.exec()(kDefaults, { "read", path, key }).ok();
}

// ---- the registry -----------------------------------------------------------------------------------------------------------------------

Json WindowsHost::get(const std::string& key, const std::string& name) const
{
    uds::RegValue v;
    const std::string full = "HKLM\\" + key;

    if (registry->get(full, name, &v))
    {
        return Json().set("type", v.type).set("data", v.data);
    }

    return Json().set("none", registry->keyExists(full));
}

std::string WindowsHost::put(const std::string& key, const std::string& name, const Json& value) const
{
    std::string why;
    const std::string full = "HKLM\\" + key;

    if (!value.contains("none"))
    {
        return registry->set(full, name, { value["type"].asString(), value["data"].asString() }, &why) ? ""
               : why.empty()                                                                           ? "failed"
                                                                                                       : why;
    }

    if (!get(key, name).contains("none") && !registry->removeValue(full, name, &why))
    {
        return why.empty() ? "failed" : why;
    }

    if (!value["none"].asBool())
    {
        registry->removeKeyIfEmpty(full); // the key came with the value
    }

    return {};
}

std::optional<std::int64_t> WindowsHost::number(const std::string& key, const std::string& name) const
{
    std::int64_t n = 0;
    const Json v = get(key, name);
    return v["type"].asString() == "dword" && Text::toInt64(v["data"].asString(), &n) ? std::optional(n) : std::nullopt;
}

} // namespace updraft::agent
