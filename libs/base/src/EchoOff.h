// +--------------------------------------------------------------------------------------------------+
// | File:        EchoOff.h                                                                           |
// | Description: The terminal's echo off for as long as this lives.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace updraft::base
{

// The terminal's echo off for as long as this lives.
class EchoOff
{
public:
#ifdef _WIN32
    EchoOff()
        : m_in(GetStdHandle(STD_INPUT_HANDLE))
    {
        m_ok = GetConsoleMode(m_in, &m_old) &&
               SetConsoleMode(m_in, (m_old & ~DWORD(ENABLE_ECHO_INPUT)) | ENABLE_LINE_INPUT);
    }

    ~EchoOff()
    {
        if (m_ok)
        {
            SetConsoleMode(m_in, m_old);
        }
    }

private:
    HANDLE m_in;
    DWORD m_old = 0;
#else
    EchoOff()
    {
        if (tcgetattr(STDIN_FILENO, &m_old) != 0)
        {
            return;
        }

        termios quiet = m_old;
        quiet.c_lflag &= ~tcflag_t(ECHO);

        m_ok = tcsetattr(STDIN_FILENO, TCSAFLUSH, &quiet) == 0;
    }

    ~EchoOff()
    {
        if (m_ok)
        {
            tcsetattr(STDIN_FILENO, TCSAFLUSH, &m_old);
        }
    }

private:
    termios m_old{};
#endif
public:
    bool ok() const { return m_ok; }

private:
    bool m_ok = false;
};

} // namespace updraft::base
