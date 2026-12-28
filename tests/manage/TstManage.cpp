// Services, processes and logs over a real relay: long lists, what may be done, a log that writes faster than it is
// read.
#include "FakeMachine.h"
#include "Rig.h"
#include "support/Test.h"
#include "updraft/base/Error.h"
#include "updraft/base/Text.h"

using namespace managetest;
using base::Text;

class TstManage
{
public:
    void whatIsLongComesWhole()
    {
        Rig rig;

        rig.world.services.clear();

        for (int i = 0; i < 1500; ++i)
        {
            rig.world.services.push_back(
            {
                "unit-" + std::to_string(i) + ".service", std::string(300, 't') + "\n\x1b[2J\xff",
                ServiceState::Running, AtStart::Off, 1, ""
            });
        }

        REQUIRE_MESSAGE(rig.open(), rig.said());
        REQUIRE((rig.welcome->control && rig.welcome->system == "linux" && rig.welcome->seconds == 1800));
        rig.v->list(What::Services);
        rig.v->list(What::Processes);
        rig.v->list(What::Sources);

        const auto done = [&]
        {
            return !rig.sources.empty();
        };

        REQUIRE_MESSAGE(rig.waitFor(done),
                        rig.said()); // answered in turn
        UPDRAFT_COMPARE(rig.services->size(), std::size_t(1500));
        UPDRAFT_COMPARE(rig.services->back().name, std::string("unit-1499.service"));

        const std::string& title = rig.services->front().title;

        REQUIRE((title.find('\x1b') == std::string::npos && title.find('\n') == std::string::npos &&
                 Text::sanitizeUtf8(title) == title));
        REQUIRE((rig.processes->items.size() == 2 && rig.processes->ms > 0 && rig.processes->cores >= 1));
        UPDRAFT_COMPARE(rig.processes->items[1].command, std::string("worker --password secretword"));
        UPDRAFT_COMPARE(rig.sourcesReason, std::string("permission")); // what there is, and that it is not all
    }

    void onlyWhatIsAllowedIsDone()
    {
        Rig rig;

        REQUIRE_MESSAGE(rig.open(), rig.said());
        UPDRAFT_COMPARE(rig.answer(rig.v->act(ServiceOp::Stop, "ssh.service")), std::string());
        UPDRAFT_COMPARE(rig.answer(rig.v->act(ServiceOp::Stop, "updraftd.service")), std::string("own-service"));
        UPDRAFT_COMPARE(rig.answer(rig.v->act(ServiceOp::Start, "none.service")), std::string("no-service"));
        UPDRAFT_COMPARE(rig.answer(rig.v->endProcess(42, 999, false)),
                        std::string("gone")); // its number, but another process
        UPDRAFT_COMPARE(rig.answer(rig.v->endProcess(1, 7, true)), std::string("system-process"));
        UPDRAFT_COMPARE(rig.answer(rig.v->endProcess(42, 1000, true)), std::string());
        UPDRAFT_COMPARE(rig.world.told, (std::vector<std::string>{ "Stop ssh.service", "kill 42/1000" }));

        const std::string record = Text::join(rig.acted, "\n");

        REQUIRE_MESSAGE(Text::contains(record, "Kill process 42 (worker)"), record);
        REQUIRE(
            (Text::contains(record, "Stop updraftd.service: own-service") && !Text::contains(record, "secretword")));
        rig.v->end();

        const auto done = [&]
        {
            return rig.summary.has_value();
        };

        REQUIRE(rig.waitFor(done));
        REQUIRE((rig.summary->reason == "ended-by-viewer" && rig.summary->acts == 6 && rig.summary->started));
    }

    void lookingIsNotDoing()
    {
        Rig rig;
        rig.host.control = false;

        REQUIRE_MESSAGE(rig.open(), rig.said());
        REQUIRE(!rig.welcome->control);
        UPDRAFT_COMPARE(rig.answer(rig.v->act(ServiceOp::Stop, "ssh.service")), std::string("view-only"));
        UPDRAFT_COMPARE(rig.answer(rig.v->endProcess(42, 1000, false)), std::string("view-only"));
        REQUIRE((rig.world.told.empty() && rig.acted.size() == 2)); // that it was tried is in the record
        rig.v->list(What::Services);

        const auto done = [&]
        {
            return rig.services.has_value();
        };

        REQUIRE(rig.waitFor(done));
    }

    void aLogIsFilteredAndFollowed()
    {
        Rig rig;

        rig.world.past =
        {
            {
                1,
                LogLevel::Error,
                "sshd",
                "Failed password"
            },
            {
                2,
                LogLevel::Info,
                "cron",
                "job"
            },
            {
                3,
                LogLevel::Debug,
                "sshd",
                "failed quietly"
            }
        };

        rig.world.live =
        {
            {
                4,
                LogLevel::Warning,
                "SSHD",
                "it FAILED again"
            },
            {
                5,
                LogLevel::Error,
                "cron",
                "failed"
            }
        };

        REQUIRE_MESSAGE(rig.open(), rig.said());

        const auto first = rig.v->readLog({ 60, LogLevel::Info, "sshd", "failed", 200, true });

        UPDRAFT_COMPARE(rig.answer(first), std::string());

        const auto done = [&]
        {
            return rig.lines.size() == 2;
        };

        REQUIRE(rig.waitFor(done));
        REQUIRE((rig.lines[0].ms == 1 && rig.lines[1].ms == 4));

        const auto second = rig.v->readLog({ 60, LogLevel::Debug, {}, {}, 200, false }); // in place of the first

        UPDRAFT_COMPARE(rig.answer(second), std::string());

        const auto hasFiveLines = [&]
        {
            return rig.lines.size() == 5;
        };

        REQUIRE(rig.waitFor(hasFiveLines));
        REQUIRE(rig.world.stopped);
    }

    // Told how far it is, not too often; ended by hand it still shows what it found, and following goes on.
    void aSearchTellsHowFarItIsAndEndsWhenToldTo()
    {
        Rig rig;
        rig.world.slowSearch = true;

        rig.world.past =
        {
            {
                1,
                LogLevel::Error,
                "sshd",
                "found"
            }
        };

        rig.world.live =
        {
            {
                2,
                LogLevel::Error,
                "sshd",
                "later"
            }
        };

        REQUIRE_MESSAGE(rig.open(), rig.said());

        const auto id = rig.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });

        const auto done = [&]
        {
            return rig.searched.size() >= 2;
        };

        REQUIRE(rig.waitFor(done));
        rig.v->finishLog(id + 1); // of no search that runs
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        {
            const std::lock_guard guard(rig.lock);

            REQUIRE((rig.done.empty() && rig.lines.empty() && rig.searched.size() < 10));
            REQUIRE((rig.searched[0].id == id && rig.searched[0].share >= 249 && rig.searched[0].share <= 260 &&
                     rig.searched[1].ms < rig.searched[0].ms));
        }

        rig.v->finishLog(id);
        UPDRAFT_COMPARE(rig.answer(id), std::string(Machine::kEarly));

        const auto hasTwoLines = [&]
        {
            return rig.lines.size() == 2;
        };

        REQUIRE(rig.waitFor(hasTwoLines));
        REQUIRE(!rig.world.stopped);
        rig.v->end();
    }

    // The machine does not stop for a slow console, its memory does not grow, and the console says how much is missing.
    void whatIsTooFastIsLeftOutAndCounted()
    {
        Rig rig;
        rig.world.flood = true;
        rig.consume = false;

        REQUIRE_MESSAGE(rig.open(), rig.said());
        rig.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });

        const auto done = [&]
        {
            return rig.lines.size() > 200;
        };

        REQUIRE_MESSAGE(rig.waitFor(done), rig.said());

        for (int i = 0; i < 1000 && rig.world.flooded < 20000; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        REQUIRE(rig.world.flooded >= 20000);

        std::size_t held = 0;

        {
            const std::lock_guard guard(rig.lock);

            held = rig.lines.size();
        }

        REQUIRE_MESSAGE(held * 1000 < Messages::kWindow + 2 * Messages::kPart, held);
        rig.v->list(What::Services); // the rest still answers

        const auto hasServices = [&]
        {
            return rig.services.has_value();
        };

        REQUIRE_MESSAGE(rig.waitFor(hasServices), rig.said());
        rig.consume = true;
        rig.v->consumed(Messages::kWindow * 2);

        const auto hasLeftOut = [&]
        {
            return rig.left > 1000;
        };

        REQUIRE_MESSAGE(rig.waitFor(hasLeftOut), rig.said());
        rig.v->stopLog();
        rig.v->end();

        const auto hasSummary = [&]
        {
            return rig.summary.has_value();
        };

        REQUIRE(rig.waitFor(hasSummary));
        UPDRAFT_COMPARE(rig.summary->reason, std::string("ended-by-viewer"));
    }

    void aSlowSystemDoesNotEndIt()
    {
        Rig rig;
        rig.host.limits.quietEnd = rig.viewer.quietEnd = std::chrono::milliseconds(2500);
        rig.world.slowMs = 5000;

        REQUIRE_MESSAGE(rig.open(), rig.said());
        rig.v->list(What::Services);

        const auto done = [&]
        {
            return rig.services.has_value();
        };

        REQUIRE_MESSAGE(rig.waitFor(done, 20000), rig.said());
    }

    void endingDoesNotWaitForTheSystem()
    {
        Rig rig;
        rig.world.slowMs = 60000;

        REQUIRE_MESSAGE(rig.open(), rig.said());
        rig.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });
        rig.v->list(What::Services);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        const auto began = std::chrono::steady_clock::now();

        rig.h.reset();
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(5));
    }

    // Each use has a proof of its own: a machine's answer for one opens none of the others.
    void aProofIsForOneUse()
    {
        using Use = fleet::SessionProof::Use;

        for (const Use use : { Use::Desktop, Use::Terminal })
        {
            Rig rig;
            rig.approvedFor = use;

            rig.startHost();
            rig.startViewer();

            const auto done = [&]
            {
                return !rig.viewerEnded.empty();
            };

            REQUIRE_MESSAGE(rig.waitFor(done), rig.said());
            REQUIRE(!rig.welcome);
        }
    }
};

UPDRAFT_CASE(TstManage, whatIsLongComesWhole)
UPDRAFT_CASE(TstManage, onlyWhatIsAllowedIsDone)
UPDRAFT_CASE(TstManage, lookingIsNotDoing)
UPDRAFT_CASE(TstManage, aLogIsFilteredAndFollowed)
UPDRAFT_CASE(TstManage, aSearchTellsHowFarItIsAndEndsWhenToldTo)
UPDRAFT_CASE(TstManage, whatIsTooFastIsLeftOutAndCounted)
UPDRAFT_CASE(TstManage, aSlowSystemDoesNotEndIt)
UPDRAFT_CASE(TstManage, endingDoesNotWaitForTheSystem)
UPDRAFT_CASE(TstManage, aProofIsForOneUse)
