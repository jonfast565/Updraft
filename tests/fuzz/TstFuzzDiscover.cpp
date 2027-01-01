// Mutated questions, answers and papers of the search for a server: refused, or read and still as they were signed.
#include "FuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/model/KeyFingerprint.h"

using namespace updraft;
using namespace updraft::discover;
using base::Crypto;
using base::Json;

class TstFuzzDiscover
{
public:
    void questions()
    {
        ::updraft::test::Random rng(0xF17D);
        const std::string root = Crypto::randomBytes(32);
        const std::string seed = Question::fleet(Crypto::randomBytes(Question::kRandom), root).text();
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto question = Question::parse(mutate(rng, seed));

            REQUIRE((!question || question->text().size() == Question::kBytes));
            REQUIRE((!question || question->random().size() == Question::kRandom));
        }
    }

    void answers()
    {
        ::updraft::test::Random rng(0xA115);
        const Question question = Question::any(Crypto::randomBytes(Question::kRandom));

        const Place place
        {
            "https://192.0.2.1:8444",
            std::string(64, 'c'),
            "http://192.0.2.1:8446"
        };

        const std::string seed =
            Answer::make(question, { KeyFingerprint::of(Crypto::randomBytes(32)), "Fleet", place }, m_server.secretKey);

        REQUIRE(Answer::parse(seed));

        for (int i = 0; i < kTextIters; ++i)
        {
            const auto answer = Answer::parse(mutate(rng, seed));

            REQUIRE((!answer || (answer->place() == place && answer->key() == m_server.publicKey)));
        }
    }

    void papersAndWhatIsKept()
    {
        ::updraft::test::Random rng(0xBEE5);
        FleetPapers papers;
        papers.roots = { "root" };
        papers.trust = "{}";
        papers.signature = "{}";

        const std::string seed = papers.toJson().dump();
        const std::string kept = FoundPlace("https://a.example.com", "{}").dump();
        for (int i = 0; i < kTextIters; ++i)
        {
            const auto json = Json::parse(mutate(rng, seed));
            const auto read = json ? FleetPapers::read(*json) : std::nullopt;

            REQUIRE((!read || (!read->roots.empty() && read->roots.size() <= FleetPapers::kMaxRoots)));
            REQUIRE(
                !FoundPlace::parse(mutate(rng, kept)).place("https://a.example.com", Trust(), "", base::Time::now()));
        }
    }

private:
    const Crypto::KeyPair m_server = Crypto::generateKeyPair();
};

UPDRAFT_CASE(TstFuzzDiscover, questions)
UPDRAFT_CASE(TstFuzzDiscover, answers)
UPDRAFT_CASE(TstFuzzDiscover, papersAndWhatIsKept)
