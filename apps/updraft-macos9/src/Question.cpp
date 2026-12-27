#include "Question.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "Platinum.h"
#include "updraft/base/Text.h"

#include <Dialogs.h>

namespace updraft::macos9
{

namespace
{

// The dialog of 'DLOG' 129, or 131 with room for some lines.
class LineDialog
{
public:
    enum : short
    {
        kYes = 1,
        kCancel = 2,
        kText = 3,
        kLine = 4,
        kProblem = 5
    };

    explicit LineDialog(const legacy::Contents::Question& q, bool lines)
        : m_dialog(GetNewDialog(lines ? 131 : 129, nullptr, WindowPtr(-1)))
    {
        Str255 title;
        MacFile::pstring(q.button, title);
        SetControlTitle(ControlHandle(item(kYes)), title);
        set(kText, q.text);
        set(kLine, q.answer);
        SelectDialogItemText(m_dialog, kLine, 0, 32767);

        if (!MacSystem::before7())
        { // Return presses the first button on System 6, too
            SetDialogDefaultItem(m_dialog, kYes);
            SetDialogCancelItem(m_dialog, kCancel);
        }

        ShowWindow(m_dialog);
    }

    ~LineDialog() { DisposeDialog(m_dialog); }

    LineDialog(const LineDialog&) = delete;
    LineDialog& operator=(const LineDialog&) = delete;

    short next() const // the item something was done with
    {
        short hit = 0;
        ModalDialog(nullptr, &hit);
        return hit;
    }

    std::string typed() const
    {
        Str255 text;
        GetDialogItemText(item(kLine), text);
        return base::Text::trimmed(MacFile::text(text));
    }

    void problem(const std::string& why)
    {
        if (why != m_said)
        {
            set(kProblem, why);
        }

        m_said = why;
        HiliteControl(ControlHandle(item(kYes)), why.empty() ? 0 : 255);
    }

private:
    Handle item(short number) const // every item is a control: 'dlgx' 129 and 131
    {
        ControlHandle control = nullptr;
        platinum::GetDialogItemAsControl(m_dialog, number, &control);
        return Handle(control);
    }

    void set(short number, const std::string& s) const
    {
        Str255 text;
        MacFile::pstring(s, text);
        SetDialogItemText(item(number), text);
    }

    DialogPtr m_dialog;
    std::string m_said;
};

class CancelKeys
{
public:
    static constexpr short kCancel = 2;

    static pascal Boolean filter(DialogPtr, EventRecord* e, short* item)
    {
        constexpr char kEscape = 0x1b, kReturn = 0x0d, kEnter = 0x03;
        const char c = char(e->message & charCodeMask);
        if ((e->what != keyDown && e->what != autoKey) || (c != kEscape && c != kReturn && c != kEnter))
        {
            return false;
        }

        *item = kCancel;
        return true;
    }
};

// The same, and nobody has to be there.
class Patience
{
public:
    static void begin(int seconds)
    {
        s_until = TickCount() + unsigned(seconds) * 60;
        s_over = false;
    }

    static bool over() { return s_over; }

    static pascal Boolean filter(DialogPtr dialog, EventRecord* e, short* item)
    {
        s_over = TickCount() > s_until;

        if (s_over)
        {
            *item = CancelKeys::kCancel;
        }

        return s_over || CancelKeys::filter(dialog, e, item);
    }

private:
    static inline unsigned long s_until = 0;
    static inline bool s_over = false;
};

} // namespace

bool Question::confirm(const legacy::Contents::Question& question)
{
    Str255 title, text, yes, no;
    MacFile::pstring(question.title, title);
    MacFile::pstring(question.text, text);
    MacFile::pstring(question.button, yes);
    MacFile::pstring("Cancel", no);

    // Return cancels. The system refuses one button for both keys (paramErr), and with a filter it leaves Return to it, so both are ours.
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

legacy::Screen::Answer Question::allow(const std::string& what, int seconds)
{
    using Answer = legacy::Screen::Answer;
    Str255 title, text;
    MacFile::pstring(what, title);
    MacFile::pstring("Denied by itself after " + std::to_string(seconds) + " seconds.", text);
    static const ModalFilterUPP waits = NewModalFilterUPP(&Patience::filter);
    InitCursor(); // it was the watch

    const platinum::AlertButtons buttons =
    {
        false,
        false,
        UniversalProcPtr(waits),
        "\pAllow",
        "\pDeny",
        nullptr,
        CancelKeys::kCancel,
        0,
        0
    };

    short hit = 0;
    Patience::begin(seconds);
    const bool asked = platinum::StandardAlert(platinum::kCautionAlert, title, text, &buttons, &hit) == noErr;

    if (Patience::over())
    {
        return Answer::Silent;
    }

    return asked && hit == 1 ? Answer::Allowed : Answer::Denied;
}

bool Question::tell(const std::string& title, const std::string& text, int seconds)
{
    Str255 head, body;
    MacFile::pstring(title, head);
    MacFile::pstring(text, body);
    static const ModalFilterUPP waits = NewModalFilterUPP(&Patience::filter);
    InitCursor();

    const platinum::AlertButtons buttons =
    {
        false,
        false,
        UniversalProcPtr(waits),
        "\pOK",
        nullptr,
        nullptr,
        1,
        0,
        0
    };

    short hit = 0;
    Patience::begin(seconds);
    return platinum::StandardAlert(platinum::kNoteAlert, head, body, &buttons, &hit) == noErr && !Patience::over();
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
