#include "Publisher.h"

#include "support/Operator.h"
#include "support/Operators.h"
#include "support/SealedScripts.h"
#include "updraft/base/Text.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/PolicyFile.h"
#include "updraft/publish/RingApproval.h"

using namespace updraft;
using namespace updraft::publish;

test::TestFleet Publisher::fleetOf(const test::Operator& p, const std::vector<std::string>& needsTwo)
{
    const test::Operator other = test::Operator::everything("Sam");
    auto f = test::Operators::fleet({ &p, &other }, needsTwo);

    for (const char* right : { Right::kPolicy, Right::kEnrol })
    {
        f.account(p.id()).may.emplace_back(right);
    }

    return f;
}

PolicyFile Publisher::policy(const std::string& version, int pct,
                             const std::vector<std::pair<std::string, std::string>>& pins) const
{
    PolicyEditor e = PolicyEditor::empty();
    REQUIRE(e.promote("acme-app", "stable", version, pct).empty());

    for (const auto& [key, v] : pins)
    {
        REQUIRE(e.pin("acme-app", key, v).empty());
    }

    const auto s = e.finish(keys.secretKey, nullptr);
    REQUIRE(s);
    return { s->json, s->signature };
}

RingApproval::Request Publisher::request(const std::string& reason) const
{
    RingApproval::Request r
    {
        keys.secretKey,
        reason,
        0,
        base::Time::now(),
        trust
    };

    r.seal = [this](fleet::Command c)
    {
        return fleet::BuiltCommand
        {
            test::SealedScripts::unread(c, keys.secretKey),
            {}
        };
    };

    return r;
}
