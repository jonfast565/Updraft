// +--------------------------------------------------------------------------------------------------+
// | File:        MacApplication.h                                                                    |
// | Description: The statement `MacApplication IMAGE FOLDER`: copies the one application on a disk   |
// |              image of the package into a folder.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// The statement `MacApplication IMAGE FOLDER`: copies the one application on a disk image of the package into a folder.
// One of the same identifier that is there is replaced, anything else is left alone.
class MacApplication
{
public:
    static OpOutcome install(OpEnv& env, const OpArgs& a);
    // Uninstall: whatever version is there by then (Updraft may have updated it), if it is still the same application.
    static void takeBack(OpEnv& env, const InstallLogEntry& entry, std::vector<std::string>& warnings, bool& crash);

private:
    // The application, copied out of the image; "" and *err.
    static std::string stage(OpEnv& env, const std::string& image, std::string* err);
    static std::string imageIn(const OpEnv& env, const std::string& name);
    static std::string whyNot(const std::string& there, const std::string& identifier);
    static bool isPutAside(OpEnv& env, const std::string& app, OpOutcome* out);
};

} // namespace updraft::uds
