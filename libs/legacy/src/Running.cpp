#include "updraft/legacy/Running.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Program.h"
#include "updraft/legacy/Programs.h"
#include "updraft/legacy/Shelf.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Text;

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

        const std::string lower = Text::lower(a.name);
        const std::string text = Text::lower(b.name);

        return lower != text ? lower < text : a.id < b.id;
    };

    std::sort(m_all.begin(), m_all.end(), before);

    const auto there = [this](const std::string& id)
    {
        const auto hasId = [&](const Program& p)
        {
            return p.id == id;
        };

        return std::any_of(m_all.begin(), m_all.end(), hasId);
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

    const auto hasId = [this](const Program* p)
    {
        return p->id == m_chosen;
    };

    const auto it = std::find_if(all.begin(), all.end(), hasId);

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
    const Program* program = chosen();

    return program && program->fixed.empty() && (program->service || program->asks || program->force);
}

bool Running::forces() const
{
    const Program* program = chosen();

    return canEnd() && !program->service && program->force && (!program->asks || asked());
}

bool Running::end(Programs& programs)
{
    if (!canEnd())
    {
        return false;
    }

    const Program program = *chosen();

    m_trouble = programs.end(program, forces());

    if (m_trouble.empty() && !program.service)
    {
        m_asked = program.id;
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
