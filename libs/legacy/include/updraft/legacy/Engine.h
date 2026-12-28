// +--------------------------------------------------------------------------------------------------+
// | File:        Engine.h                                                                            |
// | Description: Check, verify, copy, run, remember: one step after the other, on the caller's       |
// |              thread.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Result.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Catalogue.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Membership.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/legacy/ProductStatus.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/SoftwareStatus.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/legacy/Step.h"
#include "updraft/model/Artifact.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/DiskReport.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/InstallGate.h"
#include "updraft/model/InstallPermit.h"
#include "updraft/model/Manifest.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/model/SystemKeeper.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/Trust.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Check, verify, copy, run, remember: one step after the other, on the caller's thread. Only one engine may use a state
// folder at a time; the programs make sure of that before they create one.
class UPDRAFT_LEGACY_EXPORT Engine
{
public:
    Engine(Host& host, Config config, std::string folder);

    bool open(std::string* why);                                // read the state; before anything else
    bool check(std::string* why);                               // read the policy and what it offers; runs nothing
    bool install(const std::string& product, std::string* why); // a person asked for it; needs a check
    // What may install by itself now: install_mode "auto", what a person chose to install later, and what the publisher
    // forces after a while. Each version once, and nothing while updates are paused.
    void installAutomatic();
    void installAll(); // a person asked for everything that needs no answers

    // Its fleet server hears what is new here, and may have settings: true = there are new ones, so everything has to
    // be read again. What went wrong is for fleetTrouble(); updates go on without it.
    bool talk(bool takeCommands = true);

    // Signed commands that came with the answer: does what they say; talk() tells how it went.
    bool hasOrders() const { return m_commands && m_commands->waiting(); }

    void obey();

    const std::string& fleetTrouble() const { return m_fleetTrouble; }

    bool nothingYet() const { return m_nothingYet; } // the last check found a fleet that has published nothing so far

    bool hasFleet() const { return m_config.report.server.has_value(); }

    // A person's choices, kept until they change them.
    bool pause(bool paused, std::string* why);

    bool paused() const { return m_state.paused; }

    bool skip(const std::string& product, std::string* why); // the version on offer
    bool offerAgain(const std::string& product, std::string* why);
    bool later(const std::string& product, const std::string& when,
               std::string* why); // "window", or a time like 2026-12-20 02:00
    bool setChannel(const std::string& product, const std::string& channel, std::string* why); // needs a check

    void takesOver() { m_takesOver = true; } // before open(): this client runs beside the one it is to replace

    bool takeOver(const std::string& product, std::string* why);
    // The same for a client that came by an .msi: this is a copy of the old one, and that version's .msi replaces it.
    bool replaceBy(const std::string& product, const std::string& version, std::string* why);
    static const base::Version& version(); // of this client
    bool rollBack(const std::string& product, std::string* why,
                  bool byItself = false); // to the version before, and skips the one it leaves
    bool reinstall(const std::string& product, std::string* why);
    static std::optional<base::TimePoint> laterTime(const std::string& text, base::TimePoint now, std::string* why);

    // What the catalogue offers here, and what was chosen from it. Needs a check.
    std::vector<SoftwareStatus> software() const;
    void fetchIcons();                                 // of what it offers
    bool get(const std::string& id, std::string* why); // chosen from now on, and kept up to date
    bool remove(const std::string& id, std::string* why);
    bool ask(const std::string& id, const std::string& note, std::string* why); // of whoever looks after the fleet

    // For whoever sits there (self_service).
    bool askForHelp(const std::string& subject, const std::string& note, std::string* why);

    bool asksForHelp() const { return hasFleet() && m_config.selfService.help; }

    bool showsPrograms() const { return m_config.selfService.programs && m_host.listsPrograms(); }

    std::vector<std::string> services() const
    {
        return m_host.restartsServices() ? m_config.selfService.services : std::vector<std::string>();
    }

    std::vector<FleetAdvice::Item>
    attention() const; // what this computer needs: disks that are nearly full, and rules it fails

    std::optional<base::TimePoint> advisedAt() const
    {
        return m_config.selfService.health ? m_state.advice.at : std::nullopt;
    }

    std::vector<ProductStatus> status() const;
    std::string machineId() const;

    std::string platform() const { return m_host.platform(); }

    const std::vector<State::Past>& history() const { return m_state.history; }

    std::vector<std::pair<std::string, std::string>> facts() const; // about this machine, name and value
    static std::string when(base::TimePoint t);                     // in this computer's time: "2026-12-22 20:45"
    std::string clock() const;                                      // now, in this computer's time: "2026-12-22 20:45"
    static std::string headline(const std::vector<ProductStatus>& all); // all of it in one sentence

private:
    bool nameMachine(std::string* why); // makes an ID when neither the settings nor the computer have one

    struct Offer
    {
        enum class Kind
        {
            NotChecked,
            Current,
            Ready,
            Waiting,
            Refused
        };
        Kind kind = Kind::NotChecked;
        std::optional<base::Version> version = {};
        std::string reason = {};
        Artifact artifact = {}; // Ready only
        std::string notes = {};
        bool settings = false;                     // Refused by the machine's own settings
        std::optional<base::TimePoint> until = {}; // Waiting: the publisher's time
        std::optional<base::TimePoint> floor = {}; // the publisher's date, passed or not
        int forceAfterHours = -1;
        bool back = false;     // Ready: the publisher goes back to an older version
        bool undoable = true;  // a person may go back from it to the version before
        bool olderToo = false; // a person may install it over a newer one, whatever that one says

        bool attended() const { return artifact.installer && artifact.installer->attended; }
    };

    // The operating system's own settings (EngineSystem.cpp)
    SystemKeeper systemKeeper();
    void keepSystem();
    void noteSystem(const SystemKeeper::Outcome& out);
    static void addEvents(const SystemKeeper::Outcome& out, SystemReport* report); // what the server is told of it
    void forgetSystem();
    void systemTold();
    bool m_looked = false;

    void joinFleet();
    ComputerDetails details() const;
    DiskReport disks() const;
    using Facts = std::vector<std::pair<std::string, std::string>>;
    void addHealth(Facts* out) const;
    void addSchedules(Facts* out) const;
    void addHelp(Facts* out) const;
    void addDetails(Facts* out) const; // of the computer
    void addFleet(Facts* out) const;   // its server, and what that may do here
    void addCommands(Facts* out) const;
    void addCatalogue(Facts* out) const; // the software's
    Commands::Outcome
    ordered(const fleet::Command& command); // an install somebody signed for; "" = the new client will know
    Commands::Outcome installOrdered(const fleet::Command& command);
    Commands::Outcome orderedBack(const fleet::Command& command);
    Commands::Outcome orderedAway(const fleet::Command& command);
    Commands::Outcome orderedDesk(const fleet::Command& command, const fleet::ApprovedBy& by, std::string* said);

    // The catalogue's part (EngineSoftware.cpp)
    bool managed(const std::string& id) const; // the settings name it
    void enlist(const std::string& id);        // a chosen one is a product like any other
    void delist(const std::string& id);
    bool choose(const std::string& id, bool fleet, std::string* why);
    void dropFailedChoices();
    // What the fleet puts on this computer (AssignedSoftware): installs what is missing, a few times at most.
    void followAssigned();
    AssignedSoftware::Items assigned() const;
    void keepAssigned(const std::string& id); // it is here: from now on it is the fleet's choice
    void putAssigned(const std::string& id);
    std::string assignedWhy(const std::string& id) const; // why it isn't installed now, "" = it is
    bool held() const;                                    // nothing installs by itself now
    // What a version is looked at for. Back: a person or a failed health check wants the one before, and an Updraft
    // package needs no grant for that, as on the agent; a vendor's installer does. Leaving: whatever became of its
    // grant, it may go.
    enum class For
    {
        Install,
        Back,
        Leaving
    };
    std::string grantRefusal(const Artifact& artifact, const Product& product, bool* settings,
                             For what = For::Install) const;
    InstallPermit::Facts permitFacts(const Artifact& artifact, const Product& product, For what = For::Install) const;
    SoftwareOffer::Facts offerFacts(const std::string& id, std::string* version) const;
    std::string targetOf(const std::string& id, const Grant& grant,
                         std::string* version) const; // "" or why there is none to install now
    void addOffered(const Catalog& catalog, std::vector<SoftwareStatus>* out) const;
    SoftwareStatus softwareOf(const std::string& id) const;
    void describe(SoftwareStatus* status, const Catalog::Package& package) const; // as the catalogue does
    std::string removalRefusal(const std::string& id, const ProductState& p) const;
    static std::optional<InstallerSpec> installerOf(const ProductState& p);
    bool takeAway(const std::string& id, std::string* why);
    bool removed(const Product& product, std::string* why);
    bool notRemoved(const Product& product, const std::string& message, std::string* why);
    void settleRemoval(const Product& product, const std::string& trouble);
    void tellRemoval(const Product& product, const base::Version& version, bool ok, State* next) const;
    base::Json softwareReport() const;
    std::string readyReason(const Product& product, const Offer& offer) const;
    base::Result<Manifest> manifest(const Product& product,
                                    const base::Version& version) const; // when its signature counts here
    base::Json about() const;                                            // this computer, for its fleet server
    base::Json trustReport() const;
    base::Json productsReport() const;
    base::Json stateReport(base::Json products, const base::Json& groups) const;
    base::Json telemetryReport(const base::Json& groups) const;
    void tellEnd(const Product& product, const Attempt& attempt, const std::string& from);
    std::string followTrust();   // a newer trust.json, when there is one: "" or why it was not used
    std::string scopeId() const; // what the trust file calls this machine: the agent's hash
    std::string acceptPolicy(const Policy& policy, const std::string& sha256,
                             const std::string& signer); // "" = accepted and remembered
    ResolveContext contextOf(const Product& product) const;
    Offer offerFor(const Policy& policy, const Product& product) const;
    Offer offerOf(const Policy& policy, const Product& product, const ResolveContext& ctx,
                  const Resolution& resolution) const; // the newer version that this comes to
    Resolution resolved(const Policy& policy, const ResolveContext& ctx) const;
    std::vector<std::string> ownGroups() const;                               // host groups of this computer's own file
    Offer backTo(const Product& product, const base::Version& version) const; // the publisher wants an older one
    Offer exactly(const Product& product, const base::Version& version,
                  For what = For::Install) const; // this very version, whatever the policy offers
    void noteOffers();                            // since when each is on offer
    std::string refusal(const Manifest& manifest, const Product& product, bool* settings,
                        For what = For::Install) const;
    static std::string fileName(const Artifact& artifact);
    std::string vendorAddress(const Artifact& artifact, Address* from) const;

    InstallGate::Result gate(const Product& product, const Offer& offer) const; // when it may install by itself
    bool due(const Product& product) const;
    void installThese(const std::vector<const Product*>& all);
    void say(const std::string& what, const Product& product, const Offer& offer) const; // to the window
    bool run(const Product& product, const Offer& offer, std::string* why);
    RunResult runInstaller(const Product& product, const Offer& offer, const std::string& file); // the vendor's
    bool execute(const Product& product, const Offer& offer, const std::string& file, std::string* why);
    std::string health(const Product& product) const; // "" = healthy, or not asked for
    bool unhealthy(const Product& product, const Offer& offer, const std::string& ill, std::string* why);
    bool goBack(const Product& product, const Offer& older, bool chosen, std::string* why); // chosen: by a person
    bool setUp(const Product& product, const Offer& offer, const std::string& file,
               std::string* why);                     // an Updraft package
    std::string own(const std::string& folder) const; // this client's program there
    std::string proof(const std::string& program,
                      const base::Version& version) const; // "" when it runs and is that version
    bool startNext(const Product& product, const Offer& offer, const std::vector<std::string>& args,
                   std::string* why); // the client in the folder `next`
    std::string platformOf(const Product& product) const;
    bool handOver(const Product& product, const Offer& offer, const std::string& file,
                  std::string* why); // the new client replaces this one, once this one has ended
    // An .msi stops the service it replaces, so a copy of this client runs it.
    bool handToCopy(const Product& product, const Offer& offer, const std::string& file, std::string* why);
    std::string setUpMsi(const base::Version& version, bool* restart); // "" or why not, and it is as before
    std::string selfRefusal(const Artifact& artifact) const;
    bool finished(const Product& product, const Offer& offer, bool restart, const std::string& failed,
                  std::string* why);
    void settleSelf(const Product& product);
    void settle(); // an install that was cut off
    std::string undoRefusal(const Product& product,
                            const ProductState& p) const; // for a person: "" = they may go back from it
    std::string uninstallRefusal(const Product& product, const Offer& current, const Offer& older) const;
    std::string
    uninstallerRefusal(const InstallerSpec& spec) const; // "" = this system can run it, and tell how it ended
    std::string runUninstaller(const InstallerSpec& spec, const base::Version& version) const; // "" = it is gone
    bool known(const std::string& product, std::string* why) const; // it is in the settings, and was checked
    bool save(State next, std::string* why);                        // nothing changes unless it is on the disk
    std::string fetch(const Product& product, const Offer& offer,
                      std::string* file) const; // "" = a verified private copy is at *file
    Attempt judge(const InstallerSpec& spec, const RunResult& result, bool* restart) const;
    bool remember(const Product& product, Attempt::Result result, const base::Version& version,
                  const std::string& message, std::string* why);
    ProductStatus statusOf(const Product& product) const;
    void describe(ProductStatus& status, const Product& product, const ProductState& state, const Offer& offer) const;
    void describeOffer(ProductStatus& status, const Product& product, const ProductState& state,
                       const Offer& offer) const;
    static void tell(ProductStatus* status, ProductStatus::Kind kind, std::string state, std::string message,
                     std::string advice = {});

    Host& m_host;
    Config m_config;
    std::string m_folder;
    StateFile m_file;
    State m_state;
    Trust m_trust;
    std::string m_trustRefused;     // why the newest trust file was not used; "" = it was
    std::optional<Policy> m_policy; // as last checked
    std::map<std::string, Offer> m_offers;
    Step m_step;                            // which of how many packages
    std::unique_ptr<Catalogue> m_catalogue; // from open() on
    std::string m_catalogueTrouble;
    std::map<std::string, std::string> m_accepted; // product -> the licence a signed command accepted, for this run
    std::unique_ptr<Membership> m_membership;      // null without a fleet server
    std::unique_ptr<Commands> m_commands;          // likewise
    std::string m_fleetTrouble;
    bool m_nothingYet = false;
    bool awaitsFirstPolicy(const std::string& why) const;
    static std::string reportedName(const std::string& name, Charset::Name charset);
    bool m_automatic = false; // nobody asked for what runs now
    bool m_takesOver = false;
    bool m_handedOver = false;
};

} // namespace updraft::legacy
