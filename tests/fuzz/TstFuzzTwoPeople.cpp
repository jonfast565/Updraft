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
        fleet::Command command = Operators::script(5, kMe);
        const std::string good = Operators::envelope(command, { &alex, &sam });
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
            const std::string text = mutate(rng, good);
            const auto verified = fleet::CommandVerifier::verify(text, keys, ctx);

            if (!verified.command)
            {
                ++refused;
                REQUIRE(!verified.error.empty());
                continue;
            }

            UPDRAFT_COMPARE(fleet::CommandCodec::encode(*verified.command), payload);
            UPDRAFT_COMPARE(verified.approvedBy.approvers.size(), std::size_t(2));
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
        fleet::Command command = Operators::script(5, kMe);
        command.needsTwo = true;
        command.account = alex.id();
        const std::string payload = fleet::CommandCodec::encode(command);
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
            fleet::CommandEnvelope envelope;
            envelope.payload = payload;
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

                envelope.signatures.push_back(
                    {
                        as->fingerprint(),
                        fleet::CommandSigner::signPayload(wrongBytes ? other : payload, by->pair.secretKey)->signature
                    });

                if (by == as && !wrongBytes && by != &kim && by != &stranger)
                {
                    good.insert(by);
                }
            }

            const auto verified = fleet::CommandVerifier::verify(envelope.dump(), keys, ctx);

            UPDRAFT_COMPARE(verified.command.has_value(),
                            good.size() >= 2 && good.contains(&alex)); // it is in Alex's name

            if (verified.command)
            {
                ++accepted;
                UPDRAFT_COMPARE(verified.approvedBy.approvers.size(), good.size());
            }
            else
            {
                REQUIRE(!verified.code.empty());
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
        test::TestFleet testFleet = Operators::fleet({ &alex, &sam, &kim }, { "run-script" });

        testFleet.service("server", { "policy", "software" });
        testFleet.automation("bot", { "command:run-script", "command:install" }, { kMe });
        testFleet.file.keptReleases = { std::string(64, 'a') };
        testFleet.file.revoked = { "gone" };

        const std::string seed = testFleet.json();
        int accepted = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            const std::string text = mutate(rng, seed);
            std::string why;
            const auto parsed = TrustFile::parse(text, &why);

            if (!parsed)
            {
                REQUIRE(!why.empty());
                continue;
            }

            ++accepted;
            UPDRAFT_COMPARE(parsed->problem(), std::string());

            std::set<std::string> ids;
            std::set<std::string> keys;
            for (const Account& a : parsed->accounts)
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

            for (const Account& a : parsed->accounts)
            {
                if (a.kind == Account::Kind::Automation)
                {
                    REQUIRE((!a.allMachines && !a.machines.empty() && Right::automationProblem(a.may).empty()));
                }
            }

            UPDRAFT_COMPARE(TrustFile::parse(parsed->dump(), nullptr)->dump(), parsed->dump());
        }

        REQUIRE((accepted > 0 && accepted < kTextIters));

        // and none of them counts without the root's signature
        Trust trust = testFleet.trust();
        std::string why;
        for (int i = 0; i < 300; ++i)
        {
            const std::string text = mutate(rng, seed);
            if (text != seed)
            {
                REQUIRE(trust.take(text, testFleet.sig(), &why) == Trust::Taken::Refused);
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
        fleet::Command command = Operators::script(5, kMe, "echo \u202e\u200bhi\r\n");
        const std::string good = Operators::envelope(command, { &alex });
        const std::string payload = fleet::CommandEnvelope::parse(good)->payload;
        int shown = 0;

        for (int i = 0; i < kTextIters; ++i)
        {
            // the payload itself is mangled too: what a dishonest first signer could sign
            const bool inside = i % 2 == 0;
            const std::string envelope =
                inside ? Operators::envelopeOf(mutate(rng, payload), { &alex }) : mutate(rng, good);
            const auto review = fleet::CommandReview::open(envelope, keys, base::Time::now(), nullptr);

            if (!review)
            {
                continue;
            }

            ++shown;

            for (const auto& list : { review->facts(), review->texts() })
            {
                for (const auto& f : list)
                {
                    UPDRAFT_COMPARE(fleet::ApproverLabel::revealed(f.value), f.value);
                }
            }

            const auto answer = review->approve(sam.pair.secretKey, base::Time::now());

            UPDRAFT_COMPARE(answer.body.empty(), !answer.error.empty());

            if (!answer.body.empty())
            {
                REQUIRE(fleet::CommandCodec::encode(review->command()) ==
                        fleet::CommandEnvelope::parse(envelope)->payload);
            }

            if (!inside && !answer.body.empty())
            {
                UPDRAFT_COMPARE(fleet::CommandEnvelope::parse(envelope)->payload, payload);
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
            const std::string text = mutate(rng, seed);
            const std::string seen = fleet::ApproverLabel::revealed(text);

            UPDRAFT_COMPARE(fleet::ApproverLabel::revealed(seen), seen);

            if (!fleet::ApproverLabel::valid(text))
            {
                continue;
            }

            UPDRAFT_COMPARE(seen, text); // a label that is allowed has nothing to reveal
            UPDRAFT_COMPARE(fleet::ApproverLabel::folded(fleet::ApproverLabel::folded(text)),
                            fleet::ApproverLabel::folded(text));
        }
    }
};

UPDRAFT_CASE(TstFuzzTwoPeople, aMangledEnvelopeIsTheSameCommandOrNone)
UPDRAFT_CASE(TstFuzzTwoPeople, onlyTwoDifferentAllowedKeysEverCount)
UPDRAFT_CASE(TstFuzzTwoPeople, aMangledTrustFileIsRefusedOrStillWorks)
UPDRAFT_CASE(TstFuzzTwoPeople, aMangledWaitingCommandIsNeverApproved)
UPDRAFT_CASE(TstFuzzTwoPeople, labelsNeverHideAnything)
