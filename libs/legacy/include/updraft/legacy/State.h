// +--------------------------------------------------------------------------------------------------+
// | File:        State.h                                                                             |
// | Description: What must survive: which policy was accepted (an older one is never accepted        |
// |              again), and what was installed.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/CheckedGrants.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/model/GrantNumbers.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// What must survive: which policy was accepted (an older one is never accepted again), and what was installed.
struct UPDRAFT_LEGACY_EXPORT State
{
    static constexpr std::size_t kMaxBytes = 4 * 1024 * 1024;

    AcceptedSerials policies{ Right::kPolicy }; // which were accepted here, for each account that signed one
    std::map<std::string, ProductState> products;
    std::map<std::string, base::Version>
        had; // the version each one had when it was removed: an older one after that is going back
    AcceptedSerials catalogues{ Right::kSoftware };
    GrantNumbers grants; // what a withdrawn grant may not come back from
    CheckedGrants checked;

    struct Choice
    {
        bool fleet = false;
        base::TimePoint since{};
    }; // fleet: by a signed command, not by a person here

    using Chosen = std::map<std::string, Choice>;
    Chosen chosen;                                // software of the catalogue this computer has, or is about to
    std::map<std::string, base::TimePoint> asked; // what somebody here asked for
    std::string assigned;                         // what became of the software the fleet puts here (AssignedRecord)
    bool paused = false;                          // nothing installs by itself
    std::string machine;                          // an ID made here, for a computer without a name
    std::string trust;                            // Trust::toJson(), "" while there is no trust file

    // This computer in its fleet (Membership). The secret keys are why the file is private.
    struct Member
    {
        // the keys as Crypto::KeyPair::secretKey, "" = none
        std::string machine;
        std::string realm;
        std::string key;
        std::string next;
        std::string code;       // the hash of the enrollment code that was used
        base::TimePoint made{}; // when the key was made
        std::int64_t counter = 0;
        std::string before; // the key it had before this one: what was sealed to that still opens
        std::string run;    // of the next request: the server's last answer said it

        bool joined() const { return !key.empty(); }
    } member;

    std::string found;    // where the server was found (discover::FoundPlace::dump), "" = where the settings say
    std::string settings; // SettingsKeeper::dump(), "" = none came
    std::string kept;     // what was done about the system's own settings (SystemRecord::dump), "" = nothing
    std::string system;   // how they stand (SystemReport), "" = none are kept

    // signed ones that were taken here (legacy::Commands)
    struct Commands
    {
        fleet::Serials used;
        fleet::Serials usedByTwo;
        std::vector<std::string> open; // their results are not known yet
        std::string last;              // what the last one was, for a person to read
                                       // the open one that replaces this client, and the version it is to be then
        std::string replacing;
        std::string replacingWith;
    } commands;

    // One that a signed command asked for (fleet::RestartPlan), and whether somebody here was told.
    struct Restart
    {
        std::string plan; // "" = none
        bool heard = false;
        std::optional<base::TimePoint> at; // when it was last said
    } restart;

    std::string tasks; // scripts that run at times of their own (fleet::TaskBook::dump), "" = none

    struct Message
    {
        std::string id;
        std::string by;
        std::string title;
        std::string text;
        base::TimePoint expires{};
    };

    static constexpr std::size_t kMaxMessages = 20;
    std::vector<Message> messages; // nobody has seen them yet, oldest first

    // Which of the fleet's rules this computer fails, by the server's word, and since when that is known.
    struct Advice
    {
        FleetAdvice what;
        std::optional<base::TimePoint> at;
    } advice;

    // What somebody here asked for help with, oldest first. The note is not kept: others may read this computer's
    // records.
    struct Help
    {
        std::string id;
        base::TimePoint at{};
        std::string subject;
        std::string state;
    }; // state: HelpState's, "" = it is on its way

    static constexpr std::size_t kMaxHelp = 20;
    std::vector<Help> help;
    std::vector<std::string> unsent; // reports about installs, oldest first
    static constexpr std::size_t kMaxUnsent = 50;
    std::string told;                      // a hash of what the server knows of this computer...
    std::optional<base::TimePoint> toldAt; // ...and since when
    void report(std::string record);

    struct Past
    {
        std::string product;
        Attempt attempt;
    };

    static constexpr std::size_t kMaxHistory = 50;
    std::vector<Past> history; // what ended, oldest first; the oldest go when there are more
    void ended(const std::string& product, const Attempt& attempt);

    std::string toJson() const;
    static std::optional<State> fromJson(std::string_view json, std::string* error);

private:
    void writeProducts(base::Json* all) const; // and what became of them
    void writeFleet(base::Json* all) const;    // what it knows as a member of one
    void writeReports(base::Json* all) const;  // to its server
    bool readProducts(const base::Json& doc, std::string* error);
    void readReports(const base::Json& doc); // and the history
};

} // namespace updraft::legacy
