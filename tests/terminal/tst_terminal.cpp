// A shell through the relay, as the console and the agent use it: typing, sizes, floods, large pastes, and every way it can
// end, after which nothing it ran in front is left.
#include "Test.h"
#include "TerminalRig.h"

#include <thread>
#include <future>
#include "Test.h"

using namespace termtest;
using base::Text;

class TstTerminal
{
public:
    void typesReadsAndExits()
    {
        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        UPDRAFT_COMPARE(r.welcome->account, std::string("tester"));
        REQUIRE(r.known);
        REQUIRE(r.v->input("exit 3\r"));
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.summary && !r.viewerEnded.empty();
                            }),
                        r.said());
        UPDRAFT_COMPARE(r.viewerEnded, std::string("exited"));
        UPDRAFT_COMPARE(r.exitCode.value_or(-1), 3);
        UPDRAFT_COMPARE(r.summary->exitCode.value_or(-1), 3);
        REQUIRE((r.summary->started && r.summary->typed > 10 && r.summary->printed == r.shown));
        REQUIRE(!r.v->input("x"));
    }

    void nothingRunsBeforeTheMachineIsRecognised()
    {
        Rig r;
        r.viewer.expectedKey.clear();
        r.startBoth();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.answered;
                            }),
                        r.said());
        REQUIRE((!r.known && r.seenKey == r.machine.publicKey && r.code.size() == 6));
        REQUIRE(!r.waitFor(
            [&]
            {
                return r.live || r.welcome;
            },
            1500));
        REQUIRE(!r.v->input("touch here\r"));
        r.v->resize(100, 30);
        r.v->confirm();
        r.v->confirm(); // twice is once
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.welcome.has_value();
                            }),
                        r.said());
        REQUIRE_MESSAGE(r.answers("now"), r.said());
    }

    void anotherMachineIsNotTalkedTo()
    {
        Rig changed;
        changed.viewer.expectedKey = base::Crypto::generateKeyPair().publicKey;
        changed.startBoth();
        REQUIRE(changed.waitFor(
            [&]
            {
                return !changed.viewerEnded.empty();
            }));
        UPDRAFT_COMPARE(changed.viewerEnded, std::string("key-changed"));
        // a signature made for screen sharing does not open a terminal
        Rig desk;
        desk.approvedFor = fleet::SessionProof::Use::Desktop;
        desk.startBoth();
        REQUIRE(desk.waitFor(
            [&]
            {
                return !desk.viewerEnded.empty();
            }));
        UPDRAFT_COMPARE(desk.viewerEnded, std::string("not-the-machine"));
        REQUIRE(desk.waitFor(
            [&]
            {
                return desk.summary.has_value();
            }));
        REQUIRE((!desk.summary->started && !changed.live && !desk.live));
    }

    void theShellKnowsItsSize()
    {
        Rig r;
        r.viewer.cols = 91;
        r.viewer.rows = 33;
        REQUIRE_MESSAGE(r.open(), r.said());
        const std::string ask = Shells::kWindows ? "mode con\r" : "stty size\r";
        const auto shows = [&](const std::string& cols, const std::string& rows)
        {
            return r.waitFor(
                [&]
                {
                    return Shells::kWindows ? Text::contains(r.output, cols) && Text::contains(r.output, rows)
                                            : Text::contains(r.output, rows + " " + cols);
                });
        };

        REQUIRE(r.v->input(ask));
        REQUIRE_MESSAGE(shows("91", "33"), r.said());
        r.v->resize(117, 41);
        REQUIRE(r.v->input(ask));
        REQUIRE_MESSAGE(shows("117", "41"), r.said());
    }

    // A console that is behind holds the program up, and Ctrl+C still stops it at once.
    void aFloodWaitsAndStops()
    {
        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE(r.v->input(Shells::kWindows
                               ? "for /l %i in (0,0,1) do @echo yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy\r"
                               : "yes\r"));
        const std::uint64_t enough = Shells::kWindows ? 100 * 1024 : 3 * 1024 * 1024;
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.shown > enough;
                            },
                            30000),
                        r.said());
        r.consume = false;
        test::Wait::wait(1000);
        std::uint64_t held = 0;

        {
            const std::lock_guard l(r.lock);
            held = r.shown;
        }

        test::Wait::wait(1000);

        if (!Shells::kWindows)
        {
            const std::lock_guard l(r.lock);
            UPDRAFT_COMPARE(r.shown, held);
        } // cmd's loop may be slower than the window

        r.consume = true;
        r.v->consumed(Messages::kWindow);
        REQUIRE(r.v->input("\x03"));
        REQUIRE_MESSAGE(r.answers("calm"), r.said().substr(0, 200));
        std::uint64_t quiet = 0;
        test::Wait::wait(300);

        {
            const std::lock_guard l(r.lock);
            quiet = r.shown;
        }

        test::Wait::wait(500);
        const std::lock_guard l(r.lock);
        UPDRAFT_COMPARE(r.shown, quiet);
    }

    // Whoever says that output was shown, and however many at once: the other side only ever hears a total that grows.
    void severalThreadsMaySayWhatWasShown()
    {
        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE(r.v->input(Shells::kWindows
                               ? "for /l %i in (1,1,400) do @echo yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy\r"
                               : "yes | head -n 200000\r"));
        std::vector<std::thread> all;

        for (int t = 0; t < 4; ++t)
        {
            all.emplace_back(
                [&r]
                {
                    for (int i = 0; i < 100; ++i)
                    {
                        r.v->consumed(1);
                    }
                });
        }

        for (std::thread& t : all)
        {
            t.join();
        }

        REQUIRE_MESSAGE(r.answers("calm"), r.said().substr(0, 200));
    }

    void aLargePasteArrivesWhole()
    {
        if (Shells::kWindows)
        {
            UPDRAFT_SKIP("cmd has no program that reads until a key");
        }

        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE(r.v->input("stty -echo; cat > pasted; echo sto''red\r"));
        test::Wait::wait(500);
        std::string text;

        for (int i = 0; text.size() < 600 * 1024; ++i)
        {
            text += std::to_string(i) + " the quick brown fox jumps over the lazy dog\n";
        }

        REQUIRE(r.v->input(text)); // more than twice what may be on its way
        REQUIRE(r.v->input("\x04"));
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return Text::contains(r.output, "stored");
                            },
                            40000),
                        r.said());
        REQUIRE(base::Fs::readFile(r.home.filePath("pasted"), 2 * 1024 * 1024).value_or("") == text);
        REQUIRE(!r.v->input(std::string(ViewerSession::kMaxPending + 1, 'x')));
    }

    // Nothing that ran in front outlives the session, whoever ends it.
    void endingEndsWhatRuns()
    {
        if (Shells::kWindows)
        {
            return windowsEnding();
        }

        for (const bool viewer : { true, false })
        {
            Rig r;
            REQUIRE_MESSAGE(r.open(), r.said());
            REQUIRE(
                r.v->input("sh -c 'trap \"\" HUP; echo pi''d=$$.; exec sleep 600'\r")); // one that ignores the hang-up
            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return Text::contains(r.output, "pid=");
                                }),
                            r.said());
            std::int64_t pid = 0;

            {
                const std::lock_guard l(r.lock);
                const std::string rest = r.output.substr(r.output.rfind("pid=") + 4);
                REQUIRE(Text::toInt64(rest.substr(0, rest.find('.')), &pid));
            }

            REQUIRE(base::Process::isAlive(pid));

            if (viewer)
            {
                r.v->end();
            }
            else
            {
                r.h->end("ended-here");
            }

            REQUIRE_MESSAGE(r.waitFor(
                                [&]
                                {
                                    return r.summary && !r.viewerEnded.empty();
                                }),
                            r.said());
            UPDRAFT_COMPARE(r.summary->reason, std::string(viewer ? "ended-by-viewer" : "ended-here"));
            UPDRAFT_COMPARE(r.viewerEnded, r.summary->reason);
            REQUIRE(test::Wait::waitFor(
                [&]
                {
                    return !base::Process::isAlive(pid);
                },
                3000));
        }
    }

    // A shell whose last words nobody read must not keep the agent waiting (macOS holds its exit back until they are read).
    void unreadOutputDoesNotHoldTheEndUp()
    {
        for (int i = 0; i < 8; ++i)
        {
            test::TempDir home;
            Pty::Options o;
            o.program = Shells::plain(home.path()).program;
            o.environment = Shells::clean(home.path());
            o.workingDir = home.path();
            std::string why;
            auto done = std::make_shared<std::promise<void>>();
            auto ended = done->get_future();
            std::unique_ptr<Pty> pty = Pty::start(o, &why);
            REQUIRE_MESSAGE(pty, why);
            REQUIRE(pty->write(Shells::kWindows ? "dir C:\\Windows\\System32\r" : "yes | head -200\r"));
            std::this_thread::sleep_for(std::chrono::milliseconds(40 * i));
            std::thread(
                [p = std::move(pty), done]() mutable
                {
                    p.reset();
                    done->set_value();
                })
                .detach();
            REQUIRE(ended.wait_for(std::chrono::seconds(6)) == std::future_status::ready);
        }
    }

    void limitsEndIt()
    {
        Rig time;
        time.host.limits.longest = std::chrono::milliseconds(1500);
        REQUIRE_MESSAGE(time.open(), time.said());
        REQUIRE_MESSAGE(time.waitFor(
                            [&]
                            {
                                return !time.viewerEnded.empty();
                            }),
                        time.said());
        UPDRAFT_COMPARE(time.viewerEnded, std::string("expired"));

        Rig nobody;
        nobody.host.limits.joinWithin = std::chrono::milliseconds(500);
        nobody.startHost();
        REQUIRE(nobody.waitFor(
            [&]
            {
                return nobody.summary.has_value();
            }));
        UPDRAFT_COMPARE(nobody.summary->reason, std::string("no-viewer"));

        Rig undecided;
        undecided.viewer.expectedKey.clear();
        undecided.host.limits.compareWithin = std::chrono::milliseconds(500);
        undecided.startBoth();
        REQUIRE(undecided.waitFor(
            [&]
            {
                return undecided.summary.has_value();
            }));
        UPDRAFT_COMPARE(undecided.summary->reason, std::string("not-compared"));

        Rig broken;
        broken.host.shell.program = broken.home.filePath("no-such-shell");
        broken.startBoth();
        REQUIRE(broken.waitFor(
            [&]
            {
                return !broken.viewerEnded.empty() && broken.summary;
            }));
        UPDRAFT_COMPARE(broken.viewerEnded, std::string("start"));
        REQUIRE(!broken.summary->started);

        Rig cut;
        REQUIRE_MESSAGE(cut.open(), cut.said());
        cut.relay->end(cut.session);
        REQUIRE_MESSAGE(cut.waitFor(
                            [&]
                            {
                                return cut.summary && !cut.viewerEnded.empty();
                            }),
                        cut.said());
        UPDRAFT_COMPARE(cut.summary->reason, std::string("disconnected"));
    }

    void theAccountsOwnShellIsFound()
    {
        std::string why;
        const auto s = Shell::find({}, &why);
        REQUIRE_MESSAGE(s, why);
        REQUIRE((base::Fs::isAbsolute(s->program) && !s->account.empty()));
        REQUIRE(!Shell::find(test::TempDir().filePath("none"), &why));
        REQUIRE(Text::contains(why, "cannot be run"));
    }

private:
    void windowsEnding()
    {
        Rig r;
        REQUIRE_MESSAGE(r.open(), r.said());
        REQUIRE(r.v->input("ping -n 600 127.0.0.1\r"));
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return Text::contains(r.output, "TTL=");
                            }),
                        r.said());
        r.v->end();
        REQUIRE_MESSAGE(r.waitFor(
                            [&]
                            {
                                return r.summary.has_value();
                            }),
                        r.said());
        UPDRAFT_COMPARE(r.summary->reason, std::string("ended-by-viewer"));
    }
};

UPDRAFT_CASE(TstTerminal, typesReadsAndExits)
UPDRAFT_CASE(TstTerminal, nothingRunsBeforeTheMachineIsRecognised)
UPDRAFT_CASE(TstTerminal, anotherMachineIsNotTalkedTo)
UPDRAFT_CASE(TstTerminal, theShellKnowsItsSize)
UPDRAFT_CASE(TstTerminal, aFloodWaitsAndStops)
UPDRAFT_CASE(TstTerminal, severalThreadsMaySayWhatWasShown)
UPDRAFT_CASE(TstTerminal, aLargePasteArrivesWhole)
UPDRAFT_CASE(TstTerminal, endingEndsWhatRuns)
UPDRAFT_CASE(TstTerminal, unreadOutputDoesNotHoldTheEndUp)
UPDRAFT_CASE(TstTerminal, limitsEndIt)
UPDRAFT_CASE(TstTerminal, theAccountsOwnShellIsFound)
