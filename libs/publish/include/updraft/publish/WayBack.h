// +--------------------------------------------------------------------------------------------------+
// | File:        WayBack.h                                                                           |
// | Description: Lets machines leave a version for an older one: they don't on a fleet server's word |
// |              (model/StepBack.h), so a person signs it, and it goes into the policy with whatever |
// |              else changes there.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/StepBack.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/PolicyChanges.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// Lets machines leave a version for an older one: they don't on a fleet server's word (model/StepBack.h), so a person
// signs it, and it goes into the policy with whatever else changes there. Policies come from servers: show a person the
// versions before they sign for them.
class UPDRAFT_PUBLISH_EXPORT WayBack
{
public:
    // The older versions this policy sends machines with `version` to, once `changes` are made. None: nobody goes back.
    static std::vector<std::string> targets(std::string_view policy, const PolicyChanges& changes,
                                            const std::string& product, const std::string& version);
    // The same for a person to read, with the channels that lead there: "1.9.0 (stable) or 0.1.0 (beta)".
    static std::string said(std::string_view policy, const PolicyChanges& changes, const std::string& product,
                            const std::string& version);
    // One change for each of them, signed. "" or why machines would not take this key's word; then nothing was added.
    // Release versions are signed as the policy writes them, however they were typed.
    static std::string allow(const std::string& product, const std::string& from, const std::vector<std::string>& to,
                             std::string_view secretKey, const Trust& trust, base::TimePoint now,
                             PolicyChanges* changes, int days = StepBack::kMaxDays);

private:
    static std::map<std::string, std::vector<std::string>> ways(std::string_view policy, const PolicyChanges& changes,
                                                                const std::string& product, const std::string& version);
};

} // namespace updraft::publish
