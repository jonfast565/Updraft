// +--------------------------------------------------------------------------------------------------+
// | File:        CentralSettings.h                                                                   |
// | Description: config.jsn with the fleet's settings over it, as far as this client can follow      |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/model/SettingsKeeper.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// config.jsn with the fleet's settings over it, as far as this client can follow them.
class UPDRAFT_LEGACY_EXPORT CentralSettings
{
public:
    static constexpr const char* kNoneYet = "Open Settings, then join a fleet."; // for a computer without config.jsn

    // What a computer without config.jsn goes by: Updraft's own releases, and nothing else. "" where that can't be.
    static std::string home(const Host& host);
    // What to run with. The computer's own file has to be good by itself. `starting`: counted while new settings are on
    // trial.
    static std::optional<Config> load(Host& host, const std::string& folder, bool starting, std::string* why);
    // Whether these would work with the computer's own file; nullopt and why not.
    static std::optional<Config> with(const std::string& own, const SettingsKeeper& keeper, const Host& host,
                                      std::string* why);
    // Names of settings the fleet made that mean nothing here.
    static std::vector<std::string> ignored(const SettingsKeeper& keeper, const Host& host);

    static std::string fileOf(Host& host, const std::string& folder) { return host.paths().join(folder, "config.jsn"); }

    static bool follows(std::string_view path, const Host& host); // this client can, on this system
    static base::Json merged(const base::Json& own, const SettingsKeeper& keeper, const Host& host);
    static bool alone(const base::Json& own, const Host& host,
                      std::string* why); // the computer's own file is good by itself

private:
    static base::Json plainProducts(const base::Json& list);
    static base::Json plainProduct(const base::Json& product);

    static std::string beyond(const Config& own, const base::Json& file,
                              const Host& host); // a setting of its own file that can't be, "" = none
};

} // namespace updraft::legacy
