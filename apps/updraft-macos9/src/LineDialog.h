// +--------------------------------------------------------------------------------------------------+
// | File:        LineDialog.h                                                                        |
// | Description: The dialog of 'DLOG' 129, or 131 with room for some lines.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacFile.h"
#include "Platinum.h"
#include "Question.h"
#include "updraft/base/Text.h"

#include <Dialogs.h>

namespace updraft::macos9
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

    explicit LineDialog(const legacy::Contents::Question& q, bool lines);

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

    void problem(const std::string& why);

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

} // namespace updraft::macos9
