// +--------------------------------------------------------------------------------------------------+
// | File:        SystemItem.h                                                                        |
// | Description: One thing of the operating system that a machine is to have as the fleet says: the  |
// |              settings below `system` (SettingsSchema).                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <optional>
#include <string>

namespace updraft
{

// One thing of the operating system that a machine is to have as the fleet says: the settings below `system`
// (SettingsSchema). Paths and names are those of the system the entry is for, which may be another one than this
// program runs on: the console and the server check them, too.
struct UPDRAFT_MODEL_EXPORT SystemItem
{
    enum class Kind
    {
        Firewall,
        ScreenLock,
        Updates,
        Service,
        File,
        Registry,
        Preference
    };
    enum class Readers
    {
        AsItIs,
        Everyone,
        Admins
    }; // File: who may read it; AsItIs: a new one everyone
    static constexpr std::size_t kMostText = 16 * 1024; // of a file

    Kind kind = Kind::Firewall;
    std::string name;     // what the fleet calls it; of the ready-made ones "firewall", "screen_lock", "updates"
    std::string system;   // windows | macos | linux | haiku; "" = wherever it is possible
    int minutes = 0;      // ScreenLock
    std::string service;  // Service; File: the one to restart afterwards, "" = none
    bool running = false; // Service: it runs, now and after a start; else it is stopped and stays so
    std::string
        path;        // File; Registry: the key below HKLM; Preference: the file in /Library/Preferences, without .plist
    std::string key; // Registry: the value's name ("" = the key's own); Preference: the key
    std::string type; // Registry: sz | expand | dword | qword | multi; Preference: text | number | yesno
    std::string text; // File: what is in it; Registry and Preference: the value
    Readers readers = Readers::AsItIs;

    std::string id() const; // "firewall", "service:web", "file:motd": one of a machine, for its record and its reports
    base::Json wanted() const; // what decides whether it is still the same wish
    std::string
    about() const; // the thing itself, whatever the entry is called: no two entries of a machine have the same
    static std::optional<SystemItem> of(const std::string& id, const base::Json& wanted,
                                        const std::string& system); // from a record

    bool readyMade() const
    {
        return kind <= Kind::Updates;
    } // the fleet server signs these, so they only ever make a machine stricter
};

} // namespace updraft
