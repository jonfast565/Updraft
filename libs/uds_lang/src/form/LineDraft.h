// +--------------------------------------------------------------------------------------------------+
// | File:        LineDraft.h                                                                         |
// | Description: Lines as they are going to be; the ones nobody touched are not in it.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptLine.h"
#include "updraft/uds/FormSource.h"

#include <map>
#include <string>
#include <vector>

namespace updraft::uds
{

// Lines as they are going to be; the ones nobody touched are not in it.
class LineDraft
{
public:
    explicit LineDraft(const std::vector<ScriptLine>& lines)
        : m_lines(lines)
    {}

    std::vector<std::string>& at(int line)
    {
        const auto [it, fresh] = m_changed.try_emplace(line);

        if (fresh)
        {
            it->second = { ScriptLine::utf8(m_lines[std::size_t(line) - 1].raw) };
        }

        return it->second;
    }

    bool changed(int line) const { return m_changed.contains(line); }

    std::vector<std::string> now(int line) const
    {
        const auto it = m_changed.find(line);

        return it == m_changed.end() ? std::vector<std::string>{ ScriptLine::utf8(m_lines[std::size_t(line) - 1].raw) }
                                     : it->second;
    }

    void remove(int line) { at(line).clear(); }

    void insertBefore(int line, const std::string& text)
    {
        auto& one = at(line);

        one.insert(one.begin(), text);
    }

    void insertAfter(int line, const std::string& text) { at(line).push_back(text); }

    FormSource::Change done() const
    {
        FormSource::Change change;

        for (const auto& [line, lines] : m_changed)
        {
            change.edits.push_back({ line, lines });
        }

        return change;
    }

private:
    const std::vector<ScriptLine>& m_lines;
    std::map<int, std::vector<std::string>> m_changed;
};

} // namespace updraft::uds
