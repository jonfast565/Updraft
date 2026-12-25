#pragma once
#include "updraft/model/Catalog.h"
#include "updraft/model/Export.h"
#include "updraft/model/Manifest.h"

#include <optional>
#include <set>
#include <string>

namespace updraft {

// Whether a release may be installed by what its grant says: the one rule of the agent and of the clients for old systems.
class UPDRAFT_MODEL_EXPORT InstallPermit {
public:
    struct Facts {
        const Artifact &artifact;                      // of a signed manifest
        bool vendors = false;                          // external_installers.enabled
        bool needed = true;                            // an Updraft package needs a grant too. A vendor's installer always does
        std::optional<Grant> grant;                    // the one that counts here
        std::string missing;                           // why there is none
        std::set<std::string> accepted;                // licences a signed command accepted for it
        std::string server;                            // which one the file comes from, when the artifact names an address
    };
    struct No { std::string why; bool settings = false; };   // settings: the machine's own forbid it
    static std::optional<No> refusal(const Facts &f);        // nullopt = it may be installed

private:
    static std::string vendorRefusal(const Facts &f);
};

} // namespace updraft
