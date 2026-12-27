// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareOffer.h                                                                     |
// | Description: What somebody at a machine may do with one package of the catalogue.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Export.h"
#include "updraft/model/Grant.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What somebody at a machine may do with one package of the catalogue. The one set of rules for the agent and the
// clients for old systems: each says what it found out, and gets one word for why something can't be done, "" when it
// can.
class UPDRAFT_MODEL_EXPORT SoftwareOffer
{
public:
    struct Facts
    {
        bool portal = true;                        // portal.enabled
        bool working = false;                      // something is being done with it
        bool managed = false;                      // the settings name it: not a person's to choose
        bool chosen = false;                       // somebody chose it here, or a signed command did
        bool required = false;                     // the fleet put it here to stay (AssignedSoftware)
        bool waiting = false;                      // a version waits to be installed
        const Catalog::Package* package = nullptr; // null: the catalogue doesn't have it
        std::optional<Grant> grant;                // the one that counts here
        std::string platform;
        std::vector<std::string> groups;   // host groups and categories of this machine
        std::string installed;             // the version, "" = it isn't
        std::string target = "no-version"; // why the policy has no version to install now, "" = it has
        bool newer = false;                // ...and that version is newer than the installed one
                                           // updates are paused; external_installers.enabled
        bool paused = false;
        bool vendors = true;
        std::string system;  // why the package manager can't install it
        std::string removal; // why this machine can't take it off
                             // requests are sent; one was, lately
        bool requests = false;
        bool asked = false;
        bool denied = false; // ...and somebody said no
    };

    explicit SoftwareOffer(Facts facts)
        : m(std::move(facts))
    {}

    std::string
    assign() const; // why the fleet can't put it here: as install(), but nobody has to be offered it or asked
    std::string
    install() const; // off, working, managed, not-offered, not-granted, installed, other-platform, ..., approval
    std::string remove(bool person) const; // person: asked for here; else by a signed command
    std::string request() const;
    std::string state() const; // available | installed | update | working | waiting | unavailable | withdrawn

    // How it stands in a word or two, in the order in which a list sorts by it.
    enum class Standing
    {
        UpdateReady,
        Waiting,
        Installed,
        Withdrawn,
        Asked,
        Available,
        NeedsApproval,
        Unavailable
    };
    static Standing standing(std::string_view state, std::string_view install, std::string_view request);
    // How that shows beside many others. What can simply be had says nothing, the two commonest others are a mark on
    // the picture, and only the rest takes words. A reader of the screen is always told the words.
    enum class Mark
    {
        Words,
        Nothing,
        Tick,
        Lock
    };
    static Mark mark(Standing standing);
    // What somebody can look for by how it stands; it goes together with every other filter.
    enum class Wanted
    {
        Any,
        Available,
        Installed,
        Updates,
        Approval,
        Unavailable
    };
    static bool wanted(Wanted what, Standing standing, bool installed);
    static std::string text(std::string_view why); // the word as a sentence, for a person

    static constexpr std::size_t kMaxNote = 300; // characters somebody may write to a request
    static bool validNote(std::string_view note);

    // Whether a request of that time still stands; not when this computer's clock went back since, or nobody could ask
    // again for years.
    static bool stands(base::TimePoint asked, base::TimePoint now)
    {
        return now >= asked && now - asked < std::chrono::hours(24);
    }

private:
    std::string inTheWay() const; // what keeps it from being installed, whoever wants it
    Facts m;
};

} // namespace updraft
