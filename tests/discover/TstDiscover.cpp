// What is asked and answered when somebody looks for the fleet server, and what of it counts.
#include "ServerWorld.h"
#include "support/Test.h"
#include "support/TestFleet.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/certs/Certificate.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/model/KeyFingerprint.h"

using namespace updraft;
using namespace updraft::discover;
using base::Crypto;
using base::Json;

namespace
{

std::string changed(const std::string& text, const char* member, const Json& value)
{
    return Json::parse(text).value_or(Json()).set(member, value).dump();
}

}

class TstDiscover
{
public:
    void aQuestionTellsAStrangerNothing()
    {
        ServerWorld world;
        const std::string home = world.fleet.trust().home();
        const auto asked = Question::parse(Question::fleet(world.random, home).text());

        REQUIRE(asked);
        CHECK(asked->text().size() == Question::kBytes);
        CHECK(asked->meansFleet(home));
        CHECK(!asked->meansFleet(Crypto::randomBytes(32)));
        CHECK(!asked->meansFleet(""));
        CHECK(!asked->meansCode(home));
        CHECK(asked->text().find(KeyFingerprint::of(home)) == std::string::npos);
        CHECK(asked->text().find(Crypto::toBase64(home)) == std::string::npos);
    }

    void anotherFormIsNoQuestion()
    {
        const std::string text = Question::any(Crypto::randomBytes(Question::kRandom)).text();

        REQUIRE(Question::parse(text));
        CHECK(!Question::parse(text.substr(1)));
        CHECK(!Question::parse(text + " "));
        CHECK(!Question::parse(std::string(Question::kBytes, 'x')));
        CHECK(!Question::parse(Json::parse(text)->set("format", 2).dump()));
        CHECK(!Question::parse(Json::parse(text)->set("for", "fle").dump()));
        CHECK(!Question::parse(Json::parse(text)->set("for", "co").set("pad", "").dump()));
    }

    void onlyTheFleetsServersCount()
    {
        ServerWorld world;
        const Trust trust = world.fleet.trust();
        const Question question = Question::fleet(world.random, trust.home());
        const auto now = base::Time::now();

        const auto good = Answer::parse(Answer::make(question, world.about(), world.server));

        REQUIRE(good);
        CHECK(good->isTo(question));
        CHECK(good->problem(trust, "0123456789abcdef", now).empty());
        CHECK(good->place() == world.about().place);

        const auto persons = Answer::parse(Answer::make(question, world.about(), world.person));

        REQUIRE(persons);
        CHECK(!persons->problem(trust, "0123456789abcdef", now).empty());

        const auto stranger = Answer::parse(Answer::make(question, world.about(), Crypto::generateKeyPair().secretKey));

        REQUIRE(stranger);
        CHECK(!stranger->problem(trust, "0123456789abcdef", now).empty());
        CHECK(!good->problem(Trust(), "0123456789abcdef", now).empty());
        CHECK(!good->problem(test::TestFleet().trust(), "0123456789abcdef", now).empty());
    }

    void changedOrRepeatedIsNoticed()
    {
        ServerWorld world;
        const Question question = Question::fleet(world.random, world.fleet.trust().home());
        const std::string text = Answer::make(question, world.about(), world.server);
        const std::string other = Answer::make(question, world.about("https://203.0.113.1:8444"), world.server);

        REQUIRE(Answer::parse(text));
        CHECK(!Answer::parse(changed(text, "statement", (*Json::parse(other))["statement"])));
        CHECK(!Answer::parse(changed(text, "key", Crypto::toBase64(Crypto::randomBytes(32)))));
        CHECK(!Answer::parse(changed(text, "signature", (*Json::parse(other))["signature"])));
        CHECK(!Answer::parse(text)->isTo(Question::any(Crypto::randomBytes(Question::kRandom))));
    }

    void anAddressIsAServerAndNothingElse()
    {
        const auto reads = [](const char* url, const char* old, const std::string& tls)
        {
            return Place::read(Json().set("url", url).set("old", old).set("tls", tls)).has_value();
        };

        CHECK(reads("https://192.0.2.10:8444", "", ServerWorld::kTls));
        CHECK(reads("https://fleet.example.com", "http://192.0.2.10:81", ""));
        CHECK(reads("", "http://192.0.2.10:81", ""));
        CHECK(!reads("", "", ""));
        CHECK(!reads("http://192.0.2.10:8444", "", ServerWorld::kTls)); // a key for nothing
        CHECK(!reads("https://192.0.2.10:8444/x", "", ServerWorld::kTls));
        CHECK(!reads("https://a@192.0.2.10:8444", "", ServerWorld::kTls));
        CHECK(!reads("file:///etc/passwd", "", ""));
        CHECK(!reads("", "https://192.0.2.10:81", ""));
        CHECK(!reads("https://192.0.2.10:8444", "", "AA"));
    }

    void anAnswerIsNeverLongerThanItsQuestion()
    {
        ServerWorld world;
        Answer::About about = world.about("https://" + std::string(63, 'a') + ".example.com:65535");
        const Question question = Question::fleet(world.random, world.fleet.trust().home());

        about.name = std::string(Answer::kMaxName, 'n');
        about.place.old = "http://" + std::string(63, 'a') + ".example.com:65535";

        const std::string text = Answer::make(question, about, world.server, std::string(64, 'b'));

        REQUIRE(!text.empty());
        CHECK(text.size() <= Question::kBytes);
        CHECK(Answer::parse(text));
    }

    void whoAnswersToACodeKnowsIt()
    {
        ServerWorld world;
        const auto code = EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), world.person);
        const Question question = Question::code(world.random, code->hash());

        CHECK(question.meansCode(code->hash()));
        CHECK(!question.meansCode(std::string(64, '0')));
        CHECK(Answer::parse(Answer::make(question, world.about(), world.server, code->hash()))->knows(code->hash()));
        CHECK(!Answer::parse(Answer::make(question, world.about(), world.server))->knows(code->hash()));
        CHECK(!Answer::parse(Answer::make(question, world.about(), world.server, "x"))->knows(code->hash()));
    }

    void whatWasFoundIsCheckedAgain()
    {
        ServerWorld world;
        const Trust trust = world.fleet.trust();
        const std::string answer =
            Answer::make(Question::fleet(world.random, trust.home()), world.about(), world.server);
        const FoundPlace found = FoundPlace::parse(FoundPlace("https://old.example.com", answer).dump());
        const auto now = base::Time::now();

        CHECK(found.place("https://old.example.com", trust, "0123456789abcdef", now) == world.about().place);
        CHECK(!found.place("https://new.example.com", trust, "0123456789abcdef", now));
        CHECK(!found.place("https://old.example.com", test::TestFleet().trust(), "0123456789abcdef", now));
        CHECK(!found.place("https://old.example.com", trust, "0123456789abcdef",
                           now + std::chrono::hours(24 * 4000))); // its certificate ended
        CHECK(FoundPlace::parse("nonsense").empty());
        CHECK(FoundPlace().dump().empty());
    }

    void theCodeSaysWhichRoot()
    {
        ServerWorld world;
        const auto code = EnrollCode::from(Crypto::randomBytes(EnrollCode::kHalf), world.person);
        const std::string root = world.fleet.root.front().der();
        FleetPapers papers;

        papers.roots = { test::TestFleet().root.front().der(), root };
        papers.check = EnrollCode::rootCheck(code->secret(), root);
        papers.trust = "{}";
        papers.signature = "{}";

        const auto read = FleetPapers::read(papers.toJson());

        REQUIRE(read);
        CHECK(read->rootFor(*code) == root);

        papers.roots.pop_back();
        CHECK(papers.rootFor(*code).empty()); // a root of the server's own

        papers.roots = { root };
        papers.check.clear();
        CHECK(papers.rootFor(*code).empty());
        CHECK(!FleetPapers::read(Json()));
        CHECK(!FleetPapers::read(papers.toJson().set("roots", Json::Array{})));
    }
};

UPDRAFT_CASE(TstDiscover, aQuestionTellsAStrangerNothing)
UPDRAFT_CASE(TstDiscover, anotherFormIsNoQuestion)
UPDRAFT_CASE(TstDiscover, onlyTheFleetsServersCount)
UPDRAFT_CASE(TstDiscover, changedOrRepeatedIsNoticed)
UPDRAFT_CASE(TstDiscover, anAddressIsAServerAndNothingElse)
UPDRAFT_CASE(TstDiscover, anAnswerIsNeverLongerThanItsQuestion)
UPDRAFT_CASE(TstDiscover, whoAnswersToACodeKnowsIt)
UPDRAFT_CASE(TstDiscover, whatWasFoundIsCheckedAgain)
UPDRAFT_CASE(TstDiscover, theCodeSaysWhichRoot)
