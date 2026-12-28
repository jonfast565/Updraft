// +--------------------------------------------------------------------------------------------------+
// | File:        CancelKeys.h                                                                        |
// | Description: On a classic Mac, a dialog filter that lets the keyboard press the Cancel button.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <Files.h>
#include <Dialogs.h>
#include <Events.h>
#include <Windows.h>

namespace updraft::macos9
{

class CancelKeys
{
public:
    static constexpr short kCancel = 2;

    static pascal Boolean filter(DialogPtr, EventRecord* e, short* item)
    {
        constexpr char kEscape = 0x1b;
        constexpr char kReturn = 0x0d;
        constexpr char kEnter = 0x03;
        const char c = char(e->message & charCodeMask);
        if ((e->what != keyDown && e->what != autoKey) || (c != kEscape && c != kReturn && c != kEnter))
        {
            return false;
        }

        *item = kCancel;

        return true;
    }
};

} // namespace updraft::macos9
