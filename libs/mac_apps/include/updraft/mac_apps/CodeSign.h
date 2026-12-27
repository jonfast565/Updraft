// +--------------------------------------------------------------------------------------------------+
// | File:        CodeSign.h                                                                          |
// | Description: Apple's own answer to who signed a package, a program or an application, and        |
// |              whether it changed since.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/mac_apps/Export.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::mac_apps
{

// Apple's own answer to who signed a package, a program or an application, and whether it changed since.
class UPDRAFT_MAC_APPS_EXPORT CodeSign
{
public:
    // Each: "" when it holds, otherwise why not. What cannot be checked does not hold.
    static std::string byTeam(const std::string& path,
                              const std::string& teamId); // an installer package, a program or an application
    static std::string unchanged(const std::string& app); // signed by anyone at all, and exactly as it was then
    static std::string notarized(const std::string& app); // Apple has seen it; may ask Apple

    struct Signer
    {
        std::string team;
        std::string name;
    };

    // Whose certificate from Apple signed it; nothing when nobody's did, or when it changed since.
    static std::optional<Signer> signer(const std::string& path);
    // Never signed by a person: at most what the compiler's linker put on the program inside.
    static bool unsealed(const std::string& app);
    // Seals an unsealed application with no one's name on it, so that a later change is noticed. "" or why not.
    static std::string seal(const std::string& app);

    // What a file claims in the output of codesign or pkgutil: words, until byTeam() has checked them.
    static std::string teamIdFrom(const std::string& toolOutput);

private:
    static base::Process::Outcome ask(const char* tool, const std::vector<std::string>& args);
    static bool isPackage(const std::string& path);
    static std::string wrongTeam(const std::string& found, const std::string& wanted);

    static std::string packageByTeam(const std::string& file, const std::string& teamId);
    static std::string codesign(const std::string& path, const std::string& requirement, const std::string& unmet);
};

} // namespace updraft::mac_apps
