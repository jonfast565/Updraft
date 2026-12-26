#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// One thing of the operating system that a machine is to have as the fleet says: the settings below `system` (SettingsSchema). Paths and names
// are those of the system the entry is for, which may be another one than this program runs on: the console and the server check them, too.
struct UPDRAFT_MODEL_EXPORT SystemItem {
    enum class Kind { Firewall, ScreenLock, Updates, Service, File, Registry, Preference };
    enum class Readers { AsItIs, Everyone, Admins };          // File: who may read it; AsItIs: a new one everyone
    static constexpr std::size_t kMostText = 16 * 1024;       // of a file

    Kind kind = Kind::Firewall;
    std::string name;                                         // what the fleet calls it; of the ready-made ones "firewall", "screen_lock", "updates"
    std::string system;                                       // windows | macos | linux | haiku; "" = wherever it is possible
    int minutes = 0;                                          // ScreenLock
    std::string service;                                      // Service; File: the one to restart afterwards, "" = none
    bool running = false;                                     // Service: it runs, now and after a start; else it is stopped and stays so
    std::string path;                                         // File; Registry: the key below HKLM; Preference: the file in /Library/Preferences, without .plist
    std::string key;                                          // Registry: the value's name ("" = the key's own); Preference: the key
    std::string type;                                         // Registry: sz | expand | dword | qword | multi; Preference: text | number | yesno
    std::string text;                                         // File: what is in it; Registry and Preference: the value
    Readers readers = Readers::AsItIs;

    std::string id() const;                                   // "firewall", "service:web", "file:motd": one of a machine, for its record and its reports
    base::Json wanted() const;                                // what decides whether it is still the same wish
    std::string about() const;                                // the thing itself, whatever the entry is called: no two entries of a machine have the same
    static std::optional<SystemItem> of(const std::string &id, const base::Json &wanted, const std::string &system);   // from a record
    bool readyMade() const { return kind <= Kind::Updates; }  // the fleet server signs these, so they only ever make a machine stricter
};

// The settings below `system`, read and checked as a whole.
class UPDRAFT_MODEL_EXPORT SystemItems {
public:
    enum class Apply { Off, Watch, Keep };                    // Watch: say what differs and change nothing
    static constexpr std::size_t kMost = 64;                  // entries of one list
    static constexpr std::size_t kMostFiles = 48 * 1024;      // all of system.files, as JSON
    static constexpr std::size_t kMostId = 60;

    Apply apply = Apply::Off;
    std::vector<SystemItem> items;                            // without those that are left alone
    std::vector<std::string> giveBack;                        // ready-made ones whose value from before comes back

    static std::optional<SystemItems> parse(const base::Json &system, std::string *why);   // the object `system` of an agent.json; null = nothing
    // Whether this can be the value of "system.files" and so on; "" = it can.
    static std::string listProblem(std::string_view path, const base::Json &value);
    static bool lists(std::string_view path);                 // it is one of the four lists
    static const std::vector<std::string> &systems();
    static bool validName(std::string_view name);             // of an entry: 1 to 40 lower-case letters, digits, - and _

    // The rules for single fields, "" = good; forms use them, too.
    static std::string pathProblem(std::string_view system, std::string_view path);
    static std::string serviceProblem(std::string_view name);
    static std::string textProblem(std::string_view text);
    static std::string registryKeyProblem(std::string_view key);
    static std::string registryValueProblem(std::string_view type, std::string_view text);
    static std::string preferenceFileProblem(std::string_view file);
    static std::string preferenceValueProblem(std::string_view type, std::string_view text);
    static std::string wordProblem(std::string_view name);    // a value's or key's name

private:
    static std::optional<SystemItem> entry(SystemItem::Kind kind, const std::string &name, const base::Json &o, std::string *why);
};

// How one of them stands. Unknown is never InPlace.
struct UPDRAFT_MODEL_EXPORT SystemState {
    enum class Is { InPlace, Differs, Failed, ChangedBack, Elsewhere, Impossible, Restart, Unknown };
    Is is = Is::Unknown;
    std::string why;                                          // a short code or the tool's own words, never a value
    static const char *word(Is is);                           // "in-place", "differs", ... as it is reported
    static std::optional<Is> of(std::string_view word);
    bool operator==(const SystemState &) const = default;
};

// What a machine did about each of them, and what was there before. The value from before is on the disk before anything is changed, so a crash
// in between loses nothing.
class UPDRAFT_MODEL_EXPORT SystemRecord {
public:
    static constexpr int kFights = 3;                         // so often a day somebody else may change one before the agent stops fighting
    static constexpr std::int64_t kDay = 24 * 60 * 60;
    struct Entry {
        base::Json wanted;                                    // SystemItem::wanted() of what was set
        base::Json before;                                    // what was there, as the one who reads and writes it says; null = nothing was there
        base::Json ours;                                      // what was there once it was set: only that is ever taken back
        bool set = false;                                     // it was read back as wanted
        base::Json trial;                                     // while the settings are on trial: what to go back to when they fail; null = nothing
        SystemState state;
        std::vector<std::int64_t> changedBack;                // when, in seconds since 1970; the last day only
        std::int64_t tried = 0;
    };

    static SystemRecord parse(std::string_view text);         // what dump() wrote; a damaged one is empty: then nothing is taken back
    static bool damaged(std::string_view text);               // it is more than that, or something else
    std::string dump() const;                                 // "" while there is nothing in it

    Entry *find(const std::string &id);
    const Entry *find(const std::string &id) const;
    // Before it is changed. What was there first stays written down, however often the wish changes afterwards.
    Entry &begin(const SystemItem &item, const base::Json &before, std::int64_t now);
    void forget(const std::string &id) { m_entries.erase(id); }
    void rename(const std::string &from, const std::string &to);     // the same thing under another name
    const std::map<std::string, Entry> &all() const { return m_entries; }

    // Somebody else changed it: writes that down. False when it happened too often, so that it rests until a day after the last try.
    bool mayPutBack(const std::string &id, std::int64_t now);

private:
    std::map<std::string, Entry> m_entries;
};

} // namespace updraft
