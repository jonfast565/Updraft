// What the console shows of a fleet at a glance, worked out from the reports of seven machines: versions, failures with
// and without a reason, rollbacks, approvals, scheduled updates and machines that went quiet. The answers for each
// filter are in fleet-summary.txt.
#include "CommandQueue.h"
#include "FleetSummary.h"
#include "MachineStore.h"
#include "ReportStore.h"
#include "support/AnswerFile.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <string>

using updraft::base::Json;
using updraft::base::Time;

class TstFleetSummary
{
public:
    void everyFilter()
    {
        std::string err;
        const auto db = updraft::db::Database::open("sqlite://:memory:", &err);

        REQUIRE_MESSAGE(db, err);

        MachineStore machines(*db);
        CommandQueue commands(*db);
        ReportStore reports(*db, machines, commands);

        REQUIRE((reports.createTables(&err) && machines.createTables(&err) && commands.createTables(&err)));
        UPDRAFT_COMPARE(reports.store(*Json::parse(kFirst), *Time::parseIso("2026-01-01T10:00:00Z")), 4);
        UPDRAFT_COMPARE(reports.store(*Json::parse(kLater), *Time::parseIso("2026-03-28T10:00:00Z")), 7);

        std::string text;

        for (const FleetSummary::Filter& filter :
             {
                 FleetSummary::Filter
                 {
                     "",
                     "",
                     7
                 },
                 FleetSummary::Filter
                 {
                     "acme",
                     "",
                     0
                 },
                 FleetSummary::Filter
                 {
                     "acme",
                     "stable",
                     7
                 },
                 FleetSummary::Filter
                 {
                     "acme",
                     "beta",
                     0
                 },
                 FleetSummary::Filter
                 {
                     "tool",
                     "",
                     400
                 },
                 FleetSummary::Filter
                 {
                     "none",
                     "",
                     7
                 },
                 FleetSummary::Filter
                 {
                     "",
                     "nightly",
                     7
                 }
             })
        {
            text += "# product \"" + filter.product + "\", channel \"" + filter.channel + "\", quiet after " +
                    std::to_string(filter.staleDays) + " days\n" +
                    FleetSummary(*db).build(filter, *Time::parseIso("2026-03-29T12:00:00Z")).dump(2) + "\n";
        }

        updraft::test::AnswerFile::compare(FLEET_SUMMARY_ANSWERS, text);
    }

private:
    static constexpr const char* kFirst = R"([
{"machine":"aaaaaaaa01","product":"acme","version":"1.0.0","outcome":"succeeded","channel":"stable"},
{"machine":"aaaaaaaa02","product":"acme","version":"1.0.0","outcome":"succeeded","channel":"beta"},
{"machine":"aaaaaaaa03","product":"acme","version":"2.0.0","outcome":"failed","from":"1.0.0","error_code":"verify","channel":"stable"},
{"machine":"aaaaaaaa04","product":"tool","version":"0.9.0","outcome":"succeeded"}])";
    static constexpr const char* kLater = R"([
{"machine":"aaaaaaaa01","product":"acme","version":"2.0.0","outcome":"rolledback","rollback":true},
{"machine":"aaaaaaaa02","product":"acme","version":"2.0.0","outcome":"succeeded"},
{"machine":"aaaaaaaa03","product":"acme","version":"2.0.0","outcome":"failed"},
{"machine":"aaaaaaaa03","product":"acme","version":"1.0.0","outcome":"succeeded","kind":"rollback"},
{"machine":"aaaaaaaa05","product":"acme","version":"2.0.0","outcome":"awaiting-approval","from":"1.0.0"},
{"type":"state","machine":"aaaaaaaa06","products":[{"product":"acme","installed":"1.0.0","channel":"stable","ready":"2.0.0","ready_reason":"scheduled","install_at":"2026-03-29T03:00:00Z"}]},
{"type":"state","machine":"aaaaaaaa07","products":[{"product":"acme","channel":"beta","ready":"2.0.0","ready_reason":"approval"}]}])";
};

UPDRAFT_CASE(TstFleetSummary, everyFilter)
