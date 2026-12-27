// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovalMode.h                                                                      |
// | Description: How much needs a person: three starting points for the rights in a trust file.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/model/Account.h"
#include "updraft/model/TrustFile.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::fleet
{

// How much needs a person: three starting points for the rights in a trust file. Each account can be changed
// afterwards.
//   central     the fleet server approves everyday work; one person's key for the rest
//   two-people  the same, but what runs code on a machine needs two; live sessions are off, because one person in one
//   could do all of it alone people      the fleet server approves nothing
class UPDRAFT_FLEET_EXPORT ApprovalMode
{
public:
    enum class Kind
    {
        Central,
        TwoPeople,
        People
    };
    static std::optional<Kind> parse(std::string_view name);
    static std::string name(Kind k);

    // What has to change; an account that stays as it is is not named.
    struct Change
    {
        std::vector<std::pair<std::string, std::vector<std::string>>> may; // account and all its rights
        std::vector<std::string> needsTwo;
    };

    static Change change(Kind to, const TrustFile& file);
    static bool fleetServer(const Account& a); // a service that is neither a build nor an activation server

private:
    static const std::vector<std::pair<ApprovalMode::Kind, std::string>>& names();
    static std::vector<std::string> rightsUnder(Kind to, const Account& account); // all it has then
};

} // namespace updraft::fleet
