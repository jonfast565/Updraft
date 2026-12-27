#include "updraft/base/SecretPrompt.h"
#include "updraft/base/Text.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"

#include <iostream>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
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

std::optional<std::string> line(std::string* why)
{
    std::string s;

    if (!std::getline(std::cin, s))
    {
        *why = "no password was given";
        return std::nullopt;
    }

    if (!s.empty() && s.back() == '\r')
    {
        s.pop_back();
    }

    return s;
}

} // namespace

bool SecretPrompt::interactive()
{
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

std::optional<std::string> SecretPrompt::read(const std::string& prompt, std::string* why)
{
    if (!interactive())
    {
        return line(why);
    }

    const EchoOff quiet;
    if (!quiet.ok())
    {
        *why = "cannot turn off the terminal's echo; pipe the password in instead";
        return std::nullopt;
    }

    std::cerr << prompt << ": " << std::flush;
    auto s = line(why);
    std::cerr << "\n";
    return s;
}

std::optional<std::string> SecretPrompt::readNew(const std::string& prompt, std::string* why)
{
    auto first = read(prompt, why);

    if (!first || !interactive())
    {
        return first;
    }

    const auto again = read(prompt + " again", why);

    if (!again)
    {
        return std::nullopt;
    }

    if (Secret::equal(*first, *again))
    {
        return first;
    }

    *why = "the two passwords are not the same";
    return std::nullopt;
}

std::optional<std::string> SecretPrompt::fromFile(const std::string& path, std::string* why)
{
    constexpr std::size_t kMost = 4096;
    std::string text;

    if (path == "-")
    {
        if (!std::getline(std::cin, text))
        {
            if (why)
            {
                *why = "there is nothing on standard input";
            }

            return std::nullopt;
        }
    }
    else
    {
        auto read = Fs::readFile(path, kMost, why);

        if (!read)
        {
            return std::nullopt;
        }

        text = std::move(*read);
    }

    std::string secret(Text::trimmed(text));
    Secret::wipe(text);

    if (!secret.empty() && secret.size() <= kMost && secret.find_first_of("\r\n") == std::string::npos)
    {
        return secret;
    }

    if (why)
    {
        *why = secret.empty() ? "it is empty" : "it must hold one line";
    }

    Secret::wipe(secret);
    return std::nullopt;
}

} // namespace updraft::base
