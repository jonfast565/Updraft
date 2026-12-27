// +--------------------------------------------------------------------------------------------------+
// | File:        ProfilesFile.h                                                                      |
// | Description: A file of boot profiles a person wrote: {"profiles": [...]} or the bare list.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/Netboot.h"

#include <string>
#include <string_view>

namespace updraft::fleet
{

// A file of boot profiles a person wrote: {"profiles": [...]} or the bare list. A profile's "config" may be
// "@name" to take the answer file from a file next to it (no folders in the name).
class UPDRAFT_FLEET_EXPORT ProfilesFile
{
public:
    static bool read(const std::string& path, Netboot* out, std::string* why);
    static bool parse(std::string_view json, const std::string& folder, Netboot* out, std::string* why);
    static std::string text(const Netboot& n); // the file, its answer files written into it

    // A starter for one installer kind: the profiles file (its config is "@<configName>") and the answer file, which
    // calls {{done_url}} last. Empty for an unknown kind.
    struct Example
    {
        std::string profiles;
        std::string configName;
        std::string config;
    };

    static Example example(std::string_view kind, std::string_view arch = "amd64",
                           std::string_view hypervisor = "none");

private:
    static bool refuse(std::string* why, std::string text);
    // Puts the text of the file in place of "@name".
    static bool takeConfig(const std::string& folder, base::Json* profile, std::string* why);
    static std::string folderOf(const std::string& path);

    static Example windowsExample(std::string_view arch, std::string_view hypervisor);
};

} // namespace updraft::fleet
