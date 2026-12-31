#include "updraft/os_packages/Pkgman.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/rule_lang/Packages.h"

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

Argv Pkgman::install(const Refs& refs, bool) const
{
    return with({ "pkgman", "install", "-y" }, refs);
}

Argv Pkgman::remove(const Refs& refs) const
{
    return withNames({ "pkgman", "uninstall", "-y" }, refs);
}

Argv Pkgman::refresh() const
{
    return { "pkgman", "refresh" };
}

Argv Pkgman::upgrade(const Refs& refs) const
{
    return with({ "pkgman", "update", "-y" }, refs);
}

Argv Pkgman::query(const std::string& name) const
{
    return { "pkgman", "search", "-i", "-D", "-s", "name", name };
}

// Rows of "<system>    bash  5.3.015-1  x86_64" below a heading, or "No matching packages found."
std::optional<std::string> Pkgman::versionFrom(const std::string& output, int exitCode, const std::string& name) const
{
    const std::string out = Text::trimmed(output);

    if (exitCode != 0 || out.starts_with("No matching packages"))
    {
        return std::string();
    }

    if (!out.starts_with("Repository "))
    {
        return std::nullopt;
    }

    for (const std::string& line : Text::split(out, '\n'))
    {
        const Argv words = base::Process::splitCommand(line);
        if (words.size() == 4 && words[0] == "<system>" && words[1] == name)
        {
            return words[2];
        }
    }

    return std::string();
}

Argv Pkgman::removalPreview(const std::vector<std::string>& installed) const
{
    Argv argv = { "pkgman", "uninstall" }; // without -y, so that it asks

    argv.insert(argv.end(), installed.begin(), installed.end());
    return argv;
}

// "q" is for its other question, how to solve a conflict, which takes no "no". At the end of its input it would ask
// again without end.
std::string Pkgman::previewAnswer() const
{
    return "no\nq\n";
}

// Between "The following changes will be made:" and its question "    uninstall package jq-1.8.1-1" for each. Another
// kind of change, or none, is not the removal that was asked for.
std::optional<PackageManager::Names> Pkgman::goes(const std::string& output, const std::string&) const
{
    static const std::string gone = "    uninstall package ";
    const auto lines = Text::split(output, '\n');
    Names all;

    if (lines.size() < 4 || lines[0] != "The following changes will be made:" || lines[1] != "  in system:" ||
        !lines.back().starts_with("Continue? [yes/no]"))
    {
        return std::nullopt;
    }

    for (std::size_t i = 2; i + 1 < lines.size(); ++i)
    {
        // no name of a package has a hyphen there: the version starts after the first
        const auto hyphen = lines[i].find('-');
        const std::string name = lines[i].starts_with(gone) && hyphen != std::string::npos && hyphen > gone.size()
                                     ? lines[i].substr(gone.size(), hyphen - gone.size())
                                     : std::string();

        if (!fleet::Packages::validName(name))
        {
            return std::nullopt;
        }

        all.insert(name);
    }

    return all;
}

} // namespace updraft::os_packages
