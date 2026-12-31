// +--------------------------------------------------------------------------------------------------+
// | File:        Notepad.h                                                                           |
// | Description: The window of a Notepad this test started, and what stands in it.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"

#include <windows.h>
#include <string>

namespace updraft
{

// The window of a Notepad this test started, and what stands in it.
class Notepad
{
public:
    Notepad();

    ~Notepad()
    {
        write(L"");
        PostMessageW(m_window, WM_CLOSE, 0, 0);
    }

    Notepad(const Notepad&) = delete;
    Notepad& operator=(const Notepad&) = delete;

    bool ready() const { return m_ready; }

    void write(const wchar_t* text) const { SendMessageW(m_text, WM_SETTEXT, 0, LPARAM(text)); }

    std::string read() const
    {
        std::u16string text(std::size_t(SendMessageW(m_text, WM_GETTEXTLENGTH, 0, 0)) + 1, u'\0');

        text.resize(std::size_t(SendMessageW(m_text, WM_GETTEXT, text.size(), LPARAM(text.data()))));
        return base::Text::fromUtf16(text);
    }

    std::string state() const
    {
        return std::string(m_window ? "" : "no window, ") + (m_text ? "" : "no text field, ") +
               "in front: " + kindOf(GetForegroundWindow());
    }

private:
    // Whatever started this test may have a window of its own there. Windows lets only a program that just had input
    // put another one in front, so it gets a key that does nothing.
    void bringForward() const;

    static std::string kindOf(HWND window)
    {
        char name[64] = {};

        GetClassNameA(window, name, 64);
        return name;
    }

    static BOOL CALLBACK look(HWND child, LPARAM self)
    {
        const std::string kind = kindOf(child);
        if (kind != "RichEditD2DPT" && kind != "Edit")
        {
            return TRUE;
        }

        reinterpret_cast<Notepad*>(self)->m_text = child;
        return FALSE;
    }

    HWND m_window = nullptr;
    HWND m_text = nullptr;
    bool m_ready = false;
};

} // namespace updraft
