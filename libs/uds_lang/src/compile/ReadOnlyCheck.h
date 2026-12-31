// +--------------------------------------------------------------------------------------------------+
// | File:        ReadOnlyCheck.h                                                                     |
// | Description: A validate function runs before anything is journaled, so it may only read and      |
// |              compare: no op that changes the system (nothing could undo it), no MessageBox (the  |
// |              wizard calls it on the GUI thread), no Quit.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScriptUnit.h"
#include "updraft/uds/Instr.h"

#include <set>
#include <vector>

namespace updraft::uds
{

// A validate function runs before anything is journaled, so it may only read and compare: no op that changes the
// system (nothing could undo it), no MessageBox (the wizard calls it on the GUI thread), no Quit.
class ReadOnlyCheck
{
public:
    explicit ReadOnlyCheck(ScriptUnit& unit)
        : m_unit(unit)
    {}

    void run(const ScriptUnit::ValidatorUse& use);

private:
    // The first command of a function, or of one it calls, that does more than read and compare; null: there is none.
    const Instr* firstForbidden(int function) const;

    // The same in one function's own code; notes the functions it calls that were not seen yet.
    static const Instr* firstForbidden(const std::vector<Instr>& code, std::set<int>* seen, std::vector<int>* todo);

    static bool onlyReads(const Instr& in);

    ScriptUnit& m_unit;
};

} // namespace updraft::uds
