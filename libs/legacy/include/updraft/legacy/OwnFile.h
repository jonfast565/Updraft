// +--------------------------------------------------------------------------------------------------+
// | File:        OwnFile.h                                                                           |
// | Description: config.jsn as a window shows and changes it.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/model/SettingsKeeper.h"
#include "updraft/model/SystemReport.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// config.jsn as a window shows and changes it. The client writes what may be seen of it to settings.jsn, and takes
// changes from a file that the window made; only the client, with an administrator's rights where the system has any,
// reads or writes config.jsn itself.
class UPDRAFT_LEGACY_EXPORT OwnFile
{
public:
    using Json = base::Json;
    static constexpr const char* kShown = "settings.jsn";
    static constexpr const char* kChanges =
        "settings.new"; // where a window whose user may write there puts its changes

    // {"settings": SettingRows, "root": a hash, "fleet": it has one, "paths": how they are written here, "https": it
    // speaks that, "problem": why the file is bad}
    static Json view(Host& host, const std::string& folder);
    static SystemReport::States statesOf(Host& host, const std::string& folder);
    static void show(Host& host, const std::string& folder); // writes kShown, when it is another
    // What a window asks for: "" or why not. `file` is read once, and has to be the one with this SHA-256.
    static std::string apply(Host& host, const std::string& folder, const std::string& file, const std::string& sha256);
    // The same with the settings file of a fleet: whom to trust, its server and the code to join with. What this
    // computer has decided by itself stays.
    static std::string join(Host& host, const std::string& folder, const std::string& file, const std::string& sha256);
    static std::string joinAs(Host& host, const std::string& folder, const Json& fleets); // what would be in it
    static std::string joinProblem(const Json& fleets); // of that file, "" = it is one
    static std::string write(Host& host, const std::string& folder,
                             const std::string& text); // config.jsn, as far as possible in one step

    static base::Json ownOrHome(Host& host, const std::string& folder, std::string* why);
    static base::Json ownOf(Host& host, const std::string& folder, std::string* why); // null when there is none

private:
    static base::Json list(const std::vector<std::string>& all);
    static SettingsKeeper keeperOf(Host& host, const std::string& folder);

    static std::vector<std::string> paths(const Host& host);
    static Json inForce(const Config& c, const std::string& path);
    static std::string taken(Host& host, const std::string& file, const std::string& sha256, std::string* text);
    static void leaveFleet(Host& host, const std::string& folder);
};

} // namespace updraft::legacy
