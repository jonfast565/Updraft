// Typing into Windows' own Notepad, as a session and a macro do it. It opens a window and needs one that is in front,
// so it is opt-in like its neighbours: ctest -R tst_native_typing, by whoever is signed in at the screen.
#include "Notepad.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/desk/Backends.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/MacroPlayer.h"

#include <windows.h>
#include <shellapi.h>
#include <string>

namespace
{

using namespace updraft;

}

class TstNativeTyping
{
public:
    void notepadGetsWhatIsTyped()
    {
        const Notepad notepad;

        REQUIRE_MESSAGE(notepad.ready(), notepad.state());

        const auto desktop = desk::Backends::make({});
        std::string why;

        REQUIRE_MESSAGE(desktop->open(desk::Scope::Control, &why), why);

        for (int i = 0; i < 5; ++i)
        {
            notepad.write(L"");
            REQUIRE_MESSAGE(desktop->inject(desk::InputEvent::type(kText), &why), why);
            REQUIRE_MESSAGE(arrives(notepad, kText), notepad.read());
        }
    }

    void notepadGetsWhatAMacroTypes()
    {
        const Notepad notepad;

        REQUIRE_MESSAGE(notepad.ready(), notepad.state());

        const auto desktop = desk::Backends::make({});
        std::string why;

        REQUIRE_MESSAGE(desktop->open(desk::Scope::Control, &why), why);

        fleet::MacroStep step;
        step.kind = fleet::MacroStep::Kind::Text;
        step.text = kText;
        fleet::Macro macro;
        macro.steps = { step };

        for (int i = 0; i < 5; ++i)
        {
            notepad.write(L"");
            UPDRAFT_COMPARE(desk::MacroPlayer(*desktop).play(macro).reason, std::string("done"));
            REQUIRE_MESSAGE(arrives(notepad, kText), notepad.read());
        }
    }

private:
    static bool arrives(const Notepad& notepad, const std::string& text)
    {
        const auto isThere = [&]
        {
            return notepad.read() == text;
        };

        return test::Wait::until(isThere, 3000);
    }

    // Double letters, Shift, and what no keyboard has: at most InputEvent::kMaxText bytes
    static constexpr const char* kText = "hello, Balloon Committee! \"aabbcc\" (1122) Pass_word+99 ä€中😀 xx";
};

UPDRAFT_CASE(TstNativeTyping, notepadGetsWhatIsTyped)
UPDRAFT_CASE(TstNativeTyping, notepadGetsWhatAMacroTypes)
