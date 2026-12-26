// When a machine may go back to an older version: the one rule of the agent and of the clients for old systems.
#include "Test.h"
#include "TestFleet.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/StepBack.h"

using namespace updraft;
using base::Json;
using base::Time;
using base::Version;
using test::TestFleet;

class TstStepBack {
    using Action = Resolution::Action;
    static constexpr std::chrono::hours kDay{24};

    struct Fleet : TestFleet {
        std::string pat = person("pat", {"policy"}), server = service("server", {"policy", "settings"}), tim = person("tim", {"release"});
        base::TimePoint now = std::chrono::floor<std::chrono::seconds>(Time::now());
        const std::string machine = std::string(32, 'a');

        CarriedStepBack word(const std::string &key, const std::string &from = "2.0.0", const std::string &to = "1.0.0", const std::string &product = "app", int days = 10) const
        {
            std::string why;
            const auto made = StepBack::sign({product, from, to, now, now + days * kDay}, key, &why);
            REQUIRE_MESSAGE(made, why);
            return *made;
        }
        // What a policy of the server that asks for 1.0.0 comes to on a machine that had `had`.
        Resolution ask(const std::vector<CarriedStepBack> &words, const std::string &had = "2.0.0", const std::string &signer = "server", base::TimePoint at = {}) const
        {
            Policy p;
            p.stepBacks = words;
            Resolution r;
            r.action = Action::Downgrade;
            r.target = Version::parse("1.0.0");
            const Trust t = trust();
            return GoingBack(t, p, signer, machine, at == base::TimePoint{} ? now : at).check(r, "app", Version::parse(had));
        }
    };

public:
    void onlyAPersonsWordCounts()
    {
        Fleet f;
        const Resolution no = f.ask({});
        REQUIRE((no.action == Action::Blocked && no.needsPerson));
        REQUIRE(base::Text::contains(no.reason, "from 2.0.0 to 1.0.0"));
        REQUIRE(f.ask({f.word(f.pat)}).action == Action::Downgrade);
        REQUIRE(f.ask({}, "2.0.0", "pat").action == Action::Downgrade);       // the policy itself is a person's
        for (const std::string &who : {std::string("nobody"), std::string()}) REQUIRE(f.ask({}, "2.0.0", who).needsPerson);
        REQUIRE(f.ask({f.word(f.server)}).needsPerson);
        REQUIRE(f.ask({f.word(f.tim)}).needsPerson);                          // a person without the right
        REQUIRE(f.ask({f.word(base::Crypto::generateKeyPair().secretKey)}).needsPerson);
        CarriedStepBack turned = f.word(f.pat, "1.5.0");
        turned.document = base::Text::replaceAll(turned.document, "1.5.0", "2.0.0");
        REQUIRE(f.ask({turned}).needsPerson);
        const Trust t = f.trust();
        const auto w = f.word(f.pat), s = f.word(f.server);
        REQUIRE(t.vouched(DocumentKind::StepBack, Right::kPolicy, w.document, w.signatures, f.now).empty());
        REQUIRE(!t.vouched(DocumentKind::StepBack, Right::kPolicy, s.document, s.signatures, f.now).empty());
    }

    void itCountsForWhatItNames()
    {
        Fleet f;
        REQUIRE(f.ask({f.word(f.pat, "2.0.0", "1.0.0", "other")}).needsPerson);
        REQUIRE(f.ask({f.word(f.pat, "2.0.0", "0.9.0")}).needsPerson);        // to that one exactly
        REQUIRE(f.ask({f.word(f.pat)}, "2.1.0").needsPerson);                 // newer than it says
        REQUIRE(f.ask({f.word(f.pat)}, "1.5.0").action == Action::Downgrade);
        REQUIRE(f.ask({f.word(f.pat, "2.1.0"), f.word(f.server), f.word(f.pat, "1.1.0")}).action == Action::Downgrade);
        const auto short_ = f.word(f.pat, "2.0.0", "1.0.0", "app", 1);
        REQUIRE(f.ask({short_}, "2.0.0", "server", f.now + std::chrono::hours(23)).action == Action::Downgrade);
        REQUIRE(f.ask({short_}, "2.0.0", "server", f.now + kDay).needsPerson);
        f.account("pat").allMachines = false;
        f.account("pat").machines = {std::string(32, 'b')};
        REQUIRE(f.ask({f.word(f.pat)}).needsPerson);                          // not a machine of theirs
    }

    void whatIsNotGoingBackIsLeftAlone()
    {
        Fleet f;
        REQUIRE(f.ask({}, "1.0.0").action == Action::Downgrade);              // the same version: as the policy decided
        REQUIRE(f.ask({}, "0.9.0").action == Action::Downgrade);
        const Trust t = f.trust();
        const Policy p;
        const GoingBack g(t, p, "server", f.machine, f.now);
        Resolution r;
        r.action = Action::Install;
        r.target = Version::parse("1.0.0");
        REQUIRE(g.check(r, "app", std::nullopt).action == Action::Install);   // it never had one
        REQUIRE(g.check(r, "app", Version::parse("2.0.0")).needsPerson);      // removed and installed again
        const auto unknown = [](const std::string &, const std::string &) { return std::optional<bool>(); };
        REQUIRE(!g.allowed("app", "2.0.0", "1.0.0", unknown));
    }

    void damagedOnesAreRefused()
    {
        Fleet f;
        const std::string good = f.word(f.pat).document;
        REQUIRE(StepBack::parse(good, nullptr)->dump() == good);
        const auto refused = [&](const char *key, Json value) {
            Json o = *Json::parse(good);
            o.set(key, std::move(value));
            std::string why;
            const bool no = !StepBack::parse(o.dump(), &why);
            REQUIRE_MESSAGE((no && !why.empty()), key);
            Policy p;
            const Json list = Json(Json::Array{Json().set("document", o.dump()).set("signatures", f.word(f.pat).signatures)});
            REQUIRE_MESSAGE(!Policy::fromJson(Json().set("serial", 1).set("products", Json(Json::Object{})).set("step_backs", list).dump(), &why), key);
        };
        refused("format", 2);
        refused("product", "");
        refused("from", "1.0.0");
        refused("to", "latest");
        refused("to", "--root=/");
        refused("until", Time::toIso(f.now));
        refused("until", Time::toIso(f.now + 91 * kDay));
        refused("until", "soon");
        refused("more", true);
        for (const char *text : {"", "[]", "null", "{}"}) REQUIRE(!StepBack::parse(text, nullptr));
        std::string why;
        REQUIRE(!StepBack::sign({"app", "2.0.0", "2.0.0", f.now, f.now + kDay}, f.pat, &why));
        REQUIRE(!StepBack::sign({"app", "2.0.0", "1.0.0", f.now, f.now + kDay}, "short", &why));
        const auto w = f.word(f.pat);
        const auto many = [&](std::size_t n) {
            Json all = Json::Array();
            for (std::size_t i = 0; i < n; ++i) all.push(Json().set("document", w.document).set("signatures", w.signatures));
            return Policy::fromJson(Json().set("serial", 1).set("products", Json(Json::Object{})).set("step_backs", std::move(all)).dump());
        };
        REQUIRE((many(Policy::kMaxStepBacks) && !many(Policy::kMaxStepBacks + 1)));
    }
};

UPDRAFT_CASE(TstStepBack, onlyAPersonsWordCounts)
UPDRAFT_CASE(TstStepBack, itCountsForWhatItNames)
UPDRAFT_CASE(TstStepBack, whatIsNotGoingBackIsLeftAlone)
UPDRAFT_CASE(TstStepBack, damagedOnesAreRefused)
