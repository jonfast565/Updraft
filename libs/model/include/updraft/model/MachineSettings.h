#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// One signed piece of the settings of one machine (kind `settings`): everyday ones and the software put on it from the fleet server,
// protected ones from a person. No two hold the same setting, so they can't contradict each other.
//
//   {"format": 1, "part": "everyday", "serial": 7, "machine": "<id>", "issued": "<time>", "settings": {"scripts": {"enabled": true}}}
struct UPDRAFT_MODEL_EXPORT SettingsFile
{
    using Part = SettingsSchema::Part;
    static constexpr std::size_t kMaxBytes = 128 * 1024;

    Part part = Part::Everyday;
    std::int64_t serial = 0; // rises, for each machine and part
    std::string machine;
    base::TimePoint issued{};
    base::Json settings = base::Json::Object{};

    std::string dump() const;
    static std::optional<SettingsFile> parse(std::string_view json, std::string* why);
    static const char* rightFor(Part part);
    // Checks the signature first, then what it says: for this machine, by somebody who may set this part.
    static std::optional<SettingsFile> open(std::string_view json, std::string_view sigFile, const Trust& trust,
                                            std::string_view machine, base::TimePoint now, std::string* why);
};

// What a machine keeps of the settings the fleet made for it, next to its own agent.json, and how it gets out of trouble with them: new ones are
// on trial until the server was reached with them. If it isn't, the ones before come back. Files and signatures were checked when they came.
class UPDRAFT_MODEL_EXPORT SettingsKeeper
{
public:
    using Part = SettingsSchema::Part;
    static constexpr int kStarts = 3;
    static constexpr int kTries = 2; // starts without reaching the server; times the same settings are tried

    static SettingsKeeper
    parse(std::string_view text); // what dump() wrote; a damaged one is empty, so the machine's own file counts alone
    std::string dump() const;

    // agent.json with the fleet's settings over it. Its own `locks` win.
    base::Json over(const base::Json& own) const;
    // What the fleet puts on it, unless its owner locked "assigned"; and what somebody here asked for in vain. No part of agent.json, never on trial.
    AssignedSoftware::Items assigned(const std::vector<std::string>& locks) const;
    std::vector<std::string> denied() const;
    static std::vector<std::string> locksOf(const base::Json& own, std::string* why);

    // Newer settings that were checked. False when there is nothing new in it, or it was tried and failed. What puts software on it counts at once.
    bool offer(const SettingsFile& file);
    void refuse(const SettingsFile& file, const std::string& why); // they can't be used here; the ones before stay
    // What a server's answer brought: each file is checked, and tried with `works` before it is offered. The caller keeps dump() when it changed,
    // and goes on with what it had when it can't.
    using Works = std::function<bool(const SettingsKeeper& with, std::string* why)>;

    struct Taken
    {
        bool restart = false;
        std::vector<std::string> trouble;
    }; // restart: the program has to read its settings again

    Taken take(const base::Json& files, const Trust& trust, std::string_view machine, base::TimePoint now,
               const Works& works);

    bool onTrial() const { return m_trial; }

    bool started();                    // once at each start; true = too many without success, and undo() was done
    void reached();                    // the server answered: they stay
    bool undo(const std::string& why); // back to the ones before; false when there is nothing to go back to

    std::int64_t serial(Part part) const; // in force
    // For the server: {"everyday": 7, "protected": 2, "software": 3, "trial": true?, "refused": {"<part>": {"serial", "why", "final"}}?, "locks": [...]?}
    base::Json seen(const std::vector<std::string>& locks) const;

private:
    struct Held
    {
        std::int64_t serial = 0;
        base::Json settings = base::Json::Object{};
    };

    using Set = std::map<Part, Held>;
    static base::Json toJson(const Set& s);
    static Set fromJson(const base::Json& o);

    Set m_now, m_before;
    bool m_trial = false;
    int m_starts = 0;

    struct Refused
    {
        std::int64_t serial = 0;
        std::string why;
        int tries = 0;
    };

    std::map<Part, Refused> m_refused; // the newest one of each part that didn't work
};

} // namespace updraft
