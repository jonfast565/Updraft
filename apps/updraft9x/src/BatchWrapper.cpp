#include "BatchWrapper.h"

#include <algorithm>

namespace updraft::win9x
{

std::string BatchWrapper::refusal(const std::vector<std::string>& args)
{
    // COMMAND.COM has no way to quote these and splits at the last four; those in the middle mean something to cmd.exe
    static const std::string kSpecial = "%<>|\"&^()! ,;=";
    for (const std::string& a : args)
    {
        if (a.empty() || a.find_first_of(kSpecial) != std::string::npos)
        {
            return "A script's arguments cannot be empty or contain spaces or % < > | \" & ^ ( ) ! , ; =";
        }
    }

    return {};
}

std::string BatchWrapper::text(const std::string& script, const std::vector<std::string>& args,
                               const std::string& result)
{
    std::string call = "call " + script;

    for (const std::string& a : args)
    {
        call += " " + a;
    }

    if (call.size() > kMaxLine)
    {
        return {};
    }

    std::string out = "@echo off\r\nset UPDRAFT=\r\n" + call + "\r\n";
    // "if errorlevel 5" is true for 5 and above: the last one that is true is the code
    std::string line;
    const auto flush = [&]
    {
        if (!line.empty())
        {
            out += "for %%e in (" + line + ") do if errorlevel %%e set UPDRAFT=%%e\r\n";
        }

        line.clear();
    };

    for (int code = 0; code <= 255; ++code)
    {
        if (line.size() > 60)
        {
            flush();
        }

        line += (line.empty() ? "" : " ") + std::to_string(code);
    }

    flush();
    return out + "echo %UPDRAFT% > " + result + "\r\n";
}

std::string BatchWrapper::printingTo(const std::string& commandCom, const std::string& wrapper,
                                     const std::string& output)
{
    const std::string line = commandCom + " /E:4096 /C " + wrapper + " > " + output;
    return line.size() > kMaxLine ? std::string() : "@echo off\r\n" + line + "\r\n";
}

std::optional<int> BatchWrapper::exitCode(const std::string& resultFile)
{
    const std::string digits = resultFile.substr(0, resultFile.find_first_of(" \r\n"));

    if (digits.empty() || digits.size() > 3 ||
        !std::all_of(digits.begin(), digits.end(),
                     [](char c)
                     {
                         return c >= '0' && c <= '9';
                     }))
    {
        return std::nullopt;
    }

    const int code = std::stoi(digits);
    return code <= 255 ? std::optional<int>(code) : std::nullopt;
}

} // namespace updraft::win9x
