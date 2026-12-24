// One signing key after another: who may add and retire, what a machine learns from a keys.json, and what it never forgets.
#include "KeyLine.h"
#include "Test.h"
#include "updraft/base/Text.h"
#include "updraft/model/TrustedKeys.h"

using namespace updraft;
using base::Crypto;
using base::Json;
using base::Text;
using publish::KeySteps;
using test::KeyLine;
using Adopted = TrustedKeys::Adopted;

namespace {
Adopted adopt(TrustedKeys &t, const std::string &file) { std::string why; return t.adopt(file, &why); }
std::string refusal(TrustedKeys &t, const std::string &file)
{
    std::string why;
    REQUIRE(t.adopt(file, &why) == Adopted::Refused);
    return why;
}
}

class TstKeyChain {
public:
    void twoRotations()
    {
        KeyLine k(3);
        const std::string doc = "policy", old = "manifest of old", unlisted = "another manifest";
        TrustedKeys online(k.text(0), {}, {}), offline(k.text(0), {}, {});
        REQUIRE((online.toJson().empty() && online.verify(doc, k.sign(doc, 0)).empty() && !online.verify(doc, k.sign(doc, 1)).empty()));

        k.add(0, 1);
        REQUIRE((adopt(online, k.file()) == Adopted::Changed && adopt(online, k.file()) == Adopted::Same));
        REQUIRE((online.verify(doc, k.sign(doc, 0)).empty() && online.verify(doc, k.sign(doc, 1)).empty() && !online.movedOn()));
        const std::string first = k.file();
        k.retire(1, 0, {Crypto::sha256Hex(old)});
        REQUIRE(adopt(online, k.file()) == Adopted::Changed);
        REQUIRE((!online.verify(doc, k.sign(doc, 0)).empty() && online.verify(doc, k.sign(doc, 1)).empty() && online.movedOn()));
        REQUIRE(online.verifyManifest(old, k.sign(old, 0)).empty());
        REQUIRE((!online.verifyManifest(unlisted, k.sign(unlisted, 0)).empty() && !online.verify(old, k.sign(old, 0)).empty()));   // as a release only
        REQUIRE(adopt(online, first) == Adopted::Same);                         // an old file brings nothing back
        REQUIRE(!online.verify(doc, k.sign(doc, 0)).empty());

        k.add(1, 2);
        k.retire(2, 1);
        for (TrustedKeys *t : {&online, &offline}) {                             // one of them slept through both
            REQUIRE(adopt(*t, k.file()) == Adopted::Changed);
            REQUIRE((t->publisher() == std::vector<std::string>{k.pub(2)} && t->sequence() == 4));
            REQUIRE(t->verifyManifest(old, k.sign(old, 0)).empty());
            UPDRAFT_COMPARE(t->idKey(), k.text(0));                              // the machine keeps its id
        }
    }

    void whoMayDoWhat()
    {
        KeyLine k(4);
        const auto refused = [](const base::Result<KeyChain> &r) { return !r.ok(); };
        REQUIRE(refused(KeySteps::add(k.chain, k.secret(1), k.secret(2))));       // a stranger
        REQUIRE(refused(KeySteps::retire(k.chain, k.secret(0), k.pub(0), {})));   // the last one
        KeyChain::Step half{k.chain.payload(KeyChain::Action::Add, k.pub(1)), {}};
        half.signatures.push_back({k.pub(0), Crypto::sign(half.payload, k.secret(0))});
        REQUIRE(Text::contains(KeyChain(k.chain).append(half), "did not sign its own step"));   // whoever adds has to have the secret
        k.add(0, 1);
        REQUIRE(refused(KeySteps::add(k.chain, k.secret(0), k.secret(2))));       // no third
        REQUIRE(refused(KeySteps::retire(k.chain, k.secret(0), k.pub(0), {})));   // not itself
        const KeyChain both = k.chain;
        k.retire(0, 1);                                                          // the new secret was lost: back to one
        REQUIRE((k.chain.valid() == std::vector<std::string>{k.pub(0)}));
        REQUIRE(refused(KeySteps::add(k.chain, k.secret(0), k.secret(1))));       // it can't come back
        k.add(0, 2);
        REQUIRE((k.chain.continues(both) && !both.continues(k.chain)));
    }

    void anotherStoryIsRefused()
    {
        KeyLine k(4);
        const KeyChain start = k.chain;
        k.add(0, 1);
        TrustedKeys t(k.text(0), {}, {});
        REQUIRE(adopt(t, k.file()) == Adopted::Changed);
        const std::string kept = t.toJson();
        KeyLine rival = k;
        rival.chain = start;
        rival.add(0, 2);
        REQUIRE(Text::contains(refusal(t, rival.file()), "contradicts"));
        rival.retire(2, 0);
        REQUIRE(Text::contains(refusal(t, rival.file()), "contradicts"));
        UPDRAFT_COMPARE(t.toJson(), kept);
        // steps of one chain in another, in another order, or left out
        k.retire(1, 0);
        Json o = *Json::parse(k.file());
        Json::Array steps = o["chains"].array()[0]["steps"].array();
        const auto with = [&](Json::Array list, const std::string &root) {
            Json chains = Json::Array{};
            chains.push(Json().set("root", root).set("steps", Json(std::move(list))));
            return Json().set("format", 1).set("chains", std::move(chains)).dump();
        };
        REQUIRE(KeyFile::parse(with(steps, k.text(0)), nullptr));
        REQUIRE(!KeyFile::parse(with({steps[1], steps[0]}, k.text(0)), nullptr));
        REQUIRE(!KeyFile::parse(with({steps[1]}, k.text(0)), nullptr));
        REQUIRE(!KeyFile::parse(with(steps, k.text(3)), nullptr));
        // a policy signed by a trusted key is no step
        KeyChain c = start;
        const std::string policy = R"({"serial":1})";
        REQUIRE(!c.append({policy, {{k.pub(0), Crypto::sign(policy, k.secret(0))}}}).empty());
    }

    void aMachineThatKnowsOnlyTheNewKey()
    {
        KeyLine k(3);
        k.add(0, 1);
        const std::string doc = "policy";
        TrustedKeys t(k.text(1), {}, {});
        REQUIRE(adopt(t, k.file()) == Adopted::Changed);
        REQUIRE(t.verify(doc, k.sign(doc, 0)).empty());
        UPDRAFT_COMPARE(t.idKey(), k.text(1));
        // nobody can put a stranger's key into a chain of their own and be followed by the machines that trust it
        KeyLine thief(1);
        KeyChain::Step s{thief.chain.payload(KeyChain::Action::Add, k.pub(1)), {}};
        s.signatures = {{thief.pub(0), Crypto::sign(s.payload, thief.secret(0))}, {k.pub(1), Crypto::sign(s.payload, thief.secret(0))}};
        REQUIRE(!KeyChain(thief.chain).append(s).empty());
        TrustedKeys other(KeyLine(1).text(0), {}, {});
        REQUIRE(adopt(other, k.file()) == Adopted::Same);                         // somebody else's chain
    }

    void whatIsKept()
    {
        KeyLine k(3), op(2);
        k.add(0, 1);
        op.add(0, 1);
        op.retire(1, 0);
        KeyFile both;
        REQUIRE((both.put(k.chain).empty() && both.put(op.chain).empty()));
        TrustedKeys t(k.text(0), {op.pub(0)}, {});
        REQUIRE(adopt(t, both.dump()) == Adopted::Changed);
        REQUIRE((t.keysFor(op.pub(0)) == std::vector<std::string>{op.pub(1)}));     // an operator's key moves on by itself
        REQUIRE((t.publisher() == std::vector<std::string>{k.pub(0), k.pub(1)}));

        const std::string saved = t.toJson();
        const TrustedKeys again(k.text(0), {op.pub(0)}, saved);
        REQUIRE((again.problem().empty() && again.toJson() == saved && again.publisher() == t.publisher()));
        const TrustedKeys reinstalled(k.text(1), {}, saved);                       // with the new key in its config
        UPDRAFT_COMPARE(reinstalled.idKey(), k.text(0));
        REQUIRE(!reinstalled.chainOf(op.pub(0)));
        const TrustedKeys sold(k.text(2), {}, saved);                              // another publisher altogether
        REQUIRE((sold.idKey() == k.text(2) && sold.publisher() == std::vector<std::string>{k.pub(2)}));

        for (const std::string &damaged : {std::string("{"), std::string("{}"), saved.substr(0, saved.size() / 2)}) {
            TrustedKeys d(k.text(0), {}, damaged);
            const std::string doc = "policy";
            REQUIRE((!d.problem().empty() && !d.verify(doc, k.sign(doc, 0)).empty() && d.publisher().empty() && d.keysFor(op.pub(0)).empty()));
            refusal(d, both.dump());
        }
    }

    // An operator's key was stolen and used to start another story: the publisher's own step still arrives.
    void oneChainDoesNotHoldUpAnother()
    {
        KeyLine k(2), op(3);
        KeyLine thief = op;
        thief.add(0, 2);
        TrustedKeys t(k.text(0), {op.pub(0)}, {});
        REQUIRE(adopt(t, thief.file()) == Adopted::Changed);
        k.add(0, 1);
        op.add(0, 1);
        for (const bool operatorFirst : {true, false}) {
            KeyFile both;
            REQUIRE((both.put(operatorFirst ? op.chain : k.chain).empty() && both.put(operatorFirst ? k.chain : op.chain).empty()));
            TrustedKeys m = t;
            std::string why;
            REQUIRE((m.adopt(both.dump(), &why) == Adopted::Changed && Text::contains(why, "contradicts")));
            REQUIRE((m.publisher() == std::vector<std::string>{k.pub(0), k.pub(1)}));
            REQUIRE((m.keysFor(op.pub(0)) == std::vector<std::string>{op.pub(0), op.pub(2)}));
            REQUIRE((m.adopt(both.dump(), &why) == Adopted::Refused && !why.empty()));   // nothing new any more, and still wrong
        }
    }

    void whereItLies()
    {
        UPDRAFT_COMPARE(KeyFile::beside("channels.json"), std::string("keys.json"));
        UPDRAFT_COMPARE(KeyFile::beside("a/b/channels.json"), std::string("a/b/keys.json"));
    }
};

UPDRAFT_CASE(TstKeyChain, twoRotations)
UPDRAFT_CASE(TstKeyChain, whoMayDoWhat)
UPDRAFT_CASE(TstKeyChain, anotherStoryIsRefused)
UPDRAFT_CASE(TstKeyChain, aMachineThatKnowsOnlyTheNewKey)
UPDRAFT_CASE(TstKeyChain, whatIsKept)
UPDRAFT_CASE(TstKeyChain, oneChainDoesNotHoldUpAnother)
UPDRAFT_CASE(TstKeyChain, whereItLies)
