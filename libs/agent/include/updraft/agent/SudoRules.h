#pragma once
// Who may run everything as root, by /etc/sudoers and what it includes. Only plain rules for everything are understood; whom any other
// rule is about is unclear, never "no": a rule for one program may well lead to a root shell.

#include "updraft/agent/Export.h"

#include <set>
#include <string>
#include <string_view>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT SudoRules
{
public:
    enum class May
    {
        Yes,
        No,
        Unclear
    };
    static SudoRules load(const std::string& root); // "" or a fake tree
    static SudoRules parse(std::string_view text);  // one file; what it includes is not followed

    May user(const std::string& name) const { return of(name); }

    May group(const std::string& name) const { return of("%" + name); }

    bool allUnclear() const { return m_allUnclear; } // a rule could be about anybody

private:
    void file(const std::string& root, const std::string& path, int depth);
    void line(const std::string& root, std::string_view text, int depth);
    void rule(const std::string& text);
    May of(const std::string& subject) const;
    std::set<std::string> m_full, m_unclear, m_denied; // "anna", "%sudo"
    bool m_allUnclear = false;
};

} // namespace updraft::agent
