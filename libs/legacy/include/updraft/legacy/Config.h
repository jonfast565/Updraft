// +--------------------------------------------------------------------------------------------------+
// | File:        Config.h                                                                            |
// | Description: The machine owner's settings: the agent's own key names (docs/agent-settings.md),   |
// |              as many as this client can honour.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/Proxy.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/MaintenanceWindow.h"
#include "updraft/model/RestartConfig.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/UndoRule.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::legacy
{

// The machine owner's settings: the agent's own key names (docs/agent-settings.md), as many as this client can honour.
// Any other key is an error, so nobody believes in a setting that does nothing here.
struct UPDRAFT_LEGACY_EXPORT Config
{
    static constexpr std::size_t kMaxBytes = 256 * 1024;

    std::string rootKey;             // the key in root_certificate, 32 raw bytes: its trust file says who may sign
    Address updates;                 // what source.url names
    std::optional<Address> releases; // of a project on GitHub (policy_repo), whose releases are not among its updates
    std::string policyPath = "channels.json";
    std::int64_t minPolicySerial = 0;
    std::string machineId; // "" = made from the computer's name
    std::vector<std::string> hostGroups;
    std::vector<std::string> categories;        // "role.kiosk": what the fleet sorts this machine by
    std::vector<std::string> audiences() const; // both: a package may be for either
    std::string applications; // Macs: where applications from archives go, "" = the system's own folder
    std::vector<Product> products;
    int undoWindowHours = UndoRule::kHours; // how long after an update a person may go back from it, 0 = never
    bool automatic = false;                 // install_mode for all that have none of their own
    bool asks = false;                      // it is there, and says "ask": then also for this client itself
    InstallSchedule schedule;               // when what installs by itself may
    MaintenanceWindow window;
    std::optional<Proxy> proxy; // instead of the system's

    // Vendors' installers: which ones is said by the catalogue's grants. withoutGrant: the products of these settings
    // need none.
    struct ExternalInstallers
    {
        bool enabled = true;
        bool withoutGrant = false;
    } external;

    struct Portal
    {
        bool enabled = true;
    } portal; // people here may install, remove and ask for software of the catalogue

    // Its fleet server, when it has one that old clients can reach (updraftfleetd --old-clients-port):
    // http://server:port
    struct Report
    {
        std::optional<Address> server;
        bool find = true;       // looks for it on this network when it does not answer
        bool state = true;      // what is installed here and how installs ended
        bool telemetry = false; // the system's version and how long it runs
        bool identify = false;  // what this computer is called
        bool disks = false;     // every fixed volume with its space
        bool details = false;   // make, model, addresses, who is signed in; without a word of its own as identify
        bool commands = false;  // takes signed commands from the server's answers
        bool live = false;      // asks every few seconds whether there are any; without a word of its own as commands
        bool software = false;  // what was chosen from the catalogue
        bool requests = false;  // what somebody here asks for
    } report;

    // of signed commands: off until they are turned on and their languages named
    struct Scripts
    {
        bool enabled = false;
        std::vector<std::string> interpreters;
        int maxOutputKib = 1024;
    } scripts;

    bool selfUpdate = true;  // this client takes newer versions of itself
    RestartConfig restart;   // of a signed command
    bool messages = true;    // shows what a signed command has to say to the people here
    SystemItems system;      // how the operating system is to be
    bool automation = false; // takes commands that no person signed (Account::Kind::Automation)
    std::string buildFolder; // where those may put and get files

    // files a signed command may ask for, by name
    struct Collect
    {
        bool enabled = false;
        std::map<std::string, std::vector<std::string>> entries; // name -> full paths, * and ? in the file name
        int maxKib = 2048;
    } collect;

    // a person elsewhere looks at these disks and moves files (legacy::FileWork)
    struct Files
    {
        bool enabled = false;
        bool change = false;
        std::vector<std::string> folders; // full paths; none: everything
        int atOnce = 4;                   // kept for the settings' sake: here they follow each other
        int maxMinutes = 60;
        int maxGib = 16;
        static constexpr std::size_t kMostFolders = 64;
    } files;

    // the agent's keys, but for macros: a person elsewhere sees this screen (legacy::Desk)
    struct Desktop
    {
        bool enabled = false;
        bool control = false; // and moves the mouse and types
        bool ask = true;      // the person here has to allow each session
        int maxMinutes = 60;
        int maxFps = 60;
    } desktop;

    // what whoever sits there can see and do without an administrator
    struct SelfService
    {
        bool health = true;   // how the computer is, and the fleet's rules it fails
        bool programs = true; // what runs for them, and ending it
        bool help = false;    // asking the fleet for help
        static constexpr std::size_t kMostServices = 32;
        std::vector<std::string> services; // they may restart these, with their own rights
    } selfService;

    std::string enrollCode;         // joins the fleet with it, then takes it out of the file
    std::vector<std::string> locks; // settings the fleet can't change here
    std::string own;                // the file as it is; "" = the fleet decides nothing here

    // The settings of the fleet that this client can follow (SettingsSchema's names); the others are said to be
    // ignored.
    static const std::vector<std::string_view>& followed();

    const Product* product(std::string_view name) const;
    static std::optional<Config> fromJson(std::string_view json, const Paths& paths, std::string* error,
                                          bool secure = false);
};

} // namespace updraft::legacy
