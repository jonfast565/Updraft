// Services, processes and logs over a real relay: long lists, what may be done, a log that writes faster than it is read.
#include "ManageRig.h"

#include "updraft/base/Text.h"

using namespace managetest;
using base::Text;

class TstManage
{
public:
    void whatIsLongComesWhole()
    {
        Rig r;
        r.world.services.clear();

        for (int i = 0; i < 1500; ++i)
        {
            r.world.services.push_back(
            {
                "unit-" + std::to_string(i) + ".service", std::string(300, 't') + "\n\x1b[2J\xff",
                ServiceState::Running, AtStart::Off, 1, ""
            });
        }

        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE((r.welcome->control && r.welcome->system == "linux" && r.welcome->seconds == 1800));
        r.v->list(What::Services);
        r.v->list(What::Processes);
        r.v->list(What::Sources);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return !r.sources.empty();
                            }),
                        r.said()); // answered in turn
        UPDRAFT_COMPARE(r.services->size(), std::size_t(1500));
        UPDRAFT_COMPARE(r.services->back().name, std::string("unit-1499.service"));
        const std::string& title = r.services->front().title;
        REQUIRE((title.find('\x1b') == std::string::npos && title.find('\n') == std::string::npos &&
                 Text::sanitizeUtf8(title) == title));
        REQUIRE((r.processes->items.size() == 2 && r.processes->ms > 0 && r.processes->cores >= 1));
        UPDRAFT_COMPARE(r.processes->items[1].command, std::string("worker --password secretword"));
        UPDRAFT_COMPARE(r.sourcesReason, std::string("permission")); // what there is, and that it is not all
    }

    void onlyWhatIsAllowedIsDone()
    {
        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Stop, "ssh.service")), std::string());
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Stop, "updraftd.service")), std::string("own-service"));
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Start, "none.service")), std::string("no-service"));
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(42, 999, false)),
                        std::string("gone")); // its number, but another process
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(1, 7, true)), std::string("system-process"));
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(42, 1000, true)), std::string());
        UPDRAFT_COMPARE(r.world.told, (std::vector<std::string>{ "Stop ssh.service", "kill 42/1000" }));
        const std::string record = Text::join(r.acted, "\n");
        REQUIRE_MESSAGE(Text::contains(record, "Kill process 42 (worker)"), record);
        REQUIRE(
            (Text::contains(record, "Stop updraftd.service: own-service") && !Text::contains(record, "secretword")));
        r.v->end();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.summary.has_value();
            }));
        REQUIRE((r.summary->reason == "ended-by-viewer" && r.summary->acts == 6 && r.summary->started));
    }

    void lookingIsNotDoing()
    {
        Rig r;
        r.host.control = false;
        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE(!r.welcome->control);
        UPDRAFT_COMPARE(r.answer(r.v->act(ServiceOp::Stop, "ssh.service")), std::string("view-only"));
        UPDRAFT_COMPARE(r.answer(r.v->endProcess(42, 1000, false)), std::string("view-only"));
        REQUIRE((r.world.told.empty() && r.acted.size() == 2)); // that it was tried is in the record
        r.v->list(What::Services);
        REQUIRE(r.waitFor(
            [&]
            {
                return r.services.has_value();
            }));
    }

    void aLogIsFilteredAndFollowed()
    {
        Rig r;

        r.world.past =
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

        r.world.live =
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

        REQUIRE_MESSAGE(r.open(), r.said());
        const auto first = r.v->readLog({ 60, LogLevel::Info, "sshd", "failed", 200, true });
        UPDRAFT_COMPARE(r.answer(first), std::string());
        REQUIRE(r.waitFor(
            [&]
            {
                return r.lines.size() == 2;
            }));
        REQUIRE((r.lines[0].ms == 1 && r.lines[1].ms == 4));
        const auto second = r.v->readLog({ 60, LogLevel::Debug, {}, {}, 200, false }); // in place of the first
        UPDRAFT_COMPARE(r.answer(second), std::string());
        REQUIRE(r.waitFor(
            [&]
            {
                return r.lines.size() == 5;
            }));
        REQUIRE(r.world.stopped);
    }

    // Told how far it is, not too often; ended by hand it still shows what it found, and following goes on.
    void aSearchTellsHowFarItIsAndEndsWhenToldTo()
    {
        Rig r;
        r.world.slowSearch = true;

        r.world.past =
        {
            {
                1,
                LogLevel::Error,
                "sshd",
                "found"
            }
        };

        r.world.live =
        {
            {
                2,
                LogLevel::Error,
                "sshd",
                "later"
            }
        };

        REQUIRE_MESSAGE(r.open(), r.said());
        const auto id = r.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });
        REQUIRE(r.waitFor(
            [&]
            {
                return r.searched.size() >= 2;
            }));
        r.v->finishLog(id + 1); // of no search that runs
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        {
            const std::lock_guard l(r.lock);
            REQUIRE((r.done.empty() && r.lines.empty() && r.searched.size() < 10));
            REQUIRE((r.searched[0].id == id && r.searched[0].share >= 249 && r.searched[0].share <= 260 &&
                     r.searched[1].ms < r.searched[0].ms));
        }

        r.v->finishLog(id);
        UPDRAFT_COMPARE(r.answer(id), std::string(Machine::kEarly));
        REQUIRE(r.waitFor(
            [&]
            {
                return r.lines.size() == 2;
            }));
        REQUIRE(!r.world.stopped);
        r.v->end();
    }

    // The machine does not stop for a slow console, its memory does not grow, and the console says how much is missing.
    void whatIsTooFastIsLeftOutAndCounted()
    {
        Rig r;
        r.world.flood = true;
        r.consume = false;
        REQUIRE_MESSAGE(r.open(), r.said());
        r.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.lines.size() > 200;
                            }),
                        r.said());

        for (int i = 0; i < 1000 && r.world.flooded < 20000; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        REQUIRE(r.world.flooded >= 20000);
        std::size_t held = 0;

        {
            const std::lock_guard l(r.lock);
            held = r.lines.size();
        }

        REQUIRE_MESSAGE(held * 1000 < Messages::kWindow + 2 * Messages::kPart, held);
        r.v->list(What::Services); // the rest still answers
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.services.has_value();
                            }),
                        r.said());
        r.consume = true;
        r.v->consumed(Messages::kWindow * 2);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.left > 1000;
                            }),
                        r.said());
        r.v->stopLog();
        r.v->end();
        REQUIRE(r.waitFor(
            [&]
            {
                return r.summary.has_value();
            }));
        UPDRAFT_COMPARE(r.summary->reason, std::string("ended-by-viewer"));
    }

    void aSlowSystemDoesNotEndIt()
    {
        Rig r;
        r.host.limits.quietEnd = r.viewer.quietEnd = std::chrono::milliseconds(2500);
        r.world.slowMs = 5000;
        REQUIRE_MESSAGE(r.open(), r.said());
        r.v->list(What::Services);
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.services.has_value();
                            },
                            20000),
                        r.said());
    }

    void endingDoesNotWaitForTheSystem()
    {
        Rig r;
        r.world.slowMs = 60000;
        REQUIRE_MESSAGE(r.open(), r.said());
        r.v->readLog({ 60, LogLevel::Info, {}, {}, 200, true });
        r.v->list(What::Services);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto began = std::chrono::steady_clock::now();
        r.h.reset();
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(5));
    }

    // Each use has a proof of its own: a machine's answer for one opens none of the others.
    void aProofIsForOneUse()
    {
        using Use = fleet::SessionProof::Use;

        for (const Use use : { Use::Desktop, Use::Terminal })
        {
            Rig r;
            r.approvedFor = use;
            r.startHost();
            r.startViewer();
            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return !r.viewerEnded.empty();
                                }),
                            r.said());
            REQUIRE(!r.welcome);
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
