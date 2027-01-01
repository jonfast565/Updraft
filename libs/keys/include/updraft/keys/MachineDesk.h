// +--------------------------------------------------------------------------------------------------+
// | File:        MachineDesk.h                                                                       |
// | Description: What a person's own key does about machines: codes they join with, vouching for     |
// |              them, and settings a server may not approve.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Time.h"
#include "updraft/certs/EnrolledMachine.h"
#include "updraft/keys/Export.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/SettingsFile.h"
#include "updraft/model/SettingsSchema.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::keys
{

// What a person's own key does about machines: codes they join with, vouching for them, and settings a server may not
// approve. The keys stay here; what comes out is what the fleet server is sent (MachineRegister.h, SettingsDesk.h). For
// the console and updraftctl alike.
class UPDRAFT_KEYS_EXPORT MachineDesk
{
public:
    using Json = base::Json;
    using TimePoint = base::TimePoint;

    MachineDesk(KeyRing& ring, const KnownFleet& fleet)
        : m_ring(ring),
          m_fleet(fleet)
    {}

    struct CodeFor
    {
        int uses = 1;
        int days = 7;
        // machine: only for this one, "" = whoever has it
        std::string label;
        std::string machine;
        bool old = false; // for an old system, whose key is made from the code
        // What the fleet server says it is (serverIn), for an old system: the code vouches for it where the trust file
        // says nothing of it.
        VouchedServer server{};
    };

    struct Code
    {
        std::string text;
        Json body;
    }; // the text is shown once and kept nowhere; the body goes to /admin/enrollment/codes

    std::optional<Code> newCode(const CodeFor& what, TimePoint now, std::string* why);

    // The least an agent.json needs to join by itself; for an old system its config.jsn, with the server's address for
    // those (http, --old-clients-port).
    static Json settingsFile(const certs::Certificate& root, const std::string& server, const std::string& code,
                             bool old);

    static VouchedServer serverIn(const Json& list);    // who the server is, from that answer
    bool isUnlisted(const VouchedServer& server) const; // the trust file says nothing of it
    // The answer of /admin/enrollment, checked with what this computer knows.
    std::vector<certs::EnrolledMachine> read(const Json& list);
    // For /admin/machines/<id>/vouch: that this is its key, and `name` what it is called (MachineName::reported).
    // nullopt and why when this person can't.
    std::optional<Json> vouch(const certs::EnrolledMachine& m, const std::string& name, TimePoint now,
                              std::string* why);

    // The answer of /admin/machine-settings/waiting: what would be approved. Show it to the person first: the server
    // could have put anything in it.
    static constexpr std::chrono::hours kMaxAhead{ 24 };

    struct Waiting
    {
        SettingsFile file;
        std::string text;
        Json before;
    };

    static std::optional<std::vector<Waiting>> waiting(const Json& answer, std::string* why);
    // Each value that would change, and for how many machines: "terminal.shell: /bin/sh (3 machines)", "install fix,
    // required (1 machine)".
    using Names = std::function<std::string(const std::string& machine)>; // what a person calls it
    static std::vector<std::string> describe(const std::vector<Waiting>& all, const Names& names = {},
                                             std::size_t named = kNamed);
    static constexpr std::size_t kNamed = 6; // machines a line names before "and 3 more"
    // What an approval also does, and no value shows: the whole part of a machine is replaced.
    static std::vector<std::string> rest(const std::vector<Waiting>& all, const Names& names = {},
                                         std::size_t named = kNamed);
    // "web01 (3fa2b1c4), db02 (77aa01bb) and 3 more": the name is the server's word, the id is what gets approved.
    static std::string list(const std::vector<std::string>& machines, const Names& names, std::size_t named = kNamed);
    std::optional<Json> approve(const std::vector<Waiting>& all, TimePoint now,
                                std::string* why); // for /admin/machine-settings/approved

private:
    using Changes = std::map<std::string, std::vector<std::string>>; // what changes, and on which machines

    static std::vector<std::string> software(const Waiting& w);
    static void addValues(const Waiting& change, Changes* changes); // of its settings, not of software
    static void approvePart(const std::vector<Waiting>& all, SettingsSchema::Part part, const std::string& secret,
                            Json* files);

    struct Me
    {
        std::string secret;
        certs::Certificate certificate;

        ~Me() { base::Secret::wipe(secret); }
    };

    std::optional<Me> me(std::string_view right, TimePoint now, std::string* why); // may I, and with what

    KeyRing& m_ring;
    const KnownFleet& m_fleet;
};

} // namespace updraft::keys
