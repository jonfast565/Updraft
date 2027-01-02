// The keeper beside an old client: when it opens the client again, and when it leaves it alone.
#include "FakeMachine.h"
#include "support/Test.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Keeper.h"
#include "updraft/legacy/KeeperMark.h"

#include <filesystem>
#include <optional>

using namespace updraft;
using legacy::Keeper;
using Mark = legacy::Keeper::Mark;

class TstLegacyKeeper
{
public:
    // A client that ended without a word is opened at once, then after longer and longer pauses.
    void opensAtOnceThenLessOften()
    {
        Keeper keeper;
        std::int64_t now = 1000;

        runsFor(keeper, &now, 30);
        CHECK(opensAfter(keeper, Mark::Runs, &now, 3600) == 0);

        for (const std::int64_t pause : { 60, 300, 900, 900 })
        {
            now += Keeper::kOften;

            const auto after = opensAfter(keeper, Mark::Runs, &now, 3600);

            REQUIRE(after);
            CHECK(*after + Keeper::kOften == pause);
        }
    }

    // A client that ran for a while is opened at once again.
    void aLongRunSettlesIt()
    {
        Keeper keeper;
        std::int64_t now = 0;

        runsFor(keeper, &now, 30);
        CHECK(opensAfter(keeper, Mark::Runs, &now, 100) == 0);
        now += Keeper::kOften;
        runsFor(keeper, &now, 30); // too short: what was wrong may still be
        CHECK(opensAfter(keeper, Mark::Runs, &now, 100) == 60);
        now += Keeper::kOften;
        runsFor(keeper, &now, Keeper::kSettled);
        CHECK(opensAfter(keeper, Mark::Runs, &now, 100) == 0);
    }

    // Somebody who quit it is left alone, until it runs again.
    void quittingIsRespected()
    {
        Keeper keeper;
        std::int64_t now = 0;

        runsFor(keeper, &now, 30);
        REQUIRE(!opensAfter(keeper, Mark::None, &now, 24 * 3600));
        runsFor(keeper, &now, 30);
        CHECK(opensAfter(keeper, Mark::Runs, &now, 100) == 0);
    }

    // After the computer's start the system has its turn first.
    void theSystemStartsItFirst()
    {
        for (const Mark mark : { Mark::None, Mark::Runs })
        {
            Keeper keeper;
            std::int64_t now = 5;

            CHECK(opensAfter(keeper, mark, &now, 3600) == Keeper::kStarting);
        }
    }

    // A newer version gets the time to take its place.
    void aNewerVersionHasTime()
    {
        Keeper keeper;
        std::int64_t now = 0;

        runsFor(keeper, &now, 30);
        CHECK(opensAfter(keeper, Mark::Replacing, &now, 3600) == Keeper::kReplacing);
    }

    // A clock that starts again opens nothing early and stops nothing.
    void aClockThatStartsAgain()
    {
        Keeper keeper;
        std::int64_t now = 4'000'000;

        runsFor(keeper, &now, 30);
        CHECK(opensAfter(keeper, Mark::Runs, &now, 10) == 0);
        now = 0;
        CHECK(opensAfter(keeper, Mark::Runs, &now, 3600) == 60);
    }

    // The mark says how the client ended.
    void theMarkSaysHowItEnded()
    {
        const std::filesystem::path folder = std::filesystem::temp_directory_path() / "updraft-keeper-mark";

        std::filesystem::create_directories(folder);

        test::FakeMachine host;
        const legacy::KeeperMark mark(host, folder.string());

        mark.quit();
        CHECK(mark.read() == Mark::None);
        mark.runs();
        CHECK(mark.read() == Mark::Runs);
        CHECK(mark.whyItFell().empty());
        mark.replacing();
        CHECK(mark.read() == Mark::Replacing);
        mark.fell("St9bad_alloc");
        CHECK(mark.read() == Mark::Runs);
        CHECK(mark.whyItFell() == "St9bad_alloc");
        mark.runs(); // the next one knows, until somebody quits it
        REQUIRE(mark.read() == Mark::Runs);
        CHECK(mark.whyItFell() == "St9bad_alloc");
        mark.fell(std::string(5000, 'x')); // still short enough to be read
        CHECK(mark.whyItFell().size() > 100);
        mark.quit();
        CHECK(mark.read() == Mark::None);
        std::filesystem::remove_all(folder);
    }

private:
    // Looks as often as the keeper does, until it opens the client or `seconds` are over.
    static std::optional<std::int64_t> opensAfter(Keeper& keeper, Mark mark, std::int64_t* now, std::int64_t seconds)
    {
        const std::int64_t from = *now;
        for (; *now - from <= seconds; *now += Keeper::kOften)
        {
            if (keeper.opens(false, mark, *now))
            {
                return *now - from;
            }
        }

        return std::nullopt;
    }

    static void runsFor(Keeper& keeper, std::int64_t* now, std::int64_t seconds)
    {
        for (const std::int64_t end = *now + seconds; *now <= end; *now += Keeper::kOften)
        {
            REQUIRE(!keeper.opens(true, Mark::Runs, *now));
        }
    }
};

UPDRAFT_CASE(TstLegacyKeeper, opensAtOnceThenLessOften)
UPDRAFT_CASE(TstLegacyKeeper, aLongRunSettlesIt)
UPDRAFT_CASE(TstLegacyKeeper, quittingIsRespected)
UPDRAFT_CASE(TstLegacyKeeper, theSystemStartsItFirst)
UPDRAFT_CASE(TstLegacyKeeper, aNewerVersionHasTime)
UPDRAFT_CASE(TstLegacyKeeper, aClockThatStartsAgain)
UPDRAFT_CASE(TstLegacyKeeper, theMarkSaysHowItEnded)
