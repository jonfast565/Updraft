#include "updraft/legacy/Programs.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;

bool Programs::ofWindows(std::string_view file)
{
    static constexpr std::string_view kTheirs[] =
    {
        "updraft", "updraft9x", "updraft3", "updraftnt", "updinput", "kernel32", "msgsrv32", "mprexe", "mmtask",
        "explorer", "progman", "systray", "taskman", "spool32", "rpcss", "ddhelp", "pstores", "winmgmt", "stmgr",
        "wmiexe", "system", "system idle process", "smss", "csrss", "winlogon", "wininit", "services", "lsass", "lsm",
        "svchost", "spoolsv", "nddeagnt", "userinit", "dwm", "taskhost", "taskhostex", "sihost", "conhost", "ntvdm",
        "wowexec"
    };

    std::string name = Text::lower(std::string(
        file.substr(file.find_last_of("\\/") == std::string_view::npos ? 0 : file.find_last_of("\\/") + 1)));

    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos)
    {
        name.resize(dot);
    }

    return name.empty() || std::find(std::begin(kTheirs), std::end(kTheirs), name) != std::end(kTheirs);
}

void Running::fill(std::optional<std::vector<Program>> all)
{
    m_failed = !all;
    m_known = m_known || all;
    m_all = std::move(all).value_or(std::vector<Program>());
    const auto before = [](const Program& a, const Program& b)
    {
        if (a.service != b.service)
        {
            return b.service;
        }

        const std::string x = Text::lower(a.name), y = Text::lower(b.name);
        return x != y ? x < y : a.id < b.id;
    };

    std::sort(m_all.begin(), m_all.end(), before);
    const auto there = [this](const std::string& id)
    {
        return std::any_of(m_all.begin(), m_all.end(),
                           [&](const Program& p)
                           {
                               return p.id == id;
                           });
    };

    if (!there(m_asked))
    {
        m_asked.clear();
    }

    if (!there(m_chosen))
    {
        m_chosen.clear();
        m_trouble.clear();
    }
}

void Running::seek(const std::string& text)
{
    m_sought = Text::trimmed(text);

    if (!chosen())
    {
        m_chosen.clear();
    }
}

std::vector<const Program*> Running::shown() const
{
    std::vector<const Program*> out;

    for (const Program& p : m_all)
    {
        if (Shelf::has(p.name + "\n" + p.window, m_sought))
        {
            out.push_back(&p);
        }
    }

    return out;
}

int Running::row() const
{
    const auto all = shown();
    const auto it = std::find_if(all.begin(), all.end(),
                                 [this](const Program* p)
                                 {
                                     return p->id == m_chosen;
                                 });
    return it == all.end() ? -1 : int(it - all.begin());
}

const Program* Running::chosen() const
{
    const int at = row();
    return at < 0 ? nullptr : shown()[std::size_t(at)];
}

void Running::choose(int row)
{
    const auto all = shown();
    const std::string id = row >= 0 && row < int(all.size()) ? all[std::size_t(row)]->id : std::string();

    if (id != m_chosen)
    {
        m_trouble.clear();
    }

    m_chosen = id;
}

bool Running::canEnd() const
{
    const Program* p = chosen();
    return p && p->fixed.empty() && (p->service || p->asks || p->force);
}

bool Running::forces() const
{
    const Program* p = chosen();
    return canEnd() && !p->service && p->force && (!p->asks || asked());
}

bool Running::end(Programs& programs)
{
    if (!canEnd())
    {
        return false;
    }

    const Program p = *chosen();
    m_trouble = programs.end(p, forces());

    if (m_trouble.empty() && !p.service)
    {
        m_asked = p.id;
    }

    return m_trouble.empty();
}

std::string Running::nothing() const
{
    if (m_failed)
    {
        return "The list cannot be read now.";
    }

    if (!m_known)
    {
        return "Looking...";
    }

    return m_all.empty() ? "No programs are running." : "Nothing matches.";
}

std::string Running::size(std::int64_t bytes)
{
    if (bytes < 0)
    {
        return "-";
    }

    const std::int64_t tenths = bytes * 10 / (1024 * 1024);

    if (tenths < 10)
    {
        return std::to_string((bytes + 1023) / 1024) + " KB";
    }

    return std::to_string(tenths / 10) + (tenths < 1000 ? "." + std::to_string(tenths % 10) : std::string()) + " MB";
}

} // namespace updraft::legacy
