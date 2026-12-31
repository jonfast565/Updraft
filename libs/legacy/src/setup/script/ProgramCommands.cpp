#include "ProgramCommands.h"

#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <cstdint>

namespace updraft::legacy
{

using base::Text;

CommandGroup::Commands ProgramCommands::commands()
{
    return
    {
        { "Exec", { by(this, &ProgramCommands::exec), {}, 0 } },
        { "ExecWait", { by(this, &ProgramCommands::execWait), { 1 }, 0 } },
        { "CreateShortcut", { by(this, &ProgramCommands::shortcut), {}, 2 } },
    };
}

std::string ProgramCommands::start(const ScriptCall& c, bool wait, int* code)
{
    const auto line = base::Text::splitCommand(c.a[0]);

    if (line.empty())
    {
        return "there is no program";
    }

    RunRequest request;
    const bool alone = line[0].find_first_of("/\\") == std::string::npos;
    request.file = alone ? m_ground.computer.find(line[0]) : m_ground.native(m_state.path(line[0]));

    if (request.file.empty())
    {
        return line[0] + " is not on this computer";
    }

    for (std::size_t i = 1; i < line.size(); ++i)
    {
        const std::string text = m_state.nativePaths(line[i]);

        request.args.push_back(m_ground.host.paths().style() == Paths::Style::Posix
                                   ? text
                                   : Charset::fromUtf8(text, m_ground.host.charset()));
    }

    std::int64_t ms = 0;

    request.timeoutSeconds = Text::toInt64(c.flag("timeout"), &ms) && ms > 0
                                 ? int(std::min<std::int64_t>(ms / 1000 + 1, m_seconds))
                                 : std::min(600, m_seconds);
    request.attended = !wait;
    request.folder = m_work;

    if (m_files.isFolder(m_state.var("OUTDIR")))
    {
        request.startIn = m_ground.native(m_state.var("OUTDIR"));
    }

    const RunResult done = m_ground.host.runInstalled(request);

    if (done.end == RunResult::End::TimedOut)
    {
        return line[0] + " did not finish in " + std::to_string(request.timeoutSeconds) + " s";
    }

    if (done.end == RunResult::End::NotStarted || (wait && done.end == RunResult::End::Unknown))
    {
        return done.error.empty() ? line[0] + " could not be started" : done.error;
    }

    *code = done.exitCode;

    return {};
}

std::string ProgramCommands::exec(const ScriptCall& c)
{
    int code = 0;

    return start(c, false, &code);
}

std::string ProgramCommands::execWait(const ScriptCall& c)
{
    int code = 0;

    if (const std::string why = start(c, true, &code); !why.empty())
    {
        return why;
    }

    if (!c.arg(1).empty())
    {
        m_state.set(c.a[1], std::to_string(code));
    }

    return c.arg(1).empty() && code != 0 ? c.a[0] + " ended with code " + std::to_string(code) : std::string();
}

std::string ProgramCommands::shortcut(const ScriptCall& c)
{
    if (!m_ground.computer.shortcuts())
    {
        return {}; // the program is there, only without a shortcut
    }

    Shortcut shortcut
    {
        m_state.path(c.a[0]),
        m_state.path(c.a[1]),
        m_state.nativePaths(uds::Strings::windowsCommand(c.arg(2))),
        c.flag("icon"),
        c.flag("desc"),
        c.flag("workdir"),
        base::Text::splitCommand(c.arg(2))
    };

    if (hasControl(shortcut))
    {
        return "it holds a control character";
    }

    const std::string ending = m_ground.computer.shortcutEnding(m_ground.native(shortcut.target));
    if (Paths::extension(shortcut.path) != ending)
    {
        shortcut.path += ending;
    }

    if (shortcut.path == shortcut.target)
    {
        return {}; // installed right there already
    }

    if (const std::string why = m_ground.impossible(Ground::nameOf(shortcut.path)); !why.empty())
    {
        return Ground::nameOf(shortcut.path) + " " + why;
    }

    if (const std::string why = m_files.folder(Ground::folderOf(shortcut.path)); !why.empty())
    {
        return why;
    }

    std::string why;

    if (!m_files.makeRoom(shortcut.path, &why))
    {
        return why;
    }

    const std::string shown = shortcut.path;

    for (std::string* needed : { &shortcut.path, &shortcut.target })
    {
        *needed = m_ground.native(*needed);
    }

    for (std::string* optional : { &shortcut.icon, &shortcut.folder })
    {
        *optional = optional->empty() ? *optional : m_ground.native(m_state.path(*optional));
    }

    if (why = m_ground.safe(shown) ? m_ground.computer.makeShortcut(shortcut) : "cannot write " + shown; why.empty())
    {
        m_files.note("link", shown);
    }

    return why;
}

bool ProgramCommands::hasControl(const Shortcut& shortcut)
{
    const auto isControl = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20;
    };

    for (const std::string* text :
    {
        &shortcut.path, &shortcut.target, &shortcut.arguments, &shortcut.icon, &shortcut.description, &shortcut.folder
    })
    {
        if (std::any_of(text->begin(), text->end(), isControl))
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::legacy
