#include "Tools.h"

#include "PackageScript.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

std::vector<std::string> Tools::rpathsOf(const std::string& binary)
{
    std::string text;

    if (!Tools::run("/usr/bin/otool", { "-l", binary }, &text))
    {
        return {};
    }

    std::vector<std::string> dirs;

    for (const std::string& raw : base::Text::split(text, '\n'))
    {
        const std::string line = base::Text::trimmed(raw); // "path /x/y (offset 12)"
        const std::size_t at = line.rfind(" (offset ");

        if (line.rfind("path ", 0) != 0 || at == std::string::npos || at <= 5 || line.back() != ')')
        {
            continue;
        }

        const std::string digits = line.substr(at + 9, line.size() - at - 10);
        if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        const std::string part = line.substr(5, at - 5);
        if (part.front() != '@' && Tools::isDir(part))
        {
            dirs.push_back(part);
        }
    }

    return dirs;
}

std::string Tools::clean(const std::string& path)
{
    std::error_code ec;
    std::string utf8 = base::Fs::utf8(fs::absolute(base::Fs::path(path), ec).lexically_normal());

    while (utf8.size() > 1 && utf8.back() == '/')
    {
        utf8.pop_back();
    }

    return utf8;
}

bool Tools::run(const std::string& program, const std::vector<std::string>& argv, std::string* output)
{
    const base::Process::Outcome outcome = base::Process::run(program, argv);

    if (!outcome.started)
    {
        return fail(outcome.error), false;
    }

    if (outcome.timedOut)
    {
        return fail(program + " did not finish"), false;
    }

    if (output)
    {
        *output = outcome.output;
    }

    if (outcome.ok())
    {
        return true;
    }

    std::cerr << "error: " << fileName(program) << " failed ("
              << (outcome.crashed ? std::string("crashed") : "exit " + std::to_string(outcome.exitCode)) << "):\n"
              << outcome.output << "\n";
    return false;
}

bool Tools::runSignCmd(const std::string& cmd, const std::string& file)
{
    std::vector<std::string> argv = base::Process::splitCommand(cmd);
    bool usesFile = false;

    for (std::string& a : argv)
    {
        if (base::Text::contains(a, "{file}"))
        {
            a = base::Text::replaceAll(a, "{file}", file);
            usesFile = true;
        }
    }

    if (argv.empty() || !usesFile)
    {
        return fail("--sign-cmd must name the file with {file}"), false;
    }

    const std::string program = argv.front();

    argv.erase(argv.begin());
    return run(program, argv);
}

bool Tools::parse(base::CommandLine& p, const std::vector<std::string>& args)
{
    p.positionals(0, 64, "INPUT");

    std::string why;
    if (!p.parse(args, &why))
    {
        return usage(why), false;
    }

    if (p.positional().size() != 1)
    {
        return usage("expected 1 argument(s)"), false;
    }

    if (!p.isSet("output"))
    {
        return usage("-o is required"), false;
    }

    return true;
}

std::optional<PackageScript> Tools::readPackage(const std::string& pkgPath, const std::string& workDir)
{
    std::string why;
    auto script = PackageScript::read(pkgPath, workDir, &why);

    if (!script)
    {
        fail(why);
    }

    return script;
}
