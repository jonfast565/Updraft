#include "LineDialog.h"

#include "MacFile.h"
#include "MacSystem.h"
#include "Question.h"

#include <Dialogs.h>

namespace updraft::macos9
{

LineDialog::LineDialog(const legacy::Contents::Question& q, bool lines)
    : m_dialog(GetNewDialog(lines ? 131 : 129, nullptr, WindowPtr(-1)))
{
    Str255 title;

    MacFile::pstring(q.button, title);
    SetControlTitle(ControlHandle(item(kYes)), title);
    set(kText, q.text);
    set(kLine, q.answer);
    SelectDialogItemText(m_dialog, kLine, 0, 32767);

    if (!MacSystem::before7())
    {
        // Return presses the first button on System 6, too
        SetDialogDefaultItem(m_dialog, kYes);
        SetDialogCancelItem(m_dialog, kCancel);
    }

    ShowWindow(m_dialog);
}

void LineDialog::problem(const std::string& why)
{
    if (why != m_said)
    {
        set(kProblem, why);
    }

    m_said = why;
    HiliteControl(ControlHandle(item(kYes)), why.empty() ? 0 : 255);
}

} // namespace updraft::macos9
