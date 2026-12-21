// Deterministic mutation fuzzing of what stands between a stranger and a machine: the envelope of a command two people
// sign, the owner's key list, and what the second person is shown.
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/CommandReview.h"

#include "Operators.h"
#include "Test.h"

using namespace updraft;

#include "FuzzSupport.h"

#include <set>
#include <string>
#include <vector>

using base::Json;
using test::Operator;
using test::Operators;

namespace {
const std::string kMe = "00112233aabbccdd";
}

class TstFuzzCosign {
public:
    // Whatever is done to the text of an envelope, it comes out as the exact command both people signed, or not at all.
    void aMangledEnvelopeIsTheSameCommandOrNone()
    {
        test::Random rng(0xC051);
        const Operator alex("Alex", {"run-script"}), sam("Sam", {"run-script"});
        const auto keys = Operators::keys({&alex, &sam}, {"run-script"});
        fleet::Command c = Operators::script(5, kMe);
        const std::string good = Operators::envelope(c, {&alex, &sam}), payload = fleet::CommandEnvelope::parse(good)->payload;
        const fleet::CommandContext ctx{kMe, {}, base::Time::now(), 0, 0};
        REQUIRE(fleet::CommandVerifier::verify(good, keys, ctx).command);
        int refused = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, good);
            const auto v = fleet::CommandVerifier::verify(m, keys, ctx);
            REQUIRE(!fleet::CommandVerifier::verify(m, alex.publicBase64(), ctx).command);   // a machine with one key: never
            if (!v.command) { ++refused; REQUIRE(!v.error.empty()); continue; }
            UPDRAFT_COMPARE(fleet::CommandCodec::encode(*v.command), payload);
            UPDRAFT_COMPARE(v.signedBy.signers.size(), std::size_t(2));
        }
        REQUIRE(refused > 0);
    }

    // Signatures picked at random from every kind there is: accepted exactly when two different allowed keys are among them.
    void onlyTwoDifferentAllowedKeysEverCount()
    {
        test::Random rng(0x2B0B);
        const Operator alex("Alex", {"run-script"}), sam("Sam", {"run-script"}), lee("", {"run-script"}), kim("Kim", {"install"}), stranger("", {"run-script"});
        const std::vector<const Operator *> people{&alex, &sam, &lee, &kim, &stranger};
        const auto keys = Operators::keys({&alex, &sam, &lee, &kim});
        fleet::Command c = Operators::script(5, kMe);
        c.cosign = true;
        const std::string payload = fleet::CommandCodec::encode(c), other = fleet::CommandCodec::encode(Operators::script(6, kMe));
        const fleet::CommandContext ctx{kMe, {}, base::Time::now(), 0, 0};
        int accepted = 0;
        for (int i = 0; i < 4000; ++i) {
            fleet::CommandEnvelope e;
            e.cosigned = true;
            e.payload = payload;
            std::set<const Operator *> good;
            for (int n = 1 + int(rng.bounded(4u)); n > 0; --n) {
                const Operator *by = people[rng.bounded(5u)], *as = rng.bounded(4u) == 0 ? people[rng.bounded(5u)] : by;
                const bool wrongBytes = rng.bounded(5u) == 0;
                e.signatures.push_back({as->fingerprint(), fleet::CommandSigner::signPayload(wrongBytes ? other : payload, by->pair.secretKey)->signature});
                if (by == as && !wrongBytes && by != &kim && by != &stranger) good.insert(by);
            }
            const auto v = fleet::CommandVerifier::verify(e.dump(), keys, ctx);
            UPDRAFT_COMPARE(v.command.has_value(), good.size() >= 2);
            if (v.command) { ++accepted; UPDRAFT_COMPARE(v.signedBy.signers.size(), good.size()); }
            else REQUIRE(!v.code.empty());
        }
        REQUIRE(accepted > 100);
    }

    // A mangled config is refused with a reason, or its list still can do what it says; it never quietly loses the list.
    void aMangledKeyListIsRefusedOrStillWorks()
    {
        test::Random rng(0x4E15);
        const Operator alex("Alex from IT", {"run-script", "install"}), sam("Sam", {"run-script"}), kim("", {"check-now"});
        const std::string seed = Operators::config({&alex, &sam, &kim}, {"run-script"})
                                     .set("policy_repo", "acme/policy").set("public_key", "KEY").set("machine_id", "m").set("platform", "linux-x64").dump();
        REQUIRE(agent::AgentConfig::fromJson(seed));
        int accepted = 0;
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, seed);
            std::string why;
            const auto c = agent::AgentConfig::fromJson(m, &why);
            if (!c) { REQUIRE(!why.empty()); continue; }
            ++accepted;
            const Json j = *Json::parse(m);
            UPDRAFT_COMPARE(c->commandKeys.empty(), !j.contains("command_keys"));
            std::set<std::string> raw;
            for (const auto &k : c->commandKeys.keys()) {
                REQUIRE((k.label.empty() || fleet::SignerLabel::valid(k.label)));
                REQUIRE((raw.insert(k.publicKey).second && !k.actions.empty()));
            }
            for (const auto a : c->commandKeys.cosigned()) {
                int able = 0;
                for (const auto &k : c->commandKeys.keys()) able += k.allows(a) ? 1 : 0;
                REQUIRE(able >= 2);
            }
        }
        REQUIRE((accepted > 0 && accepted < kTextIters));
    }

    // What the second person sees is what the first signed, or it cannot be approved; nothing shown can mislead.
    void aMangledWaitingCommandIsNeverApproved()
    {
        test::Random rng(0x5EE1);
        const Operator alex("Alex", {"run-script"}), sam("Sam", {"run-script"});
        const auto keys = Operators::keys({&alex, &sam}, {"run-script"});
        fleet::Command c = Operators::script(5, kMe, "echo \u202e\u200bhi\r\n");
        const std::string good = Operators::envelope(c, {&alex}), payload = fleet::CommandEnvelope::parse(good)->payload;
        int shown = 0;
        for (int i = 0; i < kTextIters; ++i) {
            // the payload itself is mangled too: what a dishonest first signer could sign
            const bool inside = i % 2 == 0;
            const std::string m = inside ? Operators::envelopeOf(mutate(rng, payload), {&alex}) : mutate(rng, good);
            const auto r = fleet::CommandReview::open(m, keys, nullptr);
            if (!r) continue;
            ++shown;
            for (const auto &list : {r->facts(), r->texts()})
                for (const auto &f : list) UPDRAFT_COMPARE(fleet::SignerLabel::revealed(f.value), f.value);
            const auto a = r->approve(sam.pair.secretKey, base::Time::now());
            UPDRAFT_COMPARE(a.body.empty(), !a.error.empty());
            if (!a.body.empty()) REQUIRE(fleet::CommandCodec::encode(r->command()) == fleet::CommandEnvelope::parse(m)->payload);
            if (!inside && !a.body.empty()) UPDRAFT_COMPARE(fleet::CommandEnvelope::parse(m)->payload, payload);
        }
        REQUIRE(shown > 0);
    }

    void labelsNeverHideAnything()
    {
        test::Random rng(0x1ABE);
        const std::string seed = "Alex \u00eb\u5c71 from\u00a0IT\u202e\u200b";
        for (int i = 0; i < kTextIters; ++i) {
            const std::string m = mutate(rng, seed), seen = fleet::SignerLabel::revealed(m);
            UPDRAFT_COMPARE(fleet::SignerLabel::revealed(seen), seen);
            if (!fleet::SignerLabel::valid(m)) continue;
            UPDRAFT_COMPARE(seen, m);   // a label that is allowed has nothing to reveal
            UPDRAFT_COMPARE(fleet::SignerLabel::folded(fleet::SignerLabel::folded(m)), fleet::SignerLabel::folded(m));
        }
    }
};

UPDRAFT_CASE(TstFuzzCosign, aMangledEnvelopeIsTheSameCommandOrNone)
UPDRAFT_CASE(TstFuzzCosign, onlyTwoDifferentAllowedKeysEverCount)
UPDRAFT_CASE(TstFuzzCosign, aMangledKeyListIsRefusedOrStillWorks)
UPDRAFT_CASE(TstFuzzCosign, aMangledWaitingCommandIsNeverApproved)
UPDRAFT_CASE(TstFuzzCosign, labelsNeverHideAnything)
