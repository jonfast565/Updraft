// +--------------------------------------------------------------------------------------------------+
// | File:        People.h                                                                            |
// | Description: Operators with different rights, one of them a stranger, and the trust that         |
// |              verifies the commands they approve.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/Operator.h"
#include "support/Operators.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandVerifier.h"

using namespace updraft;
using namespace updraft::fleet;

struct People
{
    static inline const std::string kMe = "00112233aabbccdd";

    test::Operator alex
    {
        "Alex from IT",
        { "run-script", "install", "job" }
    };
    test::Operator sam
    {
        "Sam",
        { "run-script", "install" }
    };
    test::Operator kim
    {
        "Kim",
        { "check-now" }
    };
    test::Operator lee
    {
        "",
        { "run-script" }
    };
    test::Operator stranger
    {
        "Stranger",
        { "run-script" }
    };
    Trust trust = test::Operators::trust({ &alex, &sam, &kim, &lee }, { "run-script" });
    CommandContext ctx
    {
        kMe,
        {
            "lab"
        },
        base::Time::now(),
        {},
        {}
    };

    VerifiedCommand verify(const std::string& envelope) const { return CommandVerifier::verify(envelope, trust, ctx); }

    std::string code(const std::string& envelope) const
    {
        const auto verified = verify(envelope);

        return verified.command ? "accepted" : verified.code.empty() ? verified.error : verified.code;
    }
};
