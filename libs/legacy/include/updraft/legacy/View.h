// +--------------------------------------------------------------------------------------------------+
// | File:        View.h                                                                              |
// | Description: What the small clients' windows show, worded like the Qt agent's (libs/ui): a       |
// |              status, and the tabs Updates, History and This computer.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/ProductStatus.h"
#include "updraft/legacy/SoftwareStatus.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/stuffit/Charset.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::legacy
{

class Ini;

// What the small clients' windows show, worded like the Qt agent's (libs/ui): a status, and the tabs Updates,
// History and This computer. Made here once; Contents says what goes where.
struct UPDRAFT_LEGACY_EXPORT View
{
    enum class Tone
    {
        Neutral,
        Accent,
        Success,
        Warning,
        Danger
    }; // as ui_style::Theme's

    struct Badge
    {
        Tone tone = Tone::Neutral;
        std::string text;
    };

    struct Software
    {
        std::string name;
        std::string installed;
        std::string target;
        std::string channel;
        Badge state;
        // about it, when it is selected
        std::string title;
        std::string text;
        std::string notes;
        bool canInstall = false;
        bool canLater = false;
        bool canWindow = false;
        bool canReinstall = false;
        bool skipped = false;
        std::string previous; // to roll back to; "" = nothing
    };

    struct Event
    {
        std::string when;
        std::string product;
        std::string version;
        Badge result;
        std::string note;
    };

    // Of the software in the fleet's catalogue, which somebody here can get.
    struct Package
    {
        std::string id;
        std::string name;
        std::string version;
        std::string category;
        std::string publisher;
        std::string summary;
        std::string tags; // with spaces between them
                          // for its picture: SoftwareIcons::picture
        std::string top;
        std::string icon;
        Badge state;
        int rank = 0;      // of the state: SoftwareOffer::Standing
        std::string text;  // about it, when it is selected: publisher, version, and why something can't be done
        std::string first; // what the main button does: "Install", "Update" or "Ask...", "" = nothing
        bool can = false;
        bool canRemove = false;
        bool isInstalled = false;

        SoftwareOffer::Mark mark() const { return SoftwareOffer::mark(SoftwareOffer::Standing(rank)); }

        std::string said() const
        {
            return mark() == SoftwareOffer::Mark::Words ? state.text : std::string();
        } // under its icon
    };

    std::string subtitle;   // "macos9-ppc, last checked 20:45"
    Badge status;           // all products in a few words
    std::string error;      // why nothing could be checked; "" = all is well
    std::string trouble;    // with the fleet server: updates may go on without it
    bool paused = false;    // nothing installs by itself
    bool canUpdate = false; // "Update now" has something to do
    std::vector<Software> software;
    std::vector<Package> packages;
    std::vector<Event> history;                             // newest first
    std::vector<std::pair<std::string, std::string>> facts; // the tab This computer
    Badge health;                                           // of this computer...
    std::string healthText;                                 // ...and what to do about it
    bool files = false;                                     // people of the fleet may see this computer's
    bool programs = false;                                  // people here may see and end their own
    bool help = false;                                      // and ask for help
    std::vector<std::string> services;                      // and restart these

    // `engine` is null when the settings or the records could not be read.
    static View of(const Engine* engine, const std::string& error, const std::string& checked, Charset::Name charset);
    std::string ini() const;                             // for a window in a program of its own...
    static View fromIni(std::string_view text);          // ...which reads it back
    static std::string plain(std::string_view markdown); // release notes without the marks

private:
    static Software about(const ProductStatus& s);
    static Package package(const SoftwareStatus& s);
    static const Badge& badgeOf(SoftwareOffer::Standing standing);
    static std::string textOf(const SoftwareStatus& s, const std::string& version, SoftwareOffer::Standing standing);
    static std::string whyNot(const SoftwareStatus& s);
    static Event event(const State::Past& past);
    void about(const Engine& engine); // this computer
    void addProducts(const std::vector<ProductStatus>& all, Charset::Name charset);
    void read(const Engine& engine, Charset::Name charset);
    void addSoftware(Ini* out) const;
    void addPackages(Ini* out) const;
    static Tone toneOf(ProductStatus::Kind kind);
    static std::string withoutLinks(std::string line); // only their words
    static std::string sentence(const std::string& s); // with a full stop, unless it ends with one
    static std::string oneLine(std::string_view s);
};

} // namespace updraft::legacy
