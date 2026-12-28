#include "updraft/mac_apps/CodeSign.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/Tool.h"

#include <algorithm>
#include <regex>
#include <vector>

namespace updraft::mac_apps
{

namespace
{

constexpr const char* kCodesign = "/usr/bin/codesign";
constexpr const char* kPkgutil = "/usr/sbin/pkgutil";

} // namespace

base::Process::Outcome CodeSign::ask(const char* tool, const std::vector<std::string>& args)
{
    base::Process::Options options;
    options.timeoutMs = 5 * 60 * 1000; // every file of a large application is read

    return Tool::ask(tool, args, options);
}

bool CodeSign::isPackage(const std::string& path)
{
    return base::Fs::readPrefix(path, 4).value_or("") == "xar!";
}

std::string CodeSign::wrongTeam(const std::string& found, const std::string& wanted)
{
    return "it is signed by team " + (found.empty() ? std::string("(unknown)") : found) + ", not the " + wanted +
           " the manifest names";
}

std::string CodeSign::byTeam(const std::string& path, const std::string& teamId)
{
    const auto plain = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    if (teamId.size() != 10 || !std::ranges::all_of(teamId, plain))
    {
        return "'" + teamId + "' is not a Team ID"; // it goes into a requirement below
    }

    if (isPackage(path))
    {
        return packageByTeam(path, teamId);
    }

    // The Team ID alone is only what the file says about itself: Apple's certificate has to say it, over unchanged
    // contents.
    const std::string why =
        codesign(path, "=anchor apple generic and certificate leaf[subject.OU] = \"" + teamId + "\"", "team");

    return why == "team" ? wrongTeam(teamIdFrom(ask(kCodesign, { "-dv", "--verbose=2", path }).output), teamId) : why;
}

std::string CodeSign::unchanged(const std::string& app)
{
    return codesign(app, {}, {});
}

std::string CodeSign::notarized(const std::string& app)
{
    return codesign(app, "=notarized", "it is not notarized by Apple, or that could not be checked");
}

std::optional<CodeSign::Signer> CodeSign::signer(const std::string& path)
{
    const std::string said = isPackage(path) ? ask(kPkgutil, { "--check-signature", path }).output
                                             : ask(kCodesign, { "-dv", "--verbose=2", path }).output;

    Signer signer
    {
        teamIdFrom(said),
        {}
    };

    if (signer.team.empty() || !byTeam(path, signer.team).empty())
    {
        return std::nullopt;
    }

    static const std::regex cert("Developer ID [A-Za-z ]+: ([^\\n]*) \\([A-Z0-9]{10}\\)");
    if (std::smatch match; std::regex_search(said, match, cert))
    {
        signer.name = base::Text::sanitizeUtf8(match[1].str());
    }

    return signer;
}

bool CodeSign::unsealed(const std::string& app)
{
    const auto answer = ask(kCodesign, { "-dv", "--verbose=2", app });

    if (!answer.started || answer.timedOut || answer.crashed)
    {
        return false;
    }

    return base::Text::contains(answer.output, answer.ok() ? "linker-signed" : "code object is not signed at all");
}

std::string CodeSign::seal(const std::string& app)
{
    base::Process::Options options;
    options.timeoutMs = 5 * 60 * 1000;

    return unsealed(app)
               ? Tool::run(kCodesign, { "--sign", "-", "--force", "--deep", app }, "it could not be sealed", options)
               : "it is signed already";
}

std::string CodeSign::teamIdFrom(const std::string& out)
{
    static const std::regex ident("TeamIdentifier=([A-Z0-9]{10})");
    static const std::regex cert("Developer ID [A-Za-z ]+: [^\\n]*\\(([A-Z0-9]{10})\\)");
    for (const std::regex* re : { &ident, &cert })
    {
        if (std::smatch match; std::regex_search(out, match, *re))
        {
            return match[1].str();
        }
    }

    return {};
}

std::string CodeSign::packageByTeam(const std::string& file, const std::string& teamId)
{
    const auto answer = ask(kPkgutil, { "--check-signature", file });

    if (!answer.started || answer.timedOut)
    {
        return "the signature check did not finish";
    }

    if (!answer.ok())
    {
        return "it is not validly signed";
    }

    const std::string team = teamIdFrom(answer.output);

    return team == teamId ? std::string() : wrongTeam(team, teamId);
}

std::string CodeSign::codesign(const std::string& path, const std::string& requirement, const std::string& unmet)
{
    constexpr int kUnmet = 3; // validly signed, but not what was asked for
    std::vector<std::string> args{ "--verify", "--deep", "--strict" };

    if (!requirement.empty())
    {
        args.insert(args.end(), { "-R", requirement });
    }

    if (requirement == "=notarized")
    {
        args.push_back("--check-notarization");
    }

    args.push_back(path);

    const auto answer = ask(kCodesign, args);

    if (!answer.started || answer.timedOut)
    {
        return "the signature check did not finish";
    }

    if (!answer.crashed && answer.exitCode == kUnmet)
    {
        return unmet;
    }

    return answer.ok() ? std::string() : "it is not validly signed, or it was changed after it was signed";
}

} // namespace updraft::mac_apps
