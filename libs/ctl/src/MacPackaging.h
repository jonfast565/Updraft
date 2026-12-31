// +--------------------------------------------------------------------------------------------------+
// | File:        MacPackaging.h                                                                      |
// | Description: macOS distribution formats around the setup wizard.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <vector>

// macOS distribution formats around the setup wizard. Each takes the arguments after its command name and returns the
// process exit code.
//   macapp PKG.upkg -o Acme.app   a signable app bundle: the wizard as its executable, the package as a resource
//   dmg    Acme.app -o Acme.dmg   a compressed disk image with the app and an Applications link
//   pkg    Acme.app -o Acme.pkg   an Installer package (MDM, admins) that runs the app silently after copying it
class MacPackaging
{
public:
    static int app(const std::vector<std::string>& args);
    static int dmg(const std::vector<std::string>& args);
    static int pkg(const std::vector<std::string>& args);

private:
    static std::string defaultStub();
    static bool isBundleId(const std::string& id);
    static bool isAppBundle(const std::string& app);
};
