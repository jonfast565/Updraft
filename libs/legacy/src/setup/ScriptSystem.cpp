// The commands that deal with variables, programs, the registry and the system.
#include "Script.h"

#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Checked;
using base::Text;

std::string Script::strCpy(const Call& c)
{
    set(c.a[0], c.a[1]);
    return {};
}

std::string Script::nothing(const Call&)
{
    return {};
}

std::string Script::sleep(const Call& c)
{
    std::int64_t ms = 0;

    if (!Text::toInt64(c.a[0], &ms) || ms < 0 || ms > 600000)
    {
        return "0 to 600000 milliseconds, not " + c.a[0];
    }

    m_ground.computer.wait(int(ms));
    return {};
}

std::string Script::strCmp(const Call& c)
{
    std::int64_t to = 0;
    if (Text::toInt64(c.arg(c.a[0] == c.a[1] ? 2 : 3), &to))
    {
        m_jump = int(to);
    }

    return {};
}

std::string Script::intOp(const Call& c)
{
    std::int64_t x = 0, y = 0, r = 0;

    if (!Text::toInt64(Text::trimmed(c.a[1]), &x) || !Text::toInt64(Text::trimmed(c.a[3]), &y))
    {
        return "'" + c.a[1] + "' and '" + c.a[3] + "' must be whole numbers";
    }

    const std::string& op = c.a[2];

    if ((op == "/" || op == "%") && y == 0)
    {
        return "division by zero";
    }

    bool ok = !(y == -1 && x == Checked::kMin);

    if (op == "+")
    {
        ok = Checked::add(x, y, &r);
    }
    else if (op == "-")
    {
        ok = Checked::sub(x, y, &r);
    }
    else if (op == "*")
    {
        ok = Checked::mul(x, y, &r);
    }
    else if (op != "/" && op != "%")
    {
        return "unknown operator '" + op + "'";
    }
    else if (ok)
    {
        r = op == "/" ? x / y : x % y;
    }

    if (!ok)
    {
        return "the number is too large";
    }

    set(c.a[0], std::to_string(r));
    return {};
}

// Nobody is asked: the answer the script gives for a silent run.
std::string Script::messageBox(const Call& c)
{
    for (std::size_t i = 2; i + 1 < c.a.size(); i += 2)
    {
        std::int64_t to = 0;
        if (Text::equalsIgnoreCase(c.a[i], c.flag("sd")) && Text::toInt64(c.a[i + 1], &to))
        {
            m_jump = int(to);
            break;
        }
    }

    return {};
}

// ---------- programs ----------

std::vector<std::string> Script::words(const std::string& command)
{
    return Text::splitCommand(command);
}

std::string Script::nativePaths(std::string text) const
{
    for (const std::string& name : m_folderVars)
    {
        if (const std::string v = var(name); v.size() > 3)
        {
            text = Text::replaceAll(text, v, m_ground.written(v));
        }
    }

    return text;
}

std::string Script::start(const Call& c, bool wait, int* code)
{
    const auto line = words(c.a[0]);

    if (line.empty())
    {
        return "there is no program";
    }

    RunRequest r;
    const bool alone = line[0].find_first_of("/\\") == std::string::npos;
    r.file = alone ? m_ground.computer.find(line[0]) : m_ground.native(path(line[0]));

    if (r.file.empty())
    {
        return line[0] + " is not on this computer";
    }

    for (std::size_t i = 1; i < line.size(); ++i)
    {
        const std::string a = nativePaths(line[i]);
        r.args.push_back(
            m_ground.host.paths().style() == Paths::Style::Posix ? a : Charset::fromUtf8(a, m_ground.host.charset()));
    }

    std::int64_t ms = 0;
    r.timeoutSeconds = Text::toInt64(c.flag("timeout"), &ms) && ms > 0
                           ? int(std::min<std::int64_t>(ms / 1000 + 1, m_seconds))
                           : std::min(600, m_seconds);
    r.attended = !wait;
    r.folder = m_work;

    if (isFolder(var("OUTDIR")))
    {
        r.startIn = m_ground.native(var("OUTDIR"));
    }

    const RunResult done = m_ground.host.runInstalled(r);

    if (done.end == RunResult::End::TimedOut)
    {
        return line[0] + " did not finish in " + std::to_string(r.timeoutSeconds) + " s";
    }

    if (done.end == RunResult::End::NotStarted || (wait && done.end == RunResult::End::Unknown))
    {
        return done.error.empty() ? line[0] + " could not be started" : done.error;
    }

    *code = done.exitCode;
    return {};
}

std::string Script::exec(const Call& c)
{
    int code = 0;
    return start(c, false, &code);
}

std::string Script::execWait(const Call& c)
{
    int code = 0;

    if (const std::string why = start(c, true, &code); !why.empty())
    {
        return why;
    }

    if (!c.arg(1).empty())
    {
        set(c.a[1], std::to_string(code));
    }

    return c.arg(1).empty() && code != 0 ? c.a[0] + " ended with code " + std::to_string(code) : std::string();
}

std::string Script::readEnv(const Call& c)
{
    const auto v = m_ground.computer.variable(c.a[1]);
    result(c.a[0], v ? std::optional<std::string>(Charset::toUtf8(*v, m_ground.host.charset())) : std::nullopt);
    return {};
}

// ---------- registry ----------

std::string Script::writeValue(const std::string& key, const std::string& name, const RegValue& value)
{
    Registry* r = m_ground.computer.registry();

    if (!r)
    {
        return "this system has no registry";
    }

    if (key.empty())
    {
        return "that is no registry key";
    }

    base::Json::Array undo;

    for (std::string k = key; k.find('\\') != std::string::npos && !r->exists(k); k.resize(k.rfind('\\')))
    {
        undo.insert(undo.begin(), Journal::key(k, false));
    }

    undo.push_back(Journal::value(key, name, r->read(key, name)));

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    if (!r->write(key, name, value))
    {
        return "cannot write " + key;
    }

    note("reg", key, name);
    return {};
}

std::string Script::writeText(const Call& c)
{
    return writeValue(Registry::key(c.a[0], c.a[1]), c.a[2],
                      RegValue::text(Charset::fromUtf8(nativePaths(c.a[3]), m_ground.host.charset())));
}

std::string Script::writeExpand(const Call& c)
{
    return writeValue(Registry::key(c.a[0], c.a[1]), c.a[2],
                      RegValue::text(Charset::fromUtf8(nativePaths(c.a[3]), m_ground.host.charset()), true));
}

std::string Script::number(const Call& c, std::uint64_t max, bool wide)
{
    std::uint64_t n = 0;

    if (!Text::toUInt64(c.a[3], &n) || n > max)
    {
        return "'" + c.a[3] + "' is no number that fits";
    }

    return writeValue(Registry::key(c.a[0], c.a[1]), c.a[2], RegValue::number(n, wide));
}

std::string Script::writeDword(const Call& c)
{
    return number(c, 0xffffffffu, false);
}

std::string Script::writeQword(const Call& c)
{
    return number(c, ~std::uint64_t(0), true);
}

std::string Script::readReg(const Call& c)
{
    const Registry* r = m_ground.computer.registry();
    const std::string key = Registry::key(c.a[1], c.a[2]);

    if (!r || key.empty())
    {
        return "that is no registry key";
    }

    const auto v = r->read(key, c.a[3]);
    result(c.a[0], v ? std::optional<std::string>(Charset::toUtf8(v->shown(), m_ground.host.charset())) : std::nullopt);
    return {};
}

std::string Script::deleteValue(const Call& c)
{
    Registry* r = m_ground.computer.registry();
    const std::string key = Registry::key(c.a[0], c.a[1]);

    if (!r || key.empty())
    {
        return "that is no registry key";
    }

    const auto before = r->read(key, c.a[2]);
    std::string why;

    if (!before)
    {
        return {};
    }

    if (!m_journal.record({ Journal::value(key, c.a[2], before) }, &why))
    {
        return why;
    }

    return r->remove(key, c.a[2]) ? std::string() : "cannot change " + key;
}

std::string Script::deleteKey(const Call& c)
{
    Registry* r = m_ground.computer.registry();
    const std::string top = Registry::key(c.a[0], c.a[1]);

    if (!r || top.find('\\') == std::string::npos)
    {
        return "that is no registry key";
    }

    if (!r->exists(top))
    {
        return {};
    }

    std::vector<std::string> keys{ top };

    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        for (const std::string& sub : r->keys(keys[i]))
        {
            keys.push_back(keys[i] + "\\" + sub);
        }
    }

    base::Json::Array undo; // undone from the end: the keys, then their values

    for (const std::string& k : keys)
    {
        for (const std::string& n : r->names(k))
        {
            undo.push_back(Journal::value(k, n, r->read(k, n)));
        }
    }

    for (auto k = keys.rbegin(); k != keys.rend(); ++k)
    {
        undo.push_back(Journal::key(*k, true));
    }

    std::string why;
    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    for (auto k = keys.rbegin(); k != keys.rend(); ++k)
    {
        for (const std::string& n : r->names(*k))
        {
            r->remove(*k, n);
        }

        if (!r->removeKey(*k))
        {
            return "cannot remove " + *k;
        }
    }

    return {};
}

// ---------- the system ----------

std::string Script::shortcut(const Call& c)
{
    if (!m_ground.computer.shortcuts())
    {
        return {}; // the program is there, only without a shortcut
    }

    Shortcut s
    {
        path(c.a[0]),
        path(c.a[1]),
        nativePaths(uds::Strings::windowsCommand(c.arg(2))),
        c.flag("icon"),
        c.flag("desc"),
        c.flag("workdir"),
        words(c.arg(2))
    };

    for (const std::string* v : { &s.path, &s.target, &s.arguments, &s.icon, &s.description, &s.folder })
    {
        if (std::any_of(v->begin(), v->end(),
                        [](char ch)
                        {
                            return static_cast<unsigned char>(ch) < 0x20;
                        }))
        {
            return "it holds a control character";
        }
    }

    const std::string ending = m_ground.computer.shortcutEnding(m_ground.native(s.target));
    if (Paths::extension(s.path) != ending)
    {
        s.path += ending;
    }

    if (s.path == s.target)
    {
        return {}; // installed right there already
    }

    if (const std::string why = m_ground.impossible(Ground::nameOf(s.path)); !why.empty())
    {
        return Ground::nameOf(s.path) + " " + why;
    }

    if (const std::string why = folder(Ground::folderOf(s.path)); !why.empty())
    {
        return why;
    }

    base::Json::Array undo;
    std::map<std::string, std::string> backups;
    std::string why;

    if (m_ground.there(s.path))
    {
        takesAway(s.path, &undo, &backups);
    }
    else
    {
        undo.push_back(Journal::removeFile(s.path));
    }

    if (!m_journal.record(std::move(undo), &why))
    {
        return why;
    }

    if (!backups.empty() && !m_ground.move(s.path, backups.begin()->second))
    {
        return "cannot replace " + s.path;
    }

    const std::string shown = s.path;

    for (std::string* p : { &s.path, &s.target })
    {
        *p = m_ground.native(*p);
    }

    for (std::string* p : { &s.icon, &s.folder })
    {
        *p = p->empty() ? *p : m_ground.native(path(*p));
    }

    if (why = m_ground.safe(shown) ? m_ground.computer.makeShortcut(s) : "cannot write " + shown; why.empty())
    {
        note("link", shown);
    }

    return why;
}

std::string Script::uninstallEntry(const Call& c)
{
    if (!m_ground.computer.registry())
    {
        return {}; // a Mac has no list of programs
    }

    const std::string key = std::string(c.has("machine") ? "HKLM" : "HKCU") +
                            "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + c.a[0];
    const auto put = [&](const char* name, const std::string& text)
    {
        return writeValue(key, name, RegValue::text(Charset::fromUtf8(nativePaths(text), m_ground.host.charset())));
    };

    const std::pair<const char*, std::string> all[] =
    {
        {
            "DisplayName",
            c.a[1]
        },
        {
            "DisplayVersion",
            c.a[2]
        },
        {
            "Publisher",
            c.a[3]
        },
        {
            "UninstallString",
            uds::Strings::windowsCommand(c.a[4])
        },
        {
            "InstallLocation",
            var("OUTDIR")
        }
    };

    for (const auto& [name, text] : all)
    {
        if (const std::string why = put(name, text); !why.empty())
        {
            return why;
        }
    }

    return c.flag("icon").empty() ? std::string() : put("DisplayIcon", path(c.flag("icon")));
}

std::string Script::rebootRequired(const Call&)
{
    set("REBOOT_REQUIRED", "1");
    return {};
}

std::string Script::osVersion(const Call& c)
{
    set(c.a[0], m_ground.computer.systemVersion());
    return {};
}

std::string Script::isAdmin(const Call& c)
{
    set(c.a[0], m_ground.computer.administrator() ? "1" : "0");
    return {};
}

std::string Script::diskSpace(const Call& c)
{
    const std::int64_t free = m_ground.computer.freeBytes(m_ground.native(path(c.a[1])));

    if (free < 0)
    {
        return "cannot tell how much is free on " + c.a[1];
    }

    set(c.a[0], std::to_string(free / (1024 * 1024)));
    return {};
}

} // namespace updraft::legacy
