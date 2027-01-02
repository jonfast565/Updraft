#include "Beside.h"
#include "End.h"
#include "Pipe.h"
#include "PretendScreen.h"
#include "support/Test.h"
#include "updraft/legacy/FarScreen.h"
#include "updraft/legacy/ScreenServer.h"
#include "updraft/legacy/SessionCommand.h"

#include <cstring>

using namespace updraft;
using legacy::FarScreen;
using legacy::Screen;
using legacy::ScreenCall;
using legacy::SessionCommand;

class TstFarScreen
{
public:
    void allOfAScreen()
    {
        Beside b;

        CHECK_EQ(b.started, 0);
        CHECK_EQ(b.far.problem(true), "");
        CHECK_EQ(b.started, 1);

        b.real.answer = Screen::Answer::OnlySeeing;
        CHECK(b.far.ask({ "Kim (kim)", "see and control this screen", 30, true }) == Screen::Answer::OnlySeeing);
        REQUIRE_EQ(b.real.asked.size(), 1U);
        CHECK_EQ(b.real.asked[0], "Kim (kim) wants to see and control this screen");

        const Screen::Banner banner
        {
            "Kim (kim)",
            "see this screen",
            "123456",
            9
        };

        b.far.show(banner);
        CHECK(b.real.seen() == banner);

        const Screen::Shape shape = b.far.shape();

        CHECK_EQ(shape.width, 200);
        CHECK_EQ(shape.height, 130);
        CHECK_EQ(int(shape.layout), int(Screen::Layout::Xrgb32));

        int stride = 0;
        int realStride = 0;
        const std::uint8_t* rows = b.far.rows(64, 64, &stride);
        const std::uint8_t* real = b.real.rows(64, 64, &realStride);

        REQUIRE(rows);
        CHECK_EQ(stride, 800);
        CHECK(std::memcmp(rows, real, 800 * 64) == 0);
        CHECK_FALSE(b.far.rows(100, 64, &stride)); // behind the last row
        CHECK_FALSE(b.far.rows(0, 65, &stride));

        CHECK(b.far.inject(desk::InputEvent::move(0, 0.25, 0.5)));
        CHECK_FALSE(b.far.ended());
        b.real.endUsed = true;
        b.far.idle(0);
        CHECK(b.far.ended());

        b.far.hide();
        CHECK_FALSE(b.real.seen().has_value());
        CHECK_EQ(b.stopped, 1);
        CHECK_EQ(b.far.problem(false), ""); // another session has one of its own
        CHECK_EQ(b.started, 2);
    }

    void nobodyAndRefused()
    {
        Beside b;

        b.nobody = true;

        CHECK_EQ(b.far.problem(false), "no-user");
        b.nobody = false;
        CHECK_EQ(b.far.problem(false), "no-user"); // not tried again at once
        b.now += 6000;
        CHECK_EQ(b.far.problem(false), "");

        b.real.noControl = "control-unsupported";
        CHECK_EQ(b.far.problem(true), "control-unsupported");
        CHECK_EQ(b.stopped, 0);
        b.real.trouble = "something nobody knows";
        CHECK_EQ(b.far.problem(false), "view-unsupported");
        b.real.trouble = "locked";
        CHECK_EQ(b.far.problem(false), "locked");
        CHECK_EQ(b.stopped, 1); // no helper waits for nothing

        b.real.trouble = "";
        b.now += 6000;
        b.real.answer = Screen::Answer::Denied;
        CHECK(b.far.ask({ "Kim", "see this screen", 30, false }) == Screen::Answer::Denied);
        CHECK_EQ(b.stopped, 2);
    }

    void theHelperGoes()
    {
        Beside b;

        CHECK_EQ(b.far.problem(false), "");
        b.pipe->close();

        int stride = 0;

        CHECK_EQ(b.far.shape().width, 0);
        CHECK_FALSE(b.far.rows(0, 10, &stride));
        CHECK_FALSE(b.far.inject(desk::InputEvent::move(0, 0, 0)));
        CHECK_EQ(b.far.problem(false), "view-unsupported");
        CHECK_EQ(b.started, 1); // none that nobody was asked about comes in the middle of a session
        b.far.hide();
        CHECK_EQ(b.far.problem(false), "");
    }

    // What runs with the person's rights is not believed.
    void aHelperThatLies()
    {
        for (const char* said :
             { R"({"width":1000000,"height":5})", R"({"width":-4,"height":5})", "[]", "", "{\"width\":" })
        {
            auto pipe = std::make_shared<Pipe>();
            std::vector<std::uint8_t> memory(1000);

            const auto l1 = [&]
            {
                return FarScreen::Helper
                {
                    std::make_unique<End>(pipe, 0),
                    memory.data(),
                    memory.size()
                };
            };

            const auto l2 = [] {};

            const auto l3 = []
            {
                return std::uint64_t(1);
            };

            const auto l4 = [](int) {};
            FarScreen far({ l1, l2, l3, l4 });
            End lies(pipe, 1);

            REQUIRE(ScreenCall{ ScreenCall::About::Shape, said }.write(lies));
            CHECK_EQ(far.shape().width, 0);
        }

        auto pipe = std::make_shared<Pipe>();
        End from(pipe, 0);
        End to(pipe, 1);

        REQUIRE(to.write("s\xff\xff\xff", 4)); // longer than anything is
        CHECK_FALSE(ScreenCall::read(from).has_value());
        REQUIRE(to.write("?\0\0\0", 4));
        CHECK_FALSE(ScreenCall::read(from).has_value());
    }

    void eachSystemsWay()
    {
        using Line = std::vector<std::string>;

        const SessionCommand::Person kim
        {
            501,
            77
        };

        CHECK(SessionCommand::line("10.4.11", kim, "/P") == Line{ "/P", "501" });
        CHECK(SessionCommand::line("10.5.8", kim, "/P") == Line{ "/bin/launchctl", "bsexec", "77", "/P", "501" });
        CHECK(SessionCommand::line("10.9.5", { 501, 0 }, "/P").empty());
        CHECK(SessionCommand::line("10.10", kim, "/P") == Line{ "/bin/launchctl", "asuser", "501", "/P", "501" });
        CHECK(SessionCommand::line("15.1", { 501, 0 }, "/P") == Line{ "/bin/launchctl", "asuser", "501", "/P", "501" });
        CHECK(SessionCommand::line("10.5", { 0, 77 }, "/P").empty()); // never as root
        CHECK(SessionCommand::line("", kim, "/P").empty());
        CHECK(SessionCommand::line("10.3.9", kim, "/P").empty());
    }
};

UPDRAFT_CASE(TstFarScreen, allOfAScreen)
UPDRAFT_CASE(TstFarScreen, nobodyAndRefused)
UPDRAFT_CASE(TstFarScreen, theHelperGoes)
UPDRAFT_CASE(TstFarScreen, aHelperThatLies)
UPDRAFT_CASE(TstFarScreen, eachSystemsWay)
