// +--------------------------------------------------------------------------------------------------+
// | File:        NamedMachines.h                                                                     |
// | Description: Which machine a name means is the fleet server's word until a person vouched for    |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SealedCommand.h"

#include <map>
#include <string>
#include <vector>

// Which machine a name means is the fleet server's word until a person vouched for it. So before a key approves
// something for machines that the server picked, by a name, a tag or a list, the person sees which those are, and what
// nobody vouched for.
class NamedMachines
{
public:
    // What can't be found out is a doubt, never an error.
    static NamedMachines read(const updraft::base::CommandLine& p, const SealedCommand::Server& server);

    std::string name(const std::string& id) const;  // "" = the server has none
    std::string doubt(const std::string& id) const; // "" = somebody vouched that this machine is called that
    std::string doubtThat(const std::string& id,
                          const std::string& typed) const; // the same for the name a person typed
    void show(const std::vector<std::string>& ids) const;  // every one, with its name and the doubt

    // `typed` became `ids` with the server's help: false when a person was asked and did not say yes.
    static bool meant(const updraft::base::CommandLine& p, const std::vector<std::string>& typed,
                      const std::vector<std::string>& ids);

private:
    std::map<std::string, std::string> m_names;
    std::vector<updraft::certs::EnrolledMachine> m_enrolled;
    bool m_known = false;
};
