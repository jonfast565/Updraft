// What the console makes of a program's output, and of keys: cells, history, sizes, and nothing beyond the screen.
#include "support/Test.h"
#include "updraft/terminal_screen/Cell.h"
#include "updraft/terminal_screen/Colour.h"
#include "updraft/terminal_screen/Key.h"
#include "updraft/terminal_screen/Screen.h"

#include <cmath>
#include <random>

using namespace updraft::terminal_screen;

class TstTerminalScreen
{
public:
    void textColoursAndCursor()
    {
        Screen screen(20, 4);

        screen.write("plain \x1b[1;31mred\x1b[0m\r\n\xe4\xb8\xad!\x1b[7mx");

        const auto top = screen.screenLine();

        UPDRAFT_COMPARE(screen.text(top), std::string("plain red"));
        UPDRAFT_COMPARE(screen.text(top + 1), std::string("\xe4\xb8\xad!x"));

        const Cell red = screen.cell(top, 6);
        const Cell wide = screen.cell(top + 1, 0);

        REQUIRE((red.bold && !red.foreground.isDefault && red.foreground.red > red.foreground.blue &&
                 red.background.isDefault));
        REQUIRE((wide.width == 2 && screen.cell(top + 1, 1).text.empty() && screen.cell(top + 1, 3).reverse));
        REQUIRE((screen.cursorLine() == top + 1 && screen.cursorCol() == 4 && screen.cursorVisible()));
        screen.write("\x1b[?25l");
        REQUIRE(!screen.cursorVisible());
        REQUIRE((screen.cell(top + 99, 0).text.empty() && screen.cell(-1, 0).text.empty() &&
                 screen.cell(top, 999).text.empty()));
    }

    void coloursCanBeReadOnTheDarkBackground()
    {
        const auto part = [](double v)
        {
            v /= 255;
            return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        };

        const auto light = [&](double r, double g, double b)
        {
            return 0.2126 * part(r) + 0.7152 * part(g) + 0.0722 * part(b) + 0.05;
        };

        const double back = light(0x17, 0x1a, 0x1f); // TerminalPane's
        Screen screen(20, 4);
        for (int i = 1; i < 16; ++i)
        {
            // 0 is "black": seldom written, and meant to be dark
            screen.write("\r\x1b[" + std::to_string(i < 8 ? 30 + i : 82 + i) + "mx");

            const Colour colour = screen.cell(screen.screenLine(), 0).foreground;

            REQUIRE_MESSAGE(light(colour.red, colour.green, colour.blue) / back >= 4.5, i);
        }
    }

    void historyKeepsItsNumbersAndItsLimit()
    {
        Screen screen(20, 3);

        for (int i = 0; i < 10; ++i)
        {
            screen.write("line " + std::to_string(i) + "\r\n");
        }

        UPDRAFT_COMPARE(screen.screenLine(), std::int64_t(8));

        for (int i = 0; i < 10; ++i)
        {
            UPDRAFT_COMPARE(screen.text(i), "line " + std::to_string(i));
        }

        screen.resize(30, 6); // lines come back from the history
        UPDRAFT_COMPARE(screen.screenLine(), std::int64_t(5));

        for (int i = 0; i < 10; ++i)
        {
            UPDRAFT_COMPARE(screen.text(i), "line " + std::to_string(i));
        }

        for (int i = 10; i < 12000; ++i)
        {
            screen.write("line " + std::to_string(i) + "\r\n");
        }

        REQUIRE(screen.firstLine() > 1900);
        UPDRAFT_COMPARE(screen.text(screen.firstLine()), "line " + std::to_string(screen.firstLine()));
        screen.write("\x1b[?1049hfull");

        const auto lines = screen.screenLine();

        for (int i = 0; i < 50; ++i)
        {
            screen.write("x\r\n");
        }

        REQUIRE((screen.alternate() && screen.screenLine() == lines));
        screen.write("\x1b[?1049l");
        REQUIRE(!screen.alternate());
        screen.write("\x1b[3J");
        REQUIRE(screen.firstLine() == screen.screenLine());
    }

    // Margins and a saved cursor that the new size does not have are where libvterm would leave its own lines.
    void smallerWithMarginsAndASavedCursor()
    {
        Screen screen(80, 30);

        screen.write("\x1b[29;70Hx\x1b"
                     "7\x1b[20;28r\x1b[?6h\x1b[31mred");
        screen.resize(10, 2);
        REQUIRE((screen.cursorVisible() && screen.cursorLine() < screen.endLine() && screen.cursorCol() < 10));
        screen.write("\x1b"
                     "8ok");
        REQUIRE((screen.cursorLine() < screen.endLine() && screen.cursorLine() >= screen.screenLine()));
        screen.resize(97, 8);
        screen.write("\x1b[H\x1b[2Jdone");
        UPDRAFT_COMPARE(screen.text(screen.screenLine()), std::string("done"));
        UPDRAFT_COMPARE(screen.takeReplies(), std::string());
    }

    void keys()
    {
        Screen screen;

        UPDRAFT_COMPARE(screen.key(Key::Up), std::string("\x1b[A"));
        screen.write("\x1b[?1h");
        UPDRAFT_COMPARE(screen.key(Key::Up), std::string("\x1bOA"));
        UPDRAFT_COMPARE(screen.key(Key::Right, { false, false, true }), std::string("\x1b[1;5C"));
        UPDRAFT_COMPARE(screen.key(Key::Enter, { true, false, true }), std::string("\r"));
        UPDRAFT_COMPARE(screen.key(Key::Backspace), std::string("\x7f"));
        UPDRAFT_COMPARE(screen.key(Key::Tab, { true, false, false }), std::string("\x1b[Z"));
        UPDRAFT_COMPARE(screen.key(Key::F1), std::string("\x1bOP"));
        UPDRAFT_COMPARE(screen.key(Key::F12), std::string("\x1b[24~"));
        UPDRAFT_COMPARE(Screen::typed("c", { false, false, true }), std::string("\x03"));
        UPDRAFT_COMPARE(Screen::typed("[", { false, false, true }), std::string("\x1b"));
        UPDRAFT_COMPARE(Screen::typed("m", { false, false, true }), std::string("\r"));
        UPDRAFT_COMPARE(Screen::typed(" ", { false, false, true }), std::string(1, '\0'));
        UPDRAFT_COMPARE(Screen::typed("\xc3\xa9", { false, true, false }), std::string("\x1b\xc3\xa9"));
    }

    // A pasted text can't end its own marks or carry a key press of its own.
    void pastes()
    {
        Screen screen;

        UPDRAFT_COMPARE(screen.pasted("a\r\nb\nc\td\x1b[201~\x03 \xc2\x9b"), std::string("a\rb\rc\td[201~ "));
        screen.write("\x1b[?2004h");
        UPDRAFT_COMPARE(screen.pasted("x\x1b[201~y"), std::string("\x1b[200~x[201~y\x1b[201~"));
    }

    void aProgramReachesNothingElse()
    {
        Screen screen;

        screen.write("\x1b]52;c;c2VjcmV0\x07\x1b]52;c;?\x07"); // set and read the clipboard
        UPDRAFT_COMPARE(screen.takeReplies(), std::string());
        screen.write("\x1b]0;safe\x07");
        UPDRAFT_COMPARE(screen.title(), std::string("safe"));
        screen.write("\x1b]0;a\xe2\x80\xae"
                     "b" +
                     std::string(5000, 'x') + "\x07");
        REQUIRE((screen.title().size() == Screen::kMaxTitle && screen.title().substr(0, 3) == "abx"));
        screen.write("\x1b[21t\x1b[20t"); // say your title: that would type it
        UPDRAFT_COMPARE(screen.takeReplies(), std::string());
        screen.write("\x1b[6n");
        UPDRAFT_COMPARE(screen.takeReplies(), std::string("\x1b[1;1R"));

        for (int i = 0; i < 100000; ++i)
        {
            screen.write("\x1b[6n");
        }

        REQUIRE(screen.takeReplies().size() <= 64 * 1024);
    }

    // Sequences that make libvterm write past its state, or never come back.
    void sequencesOfAnInsaneSize()
    {
        Screen screen(20, 4);

        screen.write("\x1b[b\x1b[9999999999b"
                     "a\x1b[3b.\x1b[99999999b");
        UPDRAFT_COMPARE(screen.text(screen.screenLine()).substr(0, 6), std::string("aaaa.."));
        screen.write("\x1b"
                     "c\x1b[" +
                     std::string(100000, ';') + "mx\x1b[" + std::string(100000, '7') +
                     "Cy\x1b[1;2;3;4;5;6;7;8;9;1;2;3;4;5;6;7;8mz");
        UPDRAFT_COMPARE(screen.text(screen.screenLine(), 0, 1), std::string("x"));
        screen.write("\x1b"
                     "c\x1bP" +
                     std::string(100000, 'q') + "\x1b\\ok\x1b[3"); // the rest of this one comes later
        screen.write("1mred\x1b]0;never ended");
        screen.resize(30, 5);
        screen.write("\x1b[0m!");
        REQUIRE((screen.text(screen.screenLine()) == "okred!" &&
                 screen.cell(screen.screenLine(), 2).foreground.red > 0 && screen.title().empty()));
    }

    void mouseOnlyWhereWanted()
    {
        Screen screen;

        UPDRAFT_COMPARE(screen.mouse(2, 3, 1, true), std::string());
        screen.write("\x1b[?1000h\x1b[?1006h");
        REQUIRE(screen.wantsMouse());
        screen.mouse(2, 3, 1, false);
        UPDRAFT_COMPARE(screen.mouse(2, 3, 1, true), std::string("\x1b[<0;4;3M"));
    }

    // Whatever comes, at any size, only the screen changes.
    void anythingAtAll()
    {
        std::mt19937 random(20261221);

        const std::string pieces[] =
        {
            "\x1b[",
            "\x1b]",
            "\x1bP",
            "\x1b_",
            "?",
            ";",
            ":",
            "999999999999",
            "1049",
            "h",
            "l",
            "m",
            "r",
            "J",
            "K",
            "L",
            "M",
            "P",
            "@",
            "S",
            "T",
            "X",
            "\x07",
            "\x1b\\",
            "\xe4\xb8\xad",
            "\xcc\x81",
            "\xff",
            "\n",
            "\r",
            "\t",
            "\b",
            "\x1b"
            "c",
            "\x1b"
            "7",
            "\x1b"
            "8",
            "\x1b"
            "D",
            "\x1b"
            "M",
            "\x1b#6",
            "\x1b#8",
            "text",
            "0",
            "1",
            "2",
            "38;5;300",
            "\x1b[?69h",
            "s",
            "'}",
            "\x0e"
        };

        for (int round = 0; round < 60; ++round)
        {
            Screen screen(int(random() % 90), int(random() % 40));

            for (int i = 0; i < 1500; ++i)
            {
                std::string piece = pieces[random() % std::size(pieces)];

                if (random() % 10 == 0)
                {
                    piece[random() % piece.size()] = char(random());
                }

                screen.write(piece);

                if (random() % 40 == 0)
                {
                    screen.resize(int(random() % 130), int(random() % 60));
                }

                if (random() % 40 == 0)
                {
                    screen.pasted(piece);
                }
            }

            REQUIRE((screen.cursorCol() >= 0 && screen.cursorCol() <= screen.cols() &&
                     screen.cursorLine() >= screen.screenLine() && screen.cursorLine() < screen.endLine()));

            for (auto line = screen.firstLine(); line < screen.endLine(); ++line)
            {
                screen.text(line);
            }

            screen.takeReplies();
        }
    }
};

UPDRAFT_CASE(TstTerminalScreen, textColoursAndCursor)
UPDRAFT_CASE(TstTerminalScreen, coloursCanBeReadOnTheDarkBackground)
UPDRAFT_CASE(TstTerminalScreen, historyKeepsItsNumbersAndItsLimit)
UPDRAFT_CASE(TstTerminalScreen, smallerWithMarginsAndASavedCursor)
UPDRAFT_CASE(TstTerminalScreen, keys)
UPDRAFT_CASE(TstTerminalScreen, pastes)
UPDRAFT_CASE(TstTerminalScreen, aProgramReachesNothingElse)
UPDRAFT_CASE(TstTerminalScreen, sequencesOfAnInsaneSize)
UPDRAFT_CASE(TstTerminalScreen, mouseOnlyWhereWanted)
UPDRAFT_CASE(TstTerminalScreen, anythingAtAll)
