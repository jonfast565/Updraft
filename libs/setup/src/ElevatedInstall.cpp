#include "updraft/setup/ElevatedInstall.h"

#include "updraft/base/Elevated.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::setup
{

using base::Text;

bool ElevatedInstall::isNeeded(const SetupSession& session)
{
#ifdef __linux__
    const auto isOwnPage = [](const uds::PageIR& page)
    {
        return page.type == "custom";
    };

    const auto& pages = session.program().pages;

    return session.needsElevation() && !session.options().dryRun && session.options().sandbox.empty() &&
           !session.activation().enabled() && std::ranges::none_of(pages, isOwnPage);
#else
    (void)session;
    return false;
#endif
}

std::vector<std::string> ElevatedInstall::arguments(const SetupSession& session)
{
    const SetupOptions& o = session.options();
    std::vector<std::string> args{ "/S", "--elevated" };

    const auto add = [&](const char* flag, const std::string& value)
    {
        if (!value.empty())
        {
            args.insert(args.end(), { flag, value });
        }
    };

    if (o.uninstall)
    {
        add("--uninstall", o.uninstallDir);
        return args;
    }

    add("--package", o.package);
    add("--signature", o.signatureFile);
    add("--root", o.root);
    add("--sha256", session.packageSha256());
    add("--lang", o.language);
    add("--log", o.logFile);

    if (session.maintaining())
    {
        add(session.mode() == "modify" ? "--modify" : "--repair", session.installDir());
    }
    else
    {
        add("--dir", session.installDir());
    }

    add("--sections", Text::join(session.selectedSections(), ","));
    return args;
}

uds::RunResult ElevatedInstall::resultOf(int exitCode, const std::string& output)
{
    uds::RunResult result;
    result.ok = exitCode == 0;
    result.cancelled = exitCode == 2;

    for (const std::string& line : Text::split(output, '\n'))
    {
        constexpr std::string_view kWarning = "warning: ";
        constexpr std::string_view kError = "updraft-setup: ";
        if (line.starts_with(kWarning))
        {
            result.warnings.push_back(line.substr(kWarning.size()));
        }
        else if (!result.ok && line.starts_with(kError) && !line.starts_with("updraft-setup: warning"))
        {
            result.error = line.substr(kError.size());
        }
    }

    if (!result.ok && result.error.empty())
    {
        result.error = "setup ended with " + std::to_string(exitCode);
    }

    return result;
}

uds::RunResult ElevatedInstall::run(const SetupSession& session, uds::Host* host)
{
    host->detail("Asking for an administrator");

    const auto ran = base::Elevated::run(base::Process::executablePath(), arguments(session));

    if (!ran.ran)
    {
        uds::RunResult result;
        result.error =
            ran.denied ? "administrator rights were denied" : "administrator rights are required: " + ran.why;

        return result;
    }

    return resultOf(ran.exitCode, ran.output);
}

} // namespace updraft::setup
