#include "CodeSign.h"

#include "MacOSXHost.h"
#include "updraft/legacy/Files.h"

#include <algorithm>
#include <cstdio>

#include <sys/utsname.h>
#include <unistd.h>

namespace updraft::macosx
{

namespace
{

constexpr const char* kCodesign = "/usr/bin/codesign";
constexpr const char* kPkgutil = "/usr/sbin/pkgutil";
constexpr int kPatience = 5 * 60; // every file of a large application is read

bool atLeast(int major, int minor) // Darwin's version: 11 is Mac OS X 10.7
{
    utsname otherUtsname;
    int a = 0;
    int b = 0;

    return uname(&otherUtsname) == 0 && std::sscanf(otherUtsname.release, "%d.%d", &a, &b) == 2 &&
           (a > major || (a == major && b >= minor));
}

} // namespace

bool CodeSign::isTeam(const std::string& team)
{
    const auto matches = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    return team.size() == 10 && std::all_of(team.begin(), team.end(), matches);
}

bool CodeSign::readsPackages()
{
    return atLeast(11, 0) && access(kPkgutil, X_OK) == 0;
}

bool CodeSign::readsApplications()
{
    return atLeast(13, 4) && access(kCodesign, X_OK) == 0;
}

std::string CodeSign::package(const std::string& file, const std::string& team)
{
    MacOSXHost host;
    const std::string folder = file.substr(0, file.rfind('/'));
    const std::string said = file + ".signer";
    const legacy::RunResult result = MacOSXHost::execute(
        { "/bin/sh", "-c", "/usr/sbin/pkgutil --check-signature \"$0\" > \"$1\" 2>/dev/null", file, said }, folder,
        kPatience);
    std::string why;
    const std::string answer = legacy::Files::read(host, said, 64 * 1024, &why).value_or("");

    host.remove(said);

    if (result.end != legacy::RunResult::End::Exited)
    {
        return "The signature check did not finish";
    }

    if (result.exitCode != 0)
    {
        return "It is not validly signed";
    }

    // The first certificate is the signer's: "1. Developer ID Installer: Name (TEAM)".
    // Only below that line: the package's own name stands above it.
    const std::size_t chain = answer.find("Certificate Chain:");
    const std::size_t at = chain == std::string::npos ? chain : answer.find("1. ", chain);
    const std::size_t end = answer.find('\n', at);
    const std::string name = at == std::string::npos ? std::string() : answer.substr(at + 3, end - at - 3);

    return name.starts_with("Developer ID Installer: ") && name.ends_with(" (" + team + ")")
               ? std::string()
               : "It is signed by " + (name.empty() ? "somebody unknown" : name) + ", not by team " + team;
}

std::string CodeSign::application(const std::string& path, const std::string& team)
{
    if (!isTeam(team) || !readsApplications())
    {
        return "The vendor's signature cannot be checked here";
    }

    constexpr int kUnmet = 3; // validly signed, but not what was asked for
    const std::string by = "=anchor apple generic and certificate leaf[subject.OU] = \"" + team + "\"";
    const legacy::RunResult result =
        MacOSXHost::execute({ kCodesign, "--verify", "--deep", "--strict", "-R", by, path }, "/", kPatience);

    if (result.end != legacy::RunResult::End::Exited)
    {
        return "The signature check did not finish";
    }

    if (result.exitCode == kUnmet)
    {
        return "It is not signed by team " + team;
    }

    return result.exitCode == 0 ? std::string() : "It is not validly signed, or it was changed after it was signed";
}

} // namespace updraft::macosx
