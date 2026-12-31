// +--------------------------------------------------------------------------------------------------+
// | File:        MachinesCommand.h                                                                   |
// | Description: updraftctl fleet enroll-code|enrolled|vouch|shut-out|let-in|join-again|settings:    |
// |              which machines belong to the fleet, and what they are set to.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/keys/MachineDesk.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet enroll-code|enrolled|vouch|shut-out|let-in|join-again|settings: which machines belong to the fleet,
// and what they are set to.
class MachinesCommand
{
public:
    static bool owns(const std::string& verb);
    static int run(const std::vector<std::string>& args); // the verb and its arguments

    // A value as typed, by what the setting holds: true, 60, ask, "a,b" for a list, JSON for the rest. nullopt and why
    // when it does not fit.
    static std::optional<updraft::base::Json> valueOf(const std::string& path, const std::string& text,
                                                      std::string* why);

    // The key --key or UPDRAFT_APPROVAL_KEY names, in a ring of its own, else this computer's saved ones. nullptr and
    // *why when it can't be read.
    static std::shared_ptr<updraft::keys::KeyRing> ringFor(const updraft::base::CommandLine& p, std::string* why);

private:
    using Json = updraft::base::Json;

    static updraft::base::CommandLine options();
    static std::string standing(const updraft::certs::EnrolledMachine& m);
    static std::string nameOf(const updraft::certs::EnrolledMachine& m,
                              const std::map<std::string, std::string>& called);
    static std::string nameNote(const updraft::certs::EnrolledMachine& m,
                                const std::map<std::string, std::string>& called);
    static bool isNamed(const updraft::certs::EnrolledMachine& machine, const std::vector<std::string>& named);
    static bool needsVouch(const updraft::certs::EnrolledMachine& machine, const std::string& name);
    static std::vector<std::string> idsOf(const Json& machines, const std::string& given);
    static Json listOf(const std::string& text);

    explicit MachinesCommand(const updraft::base::CommandLine& p)
        : m_p(p)
    {}

    bool withKey(std::string* why); // the key and the fleet that --key, --root and --trust name, or this computer's own
    int code();
    int list();
    int vouch();
    // What a person has to give before this machine is vouched for, as a line to print; "" when nothing is missing.
    std::string missing(const updraft::certs::EnrolledMachine& machine, const std::string& name,
                        const std::map<std::string, std::string>& called) const;
    int access(const char* what);
    int settings();
    int showSettings();
    int showMachine(const std::string& id);
    int setSettings(const std::vector<std::string>& pairs);
    int order(const std::vector<std::string>& groups);
    int approveSettings();

    std::optional<Json> call(const std::string& method, const std::string& path, const Json& body,
                             std::string* why) const;
    std::optional<std::map<std::string, std::string>>
    names(std::string* why) const; // what the server says each machine is called
    static int bad(const std::string& why);
    static int fail(const std::string& why);

    const updraft::base::CommandLine& m_p;
    std::shared_ptr<updraft::keys::KeyRing> m_ring;
    std::shared_ptr<updraft::keys::KnownFleet> m_fleet;
    std::unique_ptr<updraft::keys::MachineDesk> m_desk; // made by withKey()
};
