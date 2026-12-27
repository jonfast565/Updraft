// +--------------------------------------------------------------------------------------------------+
// | File:        MachineName.h                                                                       |
// | Description: What people call a machine.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <string>
#include <string_view>

namespace updraft
{

// What people call a machine. The name is reported by the machine and passed on by the fleet server, so it is only the
// server's word until a person has vouched for it (certs::MachineVouch): a server could swap two of them.
class UPDRAFT_MODEL_EXPORT MachineName
{
public:
    static constexpr std::size_t kMost = 1024;       // bytes
    static std::string plain(std::string_view text); // as it is shown and vouched for: one line, nothing hidden in it
    static std::string reported(const base::Json& listed); // of an entry of GET /admin/machines, "" = it tells none

    static std::string unnamed(const std::string& id)
    {
        return "Machine " + id.substr(0, 8);
    } // worked out from the id, so nobody has to vouch for it
};

} // namespace updraft
