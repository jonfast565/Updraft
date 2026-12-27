// +--------------------------------------------------------------------------------------------------+
// | File:        InstallPermit.h                                                                     |
// | Description: Whether a release may be installed by what its grant says: the one rule of the      |
// |              agent and of the clients for old systems.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Artifact.h"
#include "updraft/model/Export.h"
#include "updraft/model/Grant.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft
{

// Whether a release may be installed by what its grant says: the one rule of the agent and of the clients for old
// systems.
class UPDRAFT_MODEL_EXPORT InstallPermit
{
public:
    struct Facts
    {
        const Artifact& artifact;   // of a signed manifest
        bool vendors = false;       // external_installers.enabled
        bool needed = true;         // an Updraft package needs a grant too. A vendor's installer does unless `optional`
        std::optional<Grant> grant; // the one that counts here
        std::string missing;        // why there is none
        std::set<std::string> accepted; // licences a signed command accepted for it
        std::string server;             // which one the file comes from, when the artifact names an address
        bool optional = false;  // external_installers.without_grant, and the computer's own settings name the product
        bool withdrawn = false; // somebody took the grant back: that counts all the same
    };

    struct No
    {
        std::string why;
        bool settings = false;
    }; // settings: the machine's own forbid it

    static std::optional<No> refusal(const Facts& f); // nullopt = it may be installed
    // The servers its download and every redirect have to stay on: the grant's, or without one the server that the
    // signed manifest names.
    static std::vector<std::string> servers(const Facts& f);

private:
    static std::string vendorRefusal(const Facts& f);

    static bool freely(const Facts& f) { return f.optional && !f.withdrawn; }
};

} // namespace updraft
