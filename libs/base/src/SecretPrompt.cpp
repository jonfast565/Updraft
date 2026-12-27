#include "updraft/base/SecretPrompt.h"

#include "EchoOff.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Secret.h"
#include "updraft/base/Text.h"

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

std::optional<std::string> SecretPrompt::line(std::string* why)
{
    std::string text;

    if (!std::getline(std::cin, text))
    {
        *why = "no password was given";
        return std::nullopt;
    }

    if (!text.empty() && text.back() == '\r')
    {
        text.pop_back();
    }

    return text;
}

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
    auto currentLine = line(why);
    std::cerr << "\n";
    return currentLine;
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
