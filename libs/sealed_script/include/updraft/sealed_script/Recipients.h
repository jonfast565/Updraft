// +--------------------------------------------------------------------------------------------------+
// | File:        Recipients.h                                                                        |
// | Description: The machines a target means right now, and which of them a script can be sealed to: |
// |              those whose key somebody vouched for, or that joined with this person's own code.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/sealed_script/Export.h"
#include "updraft/sealed_script/ScriptSealer.h"

#include <string>
#include <vector>

namespace updraft::sealed_script
{

// The machines a target means right now, and which of them a script can be sealed to: those whose key somebody vouched
// for, or that joined with this person's own code. Groups and "everyone" become a list: a machine that joins later
// could not read it.
class UPDRAFT_SEALED_SCRIPT_EXPORT Recipients
{
public:
    struct Machine
    {
        std::string id;
        std::string name;
        std::string key;
    };

    std::vector<Machine> ready;
    std::vector<std::string> open;   // names: nobody vouched for their key
    std::vector<std::string> out;    // not in the fleet, or shut out
    std::vector<std::string> broken; // another key than the one vouched for
    std::vector<std::string>
        renamed; // chosen one by one, by a name nobody vouched for: the server could have swapped it with another's

    // `machines`: the "machines" of GET /admin/machines; `enrolled`: of GET /admin/enrollment, checked here
    // (keys::MachineDesk).
    static Recipients of(const base::Json& machines, const fleet::CommandTarget& target,
                         const std::vector<certs::EnrolledMachine>& enrolled);

    int left() const { return int(open.size() + out.size() + broken.size() + renamed.size()); } // that can't be sent it

    // Why nothing is sent; "" = it may. `leaveOut`: the others get it without them.
    std::string problem(bool leaveOut = false) const;
    std::vector<ScriptSealer::Machine> keys() const;

private:
    static bool has(const std::vector<std::string>& list, const std::string& x);
    static bool targeted(const fleet::CommandTarget& t, const base::Json& m);
    static std::string nameOf(const base::Json& m);
    static std::vector<base::Json> everyone(const base::Json& listed,
                                            const std::vector<certs::EnrolledMachine>& enrolled);

    static std::string someOf(const std::vector<std::string>& names);
};

} // namespace updraft::sealed_script
