// Deterministic mutation fuzzing of what stands between a stranger and a machine: the envelope of a command two people
// sign, the trust file, and what the second person is shown.
#include "FuzzSupport.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/Test.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/CommandReview.h"
#include "updraft/fleet/Rights.h"

#include <set>
#include <string>
#include <vector>

using namespace updraft;
using test::Operator;
using test::Operators;

namespace
{

const std::string kMe = "00112233aabbccdd";

}

class TstFuzzTwoPeople
{
public:
    // Whatever is done to the text of an envelope, it comes out as the exact command both people signed, or not at all.
    void aMangledEnvelopeIsTheSameCommandOrNone()
    {
        test::Random rng(0xC051);
        const Operator alex("Alex", { "run-script" });
        const Operator sam("Sam", { "run-script" });
        const auto keys = Operators::trust({ &alex, &sam }, { "run-script" });
        fleet::Command c = Operators::script(5, kMe);
        const std::string good = Operators::envelope(c, { &alex, &sam });
        const std::string payload = fleet::CommandEnvelope::parse(good)->payload;

        const fleet::CommandContext ctx
        {
            kMe,
            {},
            base::Time::now(),
            {},
            {}
        };

        REQUIRE(fleet::CommandVerifier::verify(good, keys, ctx).command);
        int refused = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, good);
            const auto v = fleet::CommandVerifier::verify(m, keys, ctx);

            if (!v.command)
            {
                ++refused;
                REQUIRE(!v.error.empty());
                continue;
            }

            UPDRAFT_COMPARE(fleet::CommandCodec::encode(*v.command), payload);
            UPDRAFT_COMPARE(v.approvedBy.approvers.size(), std::size_t(2));
        }

        REQUIRE(refused > 0);
    }

    // Signatures picked at random from every kind there is: accepted exactly when two different allowed keys are among
    // them.
    void onlyTwoDifferentAllowedKeysEverCount()
    {
        test::Random rng(0x2B0B);
        const Operator alex("Alex", { "run-script" });
        const Operator sam("Sam", { "run-script" });
        const Operator lee("", { "run-script" });
        const Operator kim("Kim", { "install" });
        const Operator stranger("", { "run-script" });
        const std::vector<const Operator*> people{ &alex, &sam, &lee, &kim, &stranger };
        const auto keys = Operators::trust({ &alex, &sam, &lee, &kim });
        fleet::Command c = Operators::script(5, kMe);
        c.needsTwo = true;
        c.account = alex.id();
        const std::string payload = fleet::CommandCodec::encode(c);
        const std::string other = payload + " ";

        const fleet::CommandContext ctx
        {
            kMe,
            {},
            base::Time::now(),
            {},
            {}
        };

        int accepted = 0;

        for (int i = 0; i < 4000; ++i)
        {
            fleet::CommandEnvelope e;
            e.payload = payload;
            std::set<const Operator*> good;

            std::set<std::string> named;
            for (int n = 1 + int(rng.bounded(4u)); n > 0; --n)
            {
                const Operator* by = people[rng.bounded(5u)];
                const Operator* as = rng.bounded(4u) == 0 ? people[rng.bounded(5u)] : by;
                const bool wrongBytes = rng.bounded(5u) == 0;

                if (!named.insert(as->fingerprint()).second)
                {
                    continue; // an envelope names each key once
                }

                e.signatures.push_back(
                    {
                        as->fingerprint(),
                        fleet::CommandSigner::signPayload(wrongBytes ? other : payload, by->pair.secretKey)->signature
                    });

                if (by == as && !wrongBytes && by != &kim && by != &stranger)
                {
                    good.insert(by);
                }
            }

            const auto v = fleet::CommandVerifier::verify(e.dump(), keys, ctx);
            UPDRAFT_COMPARE(v.command.has_value(), good.size() >= 2 && good.contains(&alex)); // it is in Alex's name

            if (v.command)
            {
                ++accepted;
                UPDRAFT_COMPARE(v.approvedBy.approvers.size(), good.size());
            }
            else
            {
                REQUIRE(!v.code.empty());
            }
        }

        REQUIRE(accepted > 100);
    }

    // A mangled trust file is refused with a reason, or it still says only what a trust file may say.
    void aMangledTrustFileIsRefusedOrStillWorks()
    {
        test::Random rng(0x4E15);
        const Operator alex("Alex from IT", { "run-script", "install" });
        const Operator sam("Sam", { "run-script" });
        const Operator kim("", { "check-now" });
        test::TestFleet f = Operators::fleet({ &alex, &sam, &kim }, { "run-script" });
        f.service("server", { "policy", "software" });
        f.automation("bot", { "command:run-script", "command:install" }, { kMe });
        f.file.keptReleases = { std::string(64, 'a') };
        f.file.revoked = { "gone" };
        const std::string seed = f.json();
        int accepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, seed);
            std::string why;
            const auto t = TrustFile::parse(m, &why);

            if (!t)
            {
                REQUIRE(!why.empty());
                continue;
            }

            ++accepted;
            UPDRAFT_COMPARE(t->problem(), std::string());

            std::set<std::string> ids;
            std::set<std::string> keys;
            for (const Account& a : t->accounts)
            {
                REQUIRE((ids.insert(a.id).second && Account::validId(a.id) &&
                         (a.label.empty() || ApproverLabel::valid(a.label)) && a.certificates.size() <= 2));

                for (const AccountCertificate& c : a.certificates)
                {
                    REQUIRE(keys.insert(c.key).second);
                }

                if (a.kind != Account::Kind::Service)
                {
                    continue;
                }

                for (const fleet::CommandAction x :
                     { fleet::CommandAction::RunScript, fleet::CommandAction::Terminal, fleet::CommandAction::Desktop })
                {
                    REQUIRE(!fleet::Rights::may(a, x));
                }
            }

            for (const Account& a : t->accounts)
            {
                if (a.kind == Account::Kind::Automation)
                {
                    REQUIRE((!a.allMachines && !a.machines.empty() && Right::automationProblem(a.may).empty()));
                }
            }

            UPDRAFT_COMPARE(TrustFile::parse(t->dump(), nullptr)->dump(), t->dump());
        }

        REQUIRE((accepted > 0 && accepted < kTextIters));

        // and none of them counts without the root's signature
        Trust trust = f.trust();
        std::string why;
        for (int i = 0; i < 300; ++i)
        {
            const std::string m = mutate(rng, seed);
            if (m != seed)
            {
                REQUIRE(trust.take(m, f.sig(), &why) == Trust::Taken::Refused);
            }
        }
    }

    // What the second person sees is what the first signed, or it cannot be approved; nothing shown can mislead.
    void aMangledWaitingCommandIsNeverApproved()
    {
        test::Random rng(0x5EE1);
        const Operator alex("Alex", { "run-script" });
        const Operator sam("Sam", { "run-script" });
        const auto keys = Operators::trust({ &alex, &sam }, { "run-script" });
        fleet::Command c = Operators::script(5, kMe, "echo \u202e\u200bhi\r\n");
        const std::string good = Operators::envelope(c, { &alex });
        const std::string payload = fleet::CommandEnvelope::parse(good)->payload;
        int shown = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            // the payload itself is mangled too: what a dishonest first signer could sign
            const bool inside = i % 2 == 0;
            const std::string m = inside ? Operators::envelopeOf(mutate(rng, payload), { &alex }) : mutate(rng, good);
            const auto r = fleet::CommandReview::open(m, keys, base::Time::now(), nullptr);

            if (!r)
            {
                continue;
            }

            ++shown;

            for (const auto& list : { r->facts(), r->texts() })
            {
                for (const auto& f : list)
                {
                    UPDRAFT_COMPARE(fleet::ApproverLabel::revealed(f.value), f.value);
                }
            }

            const auto a = r->approve(sam.pair.secretKey, base::Time::now());
            UPDRAFT_COMPARE(a.body.empty(), !a.error.empty());

            if (!a.body.empty())
            {
                REQUIRE(fleet::CommandCodec::encode(r->command()) == fleet::CommandEnvelope::parse(m)->payload);
            }

            if (!inside && !a.body.empty())
            {
                UPDRAFT_COMPARE(fleet::CommandEnvelope::parse(m)->payload, payload);
            }
        }

        REQUIRE(shown > 0);
    }

    void labelsNeverHideAnything()
    {
        test::Random rng(0x1ABE);
        const std::string seed = "Alex \u00eb\u5c71 from\u00a0IT\u202e\u200b";
        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string m = mutate(rng, seed);
            const std::string seen = fleet::ApproverLabel::revealed(m);
            UPDRAFT_COMPARE(fleet::ApproverLabel::revealed(seen), seen);

            if (!fleet::ApproverLabel::valid(m))
            {
                continue;
            }

            UPDRAFT_COMPARE(seen, m); // a label that is allowed has nothing to reveal
            UPDRAFT_COMPARE(fleet::ApproverLabel::folded(fleet::ApproverLabel::folded(m)),
                            fleet::ApproverLabel::folded(m));
        }
    }
};

UPDRAFT_CASE(TstFuzzTwoPeople, aMangledEnvelopeIsTheSameCommandOrNone)
UPDRAFT_CASE(TstFuzzTwoPeople, onlyTwoDifferentAllowedKeysEverCount)
UPDRAFT_CASE(TstFuzzTwoPeople, aMangledTrustFileIsRefusedOrStillWorks)
UPDRAFT_CASE(TstFuzzTwoPeople, aMangledWaitingCommandIsNeverApproved)
UPDRAFT_CASE(TstFuzzTwoPeople, labelsNeverHideAnything)
