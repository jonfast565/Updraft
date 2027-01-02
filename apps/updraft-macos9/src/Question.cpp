#include "Question.h"

#include "AlertButtons.h"
#include "CancelKeys.h"
#include "LineDialog.h"
#include "MacFile.h"
#include "Patience.h"
#include "Platinum.h"
#include "updraft/base/Text.h"

#include <Dialogs.h>

namespace updraft::macos9
{

bool Question::confirm(const legacy::Contents::Question& question)
{
    Str255 title;
    Str255 text;
    Str255 yes;
    Str255 no;

    MacFile::pstring(question.title, title);
    MacFile::pstring(question.text, text);
    MacFile::pstring(question.button, yes);
    MacFile::pstring("Cancel", no);

    // Return cancels. The system refuses one button for both keys (paramErr), and with a filter it leaves Return to it,
    // so both are ours.
    static const ModalFilterUPP escapes = NewModalFilterUPP(&CancelKeys::filter);
    const platinum::AlertButtons buttons =
    {
        false,
        false,
        UniversalProcPtr(escapes),
        yes,
        no,
        nullptr,
        CancelKeys::kCancel,
        0,
        0
    };

    short hit = 0;

    return platinum::StandardAlert(platinum::kCautionAlert, title, text, &buttons, &hit) == noErr && hit == 1;
}

legacy::Screen::Answer Question::allow(const std::string& what, const legacy::Screen::Question& question)
{
    using Answer = legacy::Screen::Answer;
    Str255 title;
    Str255 text;

    MacFile::pstring(what, title);
    MacFile::pstring("Denied by itself after " + std::to_string(question.seconds) + " seconds.", text);

    static const ModalFilterUPP waits = NewModalFilterUPP(&Patience::filter);

    InitCursor(); // it was the watch

    const platinum::AlertButtons buttons =
    {
        false,
        false,
        UniversalProcPtr(waits),
        "\pAllow",
        "\pDeny",
        question.narrows ? "\pOnly See" : nullptr,
        CancelKeys::kCancel,
        0,
        0
    };

    short hit = 0;

    Patience::begin(question.seconds);

    const bool asked = platinum::StandardAlert(platinum::kCautionAlert, title, text, &buttons, &hit) == noErr;

    if (Patience::over())
    {
        return Answer::Silent;
    }

    constexpr short kOther = 3;

    return !asked || (hit != 1 && hit != kOther) ? Answer::Denied : hit == 1 ? Answer::Allowed : Answer::OnlySeeing;
}

bool Question::tell(const std::string& title, const std::string& text, int seconds, short kind)
{
    return hear(title, text, {}, seconds, kind) != legacy::Host::Heard::Nobody;
}

legacy::Host::Heard Question::hear(const std::string& title, const std::string& text, const std::string& yes,
                                   int seconds, short kind)
{
    using Heard = legacy::Host::Heard;
    const bool chooses = !yes.empty();
    Str255 first;

    MacFile::pstring(chooses ? yes : "OK", first);

    Str255 head;
    Str255 body;

    MacFile::pstring(title, head);
    MacFile::pstring(text, body);

    static const ModalFilterUPP waits = NewModalFilterUPP(&Patience::filter);

    InitCursor();

    const platinum::AlertButtons buttons =
    {
        false,
        false,
        UniversalProcPtr(waits),
        first,
        chooses ? "\pOK" : nullptr, // Return and Escape mean this one
        nullptr,
        chooses ? CancelKeys::kCancel : short(1),
        0,
        0
    };

    short hit = 0;

    Patience::begin(seconds);

    if (platinum::StandardAlert(kind, head, body, &buttons, &hit) != noErr || Patience::over())
    {
        return Heard::Nobody;
    }

    return chooses && hit == 1 ? Heard::Yes : Heard::Closed;
}

bool Question::ask(Action action, const legacy::Contents::Question& question, const Clock& now, std::string* answer)
{
    if (!question.line)
    {
        return confirm(question);
    }

    LineDialog dialog(question, question.note);
    for (;;)
    {
        *answer = dialog.typed();
        const std::string why = legacy::Contents::problem(action, *answer, now(), question.needed);

        dialog.problem(why);

        const short hit = dialog.next();

        if (hit == LineDialog::kCancel)
        {
            return false;
        }

        *answer = dialog.typed(); // once more: a time can pass meanwhile
        if (hit == LineDialog::kYes && legacy::Contents::problem(action, *answer, now(), question.needed).empty())
        {
            return true;
        }
    }
}

} // namespace updraft::macos9
