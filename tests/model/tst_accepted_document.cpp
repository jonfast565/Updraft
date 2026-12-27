// Which signed documents a machine lets in: the one rule for policies and catalogues, on the agent and on old systems.
#include "Test.h"
#include "TestFleet.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Policy.h"

using namespace updraft;
using test::TestFleet;

class TstAcceptedDocument
{
    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    struct World
    {
        World()
        {
            f.person("ann", { "policy" });
            f.person("ben", { "policy" });
        }

        std::string admit(std::int64_t serial, const std::string& hash, const std::string& by = "ann")
        {
            const Trust t = f.trust();
            return serials.admit({ "Policy " + std::to_string(serial), serial, std::string(64, hash[0]), by }, t,
                                 "aaaaaaaa",
                                 [this](std::string* why)
                                 {
                                     if (full)
                                     {
                                         *why = "the disk is full";
                                     }
                                     else
                                     {
                                         saved = serials.toJson(), ++saves;
                                     }

                                     return !full;
                                 });
        }

        TestFleet f;
        AcceptedSerials serials{ Right::kPolicy };
        std::string saved;
        int saves = 0;
        bool full = false;
    };

public:
    void onlyNewerOnes()
    {
        World w;
        CHECK_EQ(w.admit(5, "a"), "");
        CHECK_EQ(w.admit(5, "a"), "");
        CHECK_EQ(w.saves, 1); // nothing new to keep
        CHECK(contains(w.admit(4, "b"), "Policy 4 is older"));
        CHECK(contains(w.admit(5, "b"), "changed without a new number"));
        CHECK(contains(w.admit(5, "b", "ben"), "changed without a new number"));
        CHECK_EQ(w.serials.lastSerial(), 5);
        CHECK_EQ(w.admit(6, "c", "ben"), "");
        CHECK_EQ(w.saved, w.serials.toJson());
    }

    void whatIsNotKeptIsNotUsed()
    {
        World w;
        CHECK_EQ(w.admit(5, "a"), "");
        w.full = true;
        CHECK(contains(w.admit(6, "b"), "the disk is full"));
        CHECK_EQ(w.serials.lastSerial(), 5);
        CHECK(contains(w.admit(6, "b"), "the disk is full")); // the second time as the first
        w.full = false;
        CHECK_EQ(w.admit(6, "b"), "");
        CHECK_EQ(w.serials.lastSerial(), 6);
    }

    // Signed again by somebody else, it holds back older ones also when the first signer is gone.
    void theNewApproverOfTheSameOneCounts()
    {
        World w;
        CHECK_EQ(w.admit(5, "a"), "");
        CHECK_EQ(w.admit(5, "a", "ben"), "");
        CHECK_EQ(w.saves, 2);
        std::erase_if(w.f.file.accounts,
                      [](const Account& a)
                      {
                          return a.id == "ann";
                      });
        ++w.f.file.serial;
        CHECK(w.serials.lastCounts(w.f.trust(), "aaaaaaaa"));
        CHECK(contains(w.admit(4, "b", "ben"), "is older"));
    }

    void anOldOrEndedPolicyInstallsNothing()
    {
        Policy p;
        p.serial = 7;
        const auto now = *base::Time::parseIso("2026-12-24T12:00:00Z");
        CHECK_EQ(p.refusal(7, now), "");
        CHECK(contains(p.refusal(8, now), "Policy 7 is older than the 8"));
        p.expires = now;
        CHECK(contains(p.refusal(0, now), "expired"));
        CHECK_EQ(p.refusal(0, now - std::chrono::seconds(1)), "");
    }
};

UPDRAFT_CASE(TstAcceptedDocument, onlyNewerOnes)
UPDRAFT_CASE(TstAcceptedDocument, whatIsNotKeptIsNotUsed)
UPDRAFT_CASE(TstAcceptedDocument, theNewApproverOfTheSameOneCounts)
UPDRAFT_CASE(TstAcceptedDocument, anOldOrEndedPolicyInstallsNothing)
