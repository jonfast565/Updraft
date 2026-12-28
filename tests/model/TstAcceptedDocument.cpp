// Which signed documents a machine lets in: the one rule for policies and catalogues, on the agent and on old systems.
#include "support/Test.h"
#include "support/TestFleet.h"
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
            const Trust trust = f.trust();

            const auto save = [this](std::string* why)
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
            };

            return serials.admit({ "Policy " + std::to_string(serial), serial, std::string(64, hash[0]), by }, trust,
                                 "aaaaaaaa", save);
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
        World world;

        CHECK_EQ(world.admit(5, "a"), "");
        CHECK_EQ(world.admit(5, "a"), "");
        CHECK_EQ(world.saves, 1); // nothing new to keep
        CHECK(contains(world.admit(4, "b"), "Policy 4 is older"));
        CHECK(contains(world.admit(5, "b"), "changed without a new number"));
        CHECK(contains(world.admit(5, "b", "ben"), "changed without a new number"));
        CHECK_EQ(world.serials.lastSerial(), 5);
        CHECK_EQ(world.admit(6, "c", "ben"), "");
        CHECK_EQ(world.saved, world.serials.toJson());
    }

    void whatIsNotKeptIsNotUsed()
    {
        World world;

        CHECK_EQ(world.admit(5, "a"), "");
        world.full = true;
        CHECK(contains(world.admit(6, "b"), "the disk is full"));
        CHECK_EQ(world.serials.lastSerial(), 5);
        CHECK(contains(world.admit(6, "b"), "the disk is full")); // the second time as the first
        world.full = false;
        CHECK_EQ(world.admit(6, "b"), "");
        CHECK_EQ(world.serials.lastSerial(), 6);
    }

    // Signed again by somebody else, it holds back older ones also when the first signer is gone.
    void theNewApproverOfTheSameOneCounts()
    {
        World world;

        CHECK_EQ(world.admit(5, "a"), "");
        CHECK_EQ(world.admit(5, "a", "ben"), "");
        CHECK_EQ(world.saves, 2);

        const auto hasId = [](const Account& a)
        {
            return a.id == "ann";
        };

        std::erase_if(world.f.file.accounts, hasId);
        ++world.f.file.serial;
        CHECK(world.serials.lastCounts(world.f.trust(), "aaaaaaaa"));
        CHECK(contains(world.admit(4, "b", "ben"), "is older"));
    }

    void anOldOrEndedPolicyInstallsNothing()
    {
        Policy policy;
        policy.serial = 7;
        const auto now = *base::Time::parseIso("2026-12-24T12:00:00Z");

        CHECK_EQ(policy.refusal(7, now), "");
        CHECK(contains(policy.refusal(8, now), "Policy 7 is older than the 8"));
        policy.expires = now;
        CHECK(contains(policy.refusal(0, now), "expired"));
        CHECK_EQ(policy.refusal(0, now - std::chrono::seconds(1)), "");
    }
};

UPDRAFT_CASE(TstAcceptedDocument, onlyNewerOnes)
UPDRAFT_CASE(TstAcceptedDocument, whatIsNotKeptIsNotUsed)
UPDRAFT_CASE(TstAcceptedDocument, theNewApproverOfTheSameOneCounts)
UPDRAFT_CASE(TstAcceptedDocument, anOldOrEndedPolicyInstallsNothing)
