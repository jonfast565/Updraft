// +--------------------------------------------------------------------------------------------------+
// | File:        Engine.h                                                                            |
// | Description: Check, verify, copy, run, remember: one step after the other, on the caller's       |
// |              thread.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/ProductStatus.h"
#include "updraft/legacy/SoftwareStatus.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/Waiting.h"
#include "updraft/model/FleetAdvice.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::legacy
{

// Check, verify, copy, run, remember: one step after the other, on the caller's thread. Only one engine may use a state
// folder at a time; the programs make sure of that before they create one. This is what the clients' windows and
// command lines know of it; src/engine has a class for each part of the work, and what a system can't do its Host
// leaves out.
class UPDRAFT_LEGACY_EXPORT Engine
{
public:
    static std::unique_ptr<Engine> make(Host& host, Config config, std::string folder);

    Engine() = default;
    virtual ~Engine() = default;
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    virtual bool open(std::string* why) = 0;  // read the state; before anything else
    virtual bool check(std::string* why) = 0; // read the policy and what it offers; runs nothing
    virtual bool install(const std::string& product, std::string* why) = 0; // a person asked for it; needs a check
    // What may install by itself now: install_mode "auto", what a person chose to install later, and what the publisher
    // forces after a while. Each version once, and nothing while updates are paused.
    virtual void installAutomatic() = 0;
    virtual void installAll() = 0; // a person asked for everything that needs no answers

    // Its fleet server hears what is new here, and may have settings: true = there are new ones, so everything has to
    // be read again. What went wrong is for fleetTrouble(); updates go on without it.
    virtual bool talk(bool takeCommands = true) = 0;

    // Asks the fleet server whether anything waits for this computer, and nothing else: no record changes by it.
    virtual Waiting hear() = 0;

    virtual bool isCurrent() const = 0; // no other program of this client has written the records since

    // Signed commands that came with the answer: does what they say; talk() tells how it went.
    virtual bool hasOrders() const = 0;

    virtual bool isDue() const = 0; // something that was planned wants a check now: a restart

    virtual bool plans() const = 0; // there is such a thing

    virtual void obey() = 0;

    virtual const std::string& fleetTrouble() const = 0;

    virtual bool nothingYet() const = 0; // the last check found a fleet that has published nothing so far

    virtual bool hasFleet() const = 0;

    // A person's choices, kept until they change them.
    virtual bool pause(bool paused, std::string* why) = 0;

    virtual bool paused() const = 0;

    virtual bool skip(const std::string& product, std::string* why) = 0; // the version on offer
    virtual bool offerAgain(const std::string& product, std::string* why) = 0;
    virtual bool later(const std::string& product, const std::string& when,
                       std::string* why) = 0; // "window", or a time like 2026-12-20 02:00
    virtual bool setChannel(const std::string& product, const std::string& channel,
                            std::string* why) = 0; // needs a check

    virtual void takesOver() = 0; // before open(): this client runs beside the one it is to replace

    virtual bool takeOver(const std::string& product, std::string* why) = 0;
    // The same for a client that came by an .msi: this is a copy of the old one, and that version's .msi replaces it.
    virtual bool replaceBy(const std::string& product, const std::string& version, std::string* why) = 0;
    static const base::Version& version(); // of this client
    virtual bool rollBack(const std::string& product, std::string* why,
                          bool byItself = false) = 0; // to the version before, and skips the one it leaves
    virtual bool reinstall(const std::string& product, std::string* why) = 0;
    static std::optional<base::TimePoint> laterTime(const std::string& text, base::TimePoint now, std::string* why);

    // What the catalogue offers here, and what was chosen from it. Needs a check.
    virtual std::vector<SoftwareStatus> software() const = 0;
    virtual void fetchIcons() = 0;                                 // of what it offers
    virtual bool get(const std::string& id, std::string* why) = 0; // chosen from now on, and kept up to date
    virtual bool remove(const std::string& id, std::string* why) = 0;
    virtual bool ask(const std::string& id, const std::string& note,
                     std::string* why) = 0; // of whoever looks after the fleet

    // For whoever sits there (self_service).
    virtual bool askForHelp(const std::string& subject, const std::string& note, std::string* why) = 0;

    virtual bool asksForHelp() const = 0;

    virtual bool showsPrograms() const = 0;
    virtual bool opensFiles() const = 0; // for people of the fleet

    virtual std::vector<std::string> services() const = 0;

    virtual std::vector<FleetAdvice::Item>
    attention() const = 0; // what this computer needs: disks that are nearly full, and rules it fails

    virtual std::optional<base::TimePoint> advisedAt() const = 0;

    virtual std::vector<ProductStatus> status() const = 0;
    virtual std::string machineId() const = 0;

    virtual std::string platform() const = 0;

    virtual const std::vector<State::Past>& history() const = 0;

    virtual std::vector<std::pair<std::string, std::string>> facts() const = 0; // about this machine, name and value
    static std::string when(base::TimePoint t); // in this computer's time: "2026-12-22 20:45"
    virtual std::string clock() const = 0;      // now, in this computer's time: "2026-12-22 20:45"
    static std::string headline(const std::vector<ProductStatus>& all); // all of it in one sentence
};

} // namespace updraft::legacy
