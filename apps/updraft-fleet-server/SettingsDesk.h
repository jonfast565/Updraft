// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsDesk.h                                                                      |
// | Description: The settings of the fleet's machines, in layers: all of them, then each value of a  |
// |              category ("role.kiosk") in the order of the categories, then each group in the      |
// |              order the admin gave them, then the single machine.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "FleetTrust.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/model/SettingsFile.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// The settings of the fleet's machines, in layers: all of them, then each value of a category ("role.kiosk") in the
// order of the categories, then each group in the order the admin gave them, then the single machine. What comes later
// wins, setting by setting. This works out what each machine should have and signs it for that machine alone
// (model/MachineSettings.h). The machine's own categories go along, as `categories`. The third part, `software`, comes
// from Assignments and has no layers.
//
//   GET  /admin/machine-settings                 -> {"layers": [{"scope": "fleet" | "category" | "group" | "machine",
//   "name", "settings", "by", "at"}], "waiting": n} PUT  /admin/machine-settings {"scope", "name", "set":
//   {"scripts.enabled": true, "report.label": null}}     null: this layer says nothing about it PUT
//   /admin/machine-settings {"order": ["<group>", ...]} GET  /admin/machine-settings/machines/<id>   -> {"settings":
//   /{"<path>": {"value", "from"}}, "groups", "files": {"<part>": {"serial", "current"}}, "seen"}
//   GET  /admin/machine-settings/states          -> {"machines": {"<id>": {"<entry>": {"state", "why"}}}}   how the
//   operating system's settings stand (SystemReport) GET  /admin/machine-settings/waiting         -> {"files":
//   [{"file", "before"}]}      what this server may not sign: a person's key has to POST /admin/machine-settings/signed
//   {"files": [{"file", "signature"}]}
//
// Only an admin signed in with an account of their own changes a layer (accounts::Access::Approving); that change is
// what everything signed later comes from, also for machines that join afterwards. Used under the server's lock.
class SettingsDesk
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    using Part = updraft::SettingsSchema::Part;
    static constexpr std::size_t kMostLayers = 5000;
    static constexpr std::size_t kMostApproved = 1000;

    SettingsDesk(updraft::db::Database& db, FleetTrust& trust, ServerApprover& approver, AuditLog& audit)
        : m_db(db),
          m_trust(trust),
          m_approver(approver),
          m_audit(audit)
    {}

    static bool createTables(updraft::db::Database& db);

    // For the answer to a machine's report: [{"file", "signature"}], null = it has what it should have.
    Json forMachine(const std::string& machine, const std::vector<std::string>& groups, const Json& seen,
                    TimePoint now);
    // The same question without signing anything: changes when there is something new for it, "" = there isn't.
    std::string waitsFor(const std::string& machine, const std::vector<std::string>& groups, const Json& seen,
                         TimePoint now) const;

    Answer list(TimePoint now) const;
    Answer change(const Json& body, const std::string& who, TimePoint now);
    Answer machine(const std::string& machine) const;
    Answer states() const;
    Answer waiting(TimePoint now) const;
    Answer takeApproved(const Json& body, const std::string& who, TimePoint now);

private:
    struct Layer
    {
        std::string scope;
        std::string name;
        Json settings;
        std::string by;
        std::string at;
        std::int64_t place = 0;
    };

    struct File
    {
        std::int64_t serial = 0;
        std::string text;
        std::string signature;
        Json settings = Json::Object{};
    };

    struct Known
    {
        std::string machine;
        std::vector<std::string> groups;
        Json seen;
    };
    enum class Due
    {
        Nothing,
        Send,
        Sign
    };

    // Everything a machine's settings come from.
    struct Plan
    {
        std::vector<Layer> layers; // in the order they apply
        std::map<std::string, std::vector<std::string>>
            categories;                       // machine -> its values, in the order of the categories
        std::map<std::string, Json> software; // machine -> what is put on it (Assignments)
        std::vector<std::string> categoriesOf(const std::string& machine) const;
        std::vector<const Layer*> of(const std::string& machine, const std::vector<std::string>& groups) const;
        Json wanted(const std::string& machine, const std::vector<std::string>& groups, Part part) const;
    };

    static updraft::base::Json note(const std::string& why);
    static updraft::base::Json words(const std::vector<std::string>& all);
    static std::string column(updraft::SettingsSchema::Part p);

    std::string
    togetherProblem() const; // "" or which machine would get lists that are too long, or two entries about the same
    std::vector<Layer> layers() const;             // in the order they apply
    Plan plan(const std::string& only = {}) const; // only: the software of one machine
    static std::string placeProblem(const std::string& scope, const std::string& name,
                                    const updraft::fleet::MachineCategories& categories);
    // Why this can't be set for that scope, "" = it can.
    static std::string settingProblem(const std::string& scope, const std::string& path, const Json& value);
    Answer keep(const Layer& layer, const std::vector<std::string>& paths,
                TimePoint now); // the last step of change(), which changed `paths`; no settings left = no layer
    // Has the server approve `wanted` and keeps it as `held`; false: it waits for a person, or could not be saved.
    bool approve(const std::string& machine, Part part, const Json& wanted, std::optional<File>* held, TimePoint now);
    void addWaiting(const Plan& all, const Known& known, TimePoint now, Json* files) const; // of one machine
    std::optional<File> file(const std::string& machine, Part part) const;
    bool save(const std::string& machine, Part part, const File& f) const;
    bool counts(const std::string& machine, Part part, const File& f, TimePoint now) const;
    Due due(const std::string& machine, Part part, const Json& wanted, const std::optional<File>& held,
            const Json& seen, TimePoint now) const;
    static updraft::SettingsFile fresh(const std::string& machine, Part part, const Json& settings,
                                       const std::optional<File>& held, TimePoint now);
    Json systemOf(const std::string& machine) const;
    std::vector<Known> machines() const;
    std::optional<Known> known(const std::string& machine) const;
    Answer reorder(const Json& order, TimePoint now);

    updraft::db::Database& m_db;
    FleetTrust& m_trust;
    ServerApprover& m_approver;
    AuditLog& m_audit;
};
