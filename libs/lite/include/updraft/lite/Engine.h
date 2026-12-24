#pragma once
#include "updraft/lite/Export.h"
#include "updraft/lite/Commands.h"
#include "updraft/lite/Config.h"
#include "updraft/lite/Host.h"
#include "updraft/lite/Membership.h"
#include "updraft/lite/State.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Trust.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::lite {

// One product, ready to show.
struct UPDRAFT_LITE_EXPORT ProductStatus {
    enum class Kind { Unknown, Current, Ready, Waiting, Restart, Blocked, Failed };   // which icon
    std::string name;
    std::string installed;       // "" = nothing recorded
    std::string available;       // "" = nothing newer known
    Kind kind = Kind::Unknown;
    std::string state = "Not checked";   // one or two words, for a column
    std::string message;         // what is going on, one line
    std::string advice;          // what a person can do about it; "" when there is nothing to do
    std::string notes;           // the publisher's words about the version on offer
    std::string channel;
    bool canInstall = false;     // a person may start it now
    bool attended = false;       // it asks questions: not one for "install all"
    bool restart = false;        // the computer has to restart to finish
};

// Check, verify, copy, run, remember: one step after the other, on the caller's thread. Only one engine may use a state
// folder at a time; the programs make sure of that before they create one.
class UPDRAFT_LITE_EXPORT Engine {
public:
    Engine(Host &host, Config config, std::string folder);

    bool open(std::string *why);                                   // read the state; before anything else
    bool check(std::string *why);                                  // read the policy and what it offers; runs nothing
    bool install(const std::string &product, std::string *why);    // a person asked for it; needs a check
    void installAutomatic();                                       // what install_mode "auto" covers, once per version
    // Its fleet server hears what is new here, and may have settings: true = there are new ones, so everything has to be read again. What went
    // wrong is for fleetTrouble(); updates go on without it.
    bool talk(bool takeCommands = true);
    // Signed commands that came with the answer: does what they say; talk() tells how it went.
    bool hasOrders() const { return m_commands && m_commands->waiting(); }
    void obey();
    const std::string &fleetTrouble() const { return m_fleetTrouble; }
    bool hasFleet() const { return m_config.report.server.has_value(); }
    void installAll();                                             // a person asked for everything that needs no answers

    std::vector<ProductStatus> status() const;
    std::string machineId() const;
    std::string platform() const { return m_host.platform(); }
    const std::vector<State::Past> &history() const { return m_state.history; }
    std::vector<std::pair<std::string, std::string>> facts() const;   // about this machine, name and value
    static std::string when(base::TimePoint t);   // in this computer's time: "2026-12-22 20:45"
    std::string clock() const;       // now, in this computer's time: "2026-12-22 20:45"
    static std::string headline(const std::vector<ProductStatus> &all);   // all of it in one sentence

private:
    bool nameMachine(std::string *why);           // makes an ID when neither the settings nor the computer have one
    struct Offer {
        enum class Kind { NotChecked, Current, Ready, Waiting, Refused };
        Kind kind = Kind::NotChecked;
        std::optional<base::Version> version = {};
        std::string reason = {};
        Artifact artifact = {};  // Ready only
        std::string notes = {};
        bool settings = false;   // Refused by the machine's own settings
    };

    Commands::Outcome ordered(const fleet::Command &command);   // an install somebody signed for
    base::Json about() const;                    // this computer, for its fleet server
    void tellEnd(const Product &product, const Attempt &attempt, const std::string &from);
    std::string followTrust();                   // a newer trust.json, when there is one: "" or why it was not used
    std::string scopeId() const;                 // what the trust file calls this machine: the agent's hash
    std::string acceptPolicy(const Policy &policy, const std::string &sha256, const std::string &signer);   // "" = accepted and remembered
    Offer offerFor(const Policy &policy, const Product &product) const;
    std::string refusal(const Manifest &manifest, const Product &product, bool *settings) const;
    std::string ownerRefusal(const InstallerSpec &spec, const Product &product) const;
    std::optional<base::TimePoint> notBefore(const Policy &policy, const Product &product, const base::Version &target) const;

    bool run(const Product &product, const Offer &offer, std::string *why);
    std::string fetch(const Product &product, const Offer &offer, std::string *file) const;   // "" = a verified private copy is at *file
    Attempt judge(const InstallerSpec &spec, const RunResult &result, bool *restart) const;
    bool remember(const Product &product, Attempt::Result result, const base::Version &version, const std::string &message, std::string *why);
    ProductStatus statusOf(const Product &product) const;
    static void describe(ProductStatus &s, const ProductState &p, const Offer &offer);

    Host &m_host;
    Config m_config;
    std::string m_folder;
    StateFile m_file;
    State m_state;
    Trust m_trust;
    std::map<std::string, Offer> m_offers;
    std::unique_ptr<Membership> m_membership;    // null without a fleet server
    std::unique_ptr<Commands> m_commands;        // likewise
    std::string m_fleetTrouble;
    bool m_automatic = false;                    // nobody asked for what runs now
};

} // namespace updraft::lite
