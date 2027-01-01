// Sound in a session, with made-up devices on both sides: that each line brings what it should and nothing else, and
// that the machine keeps to its owner's settings and to what the person there says, whatever the viewer asks for.
#include "Rig.h"
#include "support/Test.h"

#include <algorithm>
#include <chrono>
#include <thread>

using namespace desktest;
using sound::SoundKind;
using sound::TestSoundDevices;

class TstDeskSound
{
    static constexpr double kMusic = 440;
    static constexpr double kRoom = 950;
    static constexpr double kOperator = 1500;

    // Time goes on for the devices of both only in here.
    template <class F>
    static bool until(Rig& rig, F f, int ms = 8000)
    {
        for (int i = 0; i < ms / 10; ++i)
        {
            {
                const std::lock_guard guard(rig.lock);

                if (f())
                {
                    return true;
                }
            }

            rig.soundHere->pump();
            rig.soundThere->pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return false;
    }

    static void pass(Rig& rig, int ms)
    {
        const auto never = []
        {
            return false;
        };

        until(rig, never, ms);
    }

    // How much of a tone plays there from now on.
    static double plays(Rig& rig, TestSoundDevices& devices, double hertz)
    {
        pass(rig, 300); // what was on its way
        devices.heard();
        pass(rig, 400);
        return loudness(devices.heard(), hertz);
    }

    // In pieces of 50 ms: a packet that came too late on a busy computer moves the tone, and is no silence.
    static double loudness(const std::vector<std::int16_t>& samples, double hertz)
    {
        constexpr std::ptrdiff_t kPiece = 2400;
        double all = 0;
        int pieces = 0;

        for (auto at = samples.begin(); samples.end() - at >= kPiece; at += kPiece, ++pieces)
        {
            all += TestSoundDevices::amount({ at, at + kPiece }, hertz);
        }

        return pieces ? all / pieces : 0;
    }

    static bool isAt(Rig& rig, SoundLine line, SoundStep step, const std::string& why = {})
    {
        const auto there = [&]
        {
            return rig.v->sound().state(line) == ViewerSound::State{ step, why };
        };

        return until(rig, there);
    }

    static void start(Rig& rig, bool sound = true, bool microphone = true)
    {
        rig.host.whyNotSound = sound ? "" : "sound-off";
        rig.host.whyNotMicrophone = microphone ? "" : "mic-off";
        rig.soundThere->setTone(SoundKind::Tap, kMusic);
        rig.soundThere->setTone(SoundKind::Listen, kRoom, 0.3);
        rig.soundHere->setTone(SoundKind::Listen, kOperator);
        REQUIRE(rig.startRelay());
        rig.startHost();
        rig.startViewer();

        const auto offered = [&]
        {
            return rig.pictures > 0 && rig.v->sound().offer().there;
        };

        REQUIRE_MESSAGE(until(rig, offered), rig.said());
    }

    static bool silent(Rig& rig)
    {
        for (const SoundKind kind : { SoundKind::Tap, SoundKind::Listen, SoundKind::Play })
        {
            if (rig.soundThere->runs(kind) || rig.soundHere->runs(kind))
            {
                return false;
            }
        }

        return true;
    }

public:
    void itsSoundComesAndTheVoiceGoes()
    {
        Rig rig;

        start(rig);
        pass(rig, 200);
        REQUIRE(silent(rig)); // nothing starts by itself

        rig.v->sound().turn(SoundLine::Machine, true);
        REQUIRE(isAt(rig, SoundLine::Machine, SoundStep::On));
        REQUIRE(!rig.soundHere->runs(SoundKind::Listen));
        REQUIRE(plays(rig, *rig.soundHere, kMusic) > 0.25);

        rig.v->sound().turn(SoundLine::Voice, true, "screen");
        REQUIRE(isAt(rig, SoundLine::Voice, SoundStep::On));
        UPDRAFT_COMPARE(rig.soundThere->device(SoundKind::Play), std::string("screen"));
        REQUIRE(plays(rig, *rig.soundThere, kOperator) > 0.2);
        pass(rig, 1500); // the filter learns the way

        // Nobody hears their own voice again. A packet that came late lets a little through until it has learned anew.
        double echo = 1;

        for (int i = 0; i < 6 && echo >= 0.05; ++i)
        {
            echo = plays(rig, *rig.soundHere, kOperator);
        }

        REQUIRE(echo < 0.05);
        REQUIRE(plays(rig, *rig.soundHere, kMusic) > 0.2);

        rig.v->sound().setVolume(SoundLine::Machine, 0);
        REQUIRE(plays(rig, *rig.soundHere, kMusic) < 0.01);
        rig.v->sound().setVolume(SoundLine::Machine, 1);
        rig.v->sound().mute(SoundLine::Machine, true);
        REQUIRE(plays(rig, *rig.soundHere, kMusic) < 0.01);
        rig.v->sound().mute(SoundLine::Machine, false);
        REQUIRE(plays(rig, *rig.soundHere, kMusic) > 0.2);

        rig.v->sound().mute(SoundLine::Voice, true);

        const auto letGo = [&]
        {
            return !rig.soundHere->runs(SoundKind::Listen);
        };

        REQUIRE(until(rig, letGo));
        REQUIRE(plays(rig, *rig.soundThere, kOperator) < 0.01);

        rig.v->sound().turn(SoundLine::Machine, false);
        rig.v->sound().turn(SoundLine::Voice, false);

        const auto allOff = [&]
        {
            return silent(rig);
        };

        REQUIRE(until(rig, allOff));

        const int before = rig.pictures;

        rig.v->end();

        const auto over = [&]
        {
            return rig.summary.has_value();
        };

        REQUIRE(until(rig, over));
        REQUIRE((before > 0 && rig.summary->sound[std::size_t(SoundLine::Machine)] >= 2));
        UPDRAFT_COMPARE(rig.summary->sound[std::size_t(SoundLine::Room)], 0);
        UPDRAFT_COMPARE(rig.soundsThere, (std::vector<std::pair<SoundLine, bool>>
        {
            { SoundLine::Machine, true },
            { SoundLine::Voice, true },
            { SoundLine::Machine, false },
            { SoundLine::Voice, false }
        }));
    }

    void theOwnerDecides()
    {
        Rig rig;

        start(rig, false, false);
        UPDRAFT_COMPARE(rig.v->sound().offer().whyNot,
                        (std::array<std::string, kSoundLines>{ "sound-off", "mic-off", "sound-off" }));
        REQUIRE((rig.v->sound().offer().speakers.empty() && rig.v->sound().offer().microphones.empty()));

        // it asks all the same
        for (const SoundLine line : { SoundLine::Machine, SoundLine::Room, SoundLine::Voice })
        {
            rig.v->sound().turn(line, true);
            REQUIRE(isAt(rig, line, SoundStep::Off, line == SoundLine::Room ? "mic-off" : "sound-off"));
        }

        pass(rig, 200);
        REQUIRE((!rig.soundThere->runs(SoundKind::Tap) && !rig.soundThere->runs(SoundKind::Listen) &&
                 !rig.soundThere->runs(SoundKind::Play)));
        REQUIRE((rig.microphoneAsked.empty() && rig.soundsThere.empty()));
    }

    // Each time anew, and after three times no, no more.
    void theMicrophoneNeedsAYesEachTime()
    {
        Rig rig;

        start(rig);

        const auto asked = [&](std::size_t times)
        {
            const auto came = [&rig, times]
            {
                return std::size_t(std::ranges::count(rig.microphoneAsked, true)) == times;
            };

            return until(rig, came);
        };

        rig.v->sound().turn(SoundLine::Room, true);
        REQUIRE(asked(1));
        REQUIRE(isAt(rig, SoundLine::Room, SoundStep::Asking));
        pass(rig, 200);
        REQUIRE(!rig.soundThere->runs(SoundKind::Listen));
        rig.h->answerMicrophone(true);
        REQUIRE(isAt(rig, SoundLine::Room, SoundStep::On));
        REQUIRE(plays(rig, *rig.soundHere, kRoom) > 0.1);

        rig.h->endMicrophone(); // the button in the banner
        REQUIRE(isAt(rig, SoundLine::Room, SoundStep::Off, "mic-ended"));

        const auto letGo = [&]
        {
            return !rig.soundThere->runs(SoundKind::Listen);
        };

        REQUIRE(until(rig, letGo));

        rig.v->sound().turn(SoundLine::Room, true);
        REQUIRE(asked(2));
        rig.v->sound().turn(SoundLine::Room, false); // taken back: the question goes

        const auto gone = [&]
        {
            return !rig.microphoneAsked.back();
        };

        REQUIRE(until(rig, gone));
        rig.h->answerMicrophone(true); // too late
        pass(rig, 200);
        REQUIRE(!rig.soundThere->runs(SoundKind::Listen));

        for (std::size_t no = 0; no < 3; ++no)
        {
            rig.v->sound().turn(SoundLine::Room, true);
            REQUIRE(asked(3 + no));
            rig.h->answerMicrophone(false);
            REQUIRE(isAt(rig, SoundLine::Room, SoundStep::Off, "mic-denied"));
        }

        rig.v->sound().turn(SoundLine::Room, true);
        pass(rig, 300);
        REQUIRE(asked(5));
        REQUIRE(!rig.soundThere->runs(SoundKind::Listen));
    }

    // Until then somebody between the two could be the one who listens.
    void nothingBeforeTheCodesAreCompared()
    {
        Rig rig;

        rig.viewer.expectedKey.clear();

        start(rig);
        rig.v->sound().turn(SoundLine::Machine, true);
        rig.v->sound().turn(SoundLine::Voice, true);
        pass(rig, 400);
        REQUIRE((rig.soundsThere.empty() && !rig.soundHere->runs(SoundKind::Listen)));
        rig.v->confirm();
        rig.v->sound().turn(SoundLine::Machine, false);
        rig.v->sound().turn(SoundLine::Machine, true);
        REQUIRE(isAt(rig, SoundLine::Machine, SoundStep::On));
    }

    void whatIsMissingIsSaid()
    {
        Rig rig;

        rig.soundThere->setProblem(SoundKind::Tap, "sound-unsupported");
        rig.soundHere->setProblem(SoundKind::Listen, "no-device");
        start(rig);
        UPDRAFT_COMPARE(rig.v->sound().offer().whyNot[0], std::string("sound-unsupported"));
        rig.v->sound().turn(SoundLine::Machine, true);
        REQUIRE(isAt(rig, SoundLine::Machine, SoundStep::Off, "sound-unsupported"));
        rig.v->sound().turn(SoundLine::Voice, true);

        const auto said = [&]
        {
            return rig.v->sound().state(SoundLine::Voice).why == "my-no-device";
        };

        REQUIRE(until(rig, said));
    }
};

UPDRAFT_CASE(TstDeskSound, itsSoundComesAndTheVoiceGoes)
UPDRAFT_CASE(TstDeskSound, theOwnerDecides)
UPDRAFT_CASE(TstDeskSound, theMicrophoneNeedsAYesEachTime)
UPDRAFT_CASE(TstDeskSound, nothingBeforeTheCodesAreCompared)
UPDRAFT_CASE(TstDeskSound, whatIsMissingIsSaid)
