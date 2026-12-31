// +--------------------------------------------------------------------------------------------------+
// | File:        SudoRules.h                                                                         |
// | Description: Reads the sudoers files to tell who may run everything as root, or says that it is  |
// |              unclear.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Who may run everything as root, by /etc/sudoers and what it includes. Only plain rules for everything are understood;
// whom any other rule is about is unclear, never "no": a rule for one program may well lead to a root shell.

#include "updraft/machine_care/Export.h"

#include <set>
#include <string>
#include <string_view>

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT SudoRules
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
    static bool startsWord(const std::string& s, std::string_view word);
    static std::string withoutComment(const std::string& s);

    void file(const std::string& root, const std::string& path, int depth);
    void folder(const std::string& root, const std::string& path, int depth);
    void line(const std::string& root, std::string_view text, int depth);
    void rule(const std::string& text);
    May of(const std::string& subject) const;
    // "anna", "%sudo"
    std::set<std::string> m_full;
    std::set<std::string> m_unclear;
    std::set<std::string> m_denied;
    bool m_allUnclear = false;
};

} // namespace updraft::agent
