// Where the programs that run scripts are. Apart from the table (ScriptLanguages.cpp), which the clients for old
// systems use too: they have no std::filesystem and find theirs by themselves.
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"

#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <filesystem>

namespace updraft::fleet
{

using base::Text;
using Def = ScriptLanguageDef;

namespace
{

// The newest folder in `parent` whose name starts with `prefix`: "Python313" is newer than "Python39".
std::string newestFolder(const std::string& parent, const std::string& prefix)
{
    std::string best;

    std::error_code ec;
    for (std::filesystem::directory_iterator it(base::Fs::path(parent), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = base::Fs::utf8(it->path().filename());

        if (name.compare(0, prefix.size(), prefix) != 0)
        {
            continue;
        }

        if (name.size() > best.size() || (name.size() == best.size() && name > best))
        {
            best = name;
        }
    }

    return best.empty() ? std::string() : parent + "/" + best;
}

} // namespace

std::string ScriptLanguages::systemPath(const std::string& os)
{
    if (os != "windows")
    {
        return "/usr/bin:/bin:/usr/sbin:/sbin";
    }

    const std::string root = base::Environment::system().value("SystemRoot");

    return root + "\\System32;" + root + ";" + root + "\\System32\\Wbem;" + root +
           "\\System32\\WindowsPowerShell\\v1.0";
}

std::vector<std::string> ScriptLanguages::folders(const Def& def, const std::string& os)
{
    const bool windows = os == "windows";
    std::vector<std::string> out = Text::split(systemPath(os), windows ? ';' : ':');

    if (!windows)
    {
        for (const char* d : { "/usr/local/bin", "/opt/homebrew/bin" })
        {
            out.push_back(d);
        }

        return out;
    }

    for (const Def::Place& p : def.windowsPlaces)
    {
        const std::string root = base::Environment::system().value(p.variable);

        if (root.empty())
        {
            continue;
        }

        const bool newest = !p.sub.empty() && p.sub.back() == '*';

        out.push_back(newest ? newestFolder(root, p.sub.substr(0, p.sub.size() - 1)) : root + "/" + p.sub);
    }

    return out;
}

std::string ScriptLanguages::locate(std::string_view id, const std::string& os)
{
    const Def* definition = find(id);

    if (!definition || !definition->runsOn(os))
    {
        return {};
    }

    const bool windows = os == "windows";
    const std::string exe =
        windows ? (definition->windowsProgram.empty() ? definition->program : definition->windowsProgram) + ".exe"
                : definition->program;
    for (const std::string& dir : folders(*definition, os))
    {
        if (dir.empty())
        {
            continue;
        }

        const std::string candidate = base::Fs::utf8(base::Fs::path(dir) / exe);
        if (!base::Process::findExecutable(candidate).empty())
        {
            return candidate;
        }
    }

    return {};
}

std::vector<std::string> ScriptLanguages::commandLine(std::string_view id, const std::string& file,
                                                      const std::string& os)
{
    const std::string program = locate(id, os);

    if (program.empty())
    {
        return {};
    }

    std::vector<std::string> line{ program };
    const Def* definition = find(id);

    line.insert(line.end(), definition->before.begin(), definition->before.end());
    line.push_back(file);
    return line;
}

} // namespace updraft::fleet
