#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/CatalogKeeper.h"
#include "updraft/model/FleetAdvice.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy {

// The last thing that happened to a product.
struct UPDRAFT_LEGACY_EXPORT Attempt {
    // Started is written before anything runs: found again later, it means the machine stopped halfway.
    // Opened: a person had to finish it, or this system cannot tell how it ended; never counted as installed.
    enum class Result { None, Started, Opened, Installed, Failed, Removed };
    Result result = Result::None;
    base::Version version;
    base::TimePoint at{};
    std::string message;

    static std::string name(Result r);
    static std::optional<Result> fromName(std::string_view name);
};

// A person's "install it later": at a time of their choice, or (none) when the settings' schedule next allows it.
struct UPDRAFT_LEGACY_EXPORT Later {
    base::Version version;
    std::optional<base::TimePoint> at;
};

struct UPDRAFT_LEGACY_EXPORT ProductState {
    std::optional<base::Version> installed;
    std::optional<base::TimePoint> installedAt;    // none = not known: then nobody undoes it
    std::optional<base::Version> previous;         // what `installed` replaced
    std::optional<base::Version> skipped;          // not offered; a newer one is
    std::optional<Later> later;
    std::optional<base::Version> offered;          // what is on offer...
    std::optional<base::TimePoint> since;          // ...and since when: a publisher may force it after a while
    std::string channel;                           // chosen here, "" = the settings'
    Attempt last;
    std::optional<base::TimePoint> restartAsked;   // a restart after this moment settles it
    std::string installer;                         // a vendor's: its part of the manifest, which says how it goes away again; "" = an Updraft package
    bool removing = false;                         // written before anything is taken away
};

// What must survive: which policy was accepted (an older one is never accepted again), and what was installed.
struct UPDRAFT_LEGACY_EXPORT State {
    static constexpr std::size_t kMaxBytes = 4 * 1024 * 1024;

    AcceptedSerials policies{Right::kPolicy};   // which were accepted here, for each account that signed one
    std::map<std::string, ProductState> products;
    std::map<std::string, base::Version> had;   // the version each one had when it was removed: an older one after that is going back
    AcceptedSerials catalogues{Right::kSoftware};
    GrantNumbers grants;                // what a withdrawn grant may not come back from
    CheckedGrants checked;
    struct Choice { bool fleet = false; base::TimePoint since{}; };   // fleet: by a signed command, not by a person here
    using Chosen = std::map<std::string, Choice>;
    Chosen chosen;                             // software of the catalogue this computer has, or is about to
    std::map<std::string, base::TimePoint> asked;                     // what somebody here asked for
    std::string assigned;                      // what became of the software the fleet puts here (AssignedRecord)
    bool paused = false;                // nothing installs by itself
    std::string machine;                // an ID made here, for a computer without a name
    std::string trust;                  // Trust::toJson(), "" while there is no trust file
    // This computer in its fleet (Membership). The secret keys are why the file is private.
    struct Member {
        std::string machine, realm, key, next;   // the keys as Crypto::KeyPair::secretKey, "" = none
        std::string code;                        // the hash of the enrolment code that was used
        base::TimePoint made{};                  // when the key was made
        std::int64_t counter = 0;
        std::string before;                      // the key it had before this one: what was sealed to that still opens
        std::string run;                         // of the next request: the server's last answer said it
        bool joined() const { return !key.empty(); }
    } member;
    std::string settings;               // SettingsKeeper::dump(), "" = none came
    std::string kept;                   // what was done about the system's own settings (SystemRecord::dump), "" = nothing
    std::string system;                 // how they stand (SystemReport), "" = none are kept
    struct Commands {                   // signed ones that were taken here (legacy::Commands)
        fleet::Serials used, usedCosigned;
        std::vector<std::string> open;           // their results are not known yet
        std::string last;                        // what the last one was, for a person to read
        std::string replacing, replacingWith;    // the open one that replaces this client, and the version it is to be then
    } commands;
    std::string tasks;                  // scripts that run at times of their own (fleet::TaskBook::dump), "" = none
    struct Message { std::string id, by, title, text; base::TimePoint expires{}; };
    static constexpr std::size_t kMaxMessages = 20;
    std::vector<Message> messages;      // nobody has seen them yet, oldest first
    // Which of the fleet's rules this computer fails, by the server's word, and since when that is known.
    struct Advice { FleetAdvice what; std::optional<base::TimePoint> at; } advice;
    // What somebody here asked for help with, oldest first. The note is not kept: others may read this computer's records.
    struct Help { std::string id; base::TimePoint at{}; std::string subject, state; };   // state: HelpState's, "" = it is on its way
    static constexpr std::size_t kMaxHelp = 20;
    std::vector<Help> help;
    std::vector<std::string> unsent;    // reports about installs, oldest first
    static constexpr std::size_t kMaxUnsent = 50;
    std::string told;                   // a hash of what the server knows of this computer...
    std::optional<base::TimePoint> toldAt;   // ...and since when
    void report(std::string record);
    struct Past { std::string product; Attempt attempt; };
    static constexpr std::size_t kMaxHistory = 50;
    std::vector<Past> history;          // what ended, oldest first; the oldest go when there are more
    void ended(const std::string &product, const Attempt &attempt);

    std::string toJson() const;
    static std::optional<State> fromJson(std::string_view json, std::string *error);
};

// One file and its backup. The old systems cannot replace a file in one step, so the new state is written beside the old
// one, the old one is kept as the backup, and then the new one takes its name. A machine that stops at any point is left
// with at least one whole file.
class UPDRAFT_LEGACY_EXPORT StateFile {
public:
    StateFile(Host &host, std::string folder);
    // A machine without any state file starts empty. One whose files are all damaged gets nullopt: starting empty would
    // accept an old policy again.
    std::optional<State> load(std::string *why) const;
    bool save(const State &state, std::string *why) const;

private:
    std::string path(std::string_view name) const;
    Host &m_host;
    std::string m_folder;
};

} // namespace updraft::legacy
