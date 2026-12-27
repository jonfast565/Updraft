#include "MainClient.h"

#include "NtService.h"
#include "NtSystem.h"
#include "TakeOver.h"
#include "Win9xHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"

#include <cstdio>
#include <string>
#include <windows.h>

using namespace updraft;

int MainClient::start(const Words& words)
{
    if (const std::string why = win9x::NtSystem::wrongProgram(); !why.empty())
    {
        return end(why, legacy::Cli::Failed);
    }

    int code = 0;
    if (legacy::Cli::answersVersion(words, &code))
    {
        return code;
    }

    if (words.size() == 2 && words[0] == "take-over")
    {
        return takeOver(words);
    }

    const std::string verb = words.size() == 1 ? words[0] : std::string();

    if (win9x::NtService::there() && verb == "service")
    {
        const auto core = []
        {
            once({ "check" });
        };

        return ended(win9x::NtService::serve(core));
    }

    if (win9x::NtService::there() && verb == "service-remove")
    {
        return ended(win9x::NtService::remove());
    }

    if (win9x::NtService::there() && verb == "service-restart")
    {
        return ended(win9x::NtService::restart());
    }

    if (const std::string why = win9x::Win9xHost::distrust(win9x::Win9xHost::programFolder()); !why.empty())
    {
        return end(why, legacy::Cli::Exposed);
    }

    if (win9x::NtService::there() && verb == "service-install")
    {
        return ended(win9x::NtService::install());
    }

    return once(words);
}

int MainClient::takeOver(const Words& words)
{
    const std::string folder = win9x::TakeOver::folder();

    if (folder.empty())
    {
        return end("Updraft does this by itself", legacy::Cli::Usage);
    }

    constexpr int kPatience = 60; // seconds, for the old client to end
    const win9x::TakeOver::Window window(folder);
    return in(folder, words, kPatience);
}

int MainClient::in(const std::string& folder, const Words& words, int patience)
{
    if (const std::string why = win9x::Win9xHost::distrust(folder); !why.empty())
    {
        return end(why, legacy::Cli::Exposed);
    }

    const Lock lock(patience);
    if (!lock)
    {
        return end("Updraft is already running", legacy::Cli::Busy);
    }

    win9x::Win9xHost host;
    legacy::Cli cli(host, folder);
    const int code = cli.run(words);
    std::fputs(cli.output().c_str(), stdout);
    std::string why;

    if (code == legacy::Cli::Usage || legacy::Files::write(host, folder + "\\status.ini", cli.view().ini(), &why))
    {
        return code;
    }

    return end(why, legacy::Cli::NoAccess);
}
