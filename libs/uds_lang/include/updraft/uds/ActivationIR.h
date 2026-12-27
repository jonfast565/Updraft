// +--------------------------------------------------------------------------------------------------+
// | File:        ActivationIR.h                                                                      |
// | Description: `Activation "url" /page id /key VAR [/out "A|B"] [/timeout s] [/offline             |
// |              allow|deny]`: the license key entered on a custom page is checked with the          |
// |              publisher's server before anything is installed.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_lang/Export.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// `Activation "url" /page id /key VAR [/out "A|B"] [/timeout s] [/offline allow|deny]`: the license
// key entered on a custom page is checked with the publisher's server before anything is installed.
struct UPDRAFT_UDS_LANG_EXPORT ActivationIR
{
    std::string url;                  // https (http only for localhost / 127.0.0.1: tests and local servers)
    std::string page;                 // custom page id that holds the key
    std::string keyVar;               // its field variable with the key
    std::vector<std::string> outVars; // declared variables the server may fill ("values" in the answer)
    int timeoutSec = 20;
    bool offlineAllowed = false; // unreachable server: install anyway, $ACTIVATION = "offline"
    std::string deactivateUrl;   // /deactivate: uninstall frees this computer's seat there ("" = not)

    bool enabled() const { return !url.empty(); }
};

} // namespace updraft::uds
