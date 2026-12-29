#include "MainClient.h"

#include "AdminFolder.h"
#include "NtService.h"
#include "NtSystem.h"
#include "TakeOver.h"
#include "Win9xHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/MsiSteps.h"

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

    if (words.size() > 1 && legacy::Cli::takesOver(words[0]))
    {
        return takeOver(words);
    }

    if (win9x::NtService::there() && !words.empty() &&
        (words[0] == legacy::MsiSteps::kIn || words[0] == legacy::MsiSteps::kOut))
    {
        return msiStep(words);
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

int MainClient::msiStep(const Words& words)
{
    const std::string folder = win9x::Win9xHost::programFolder();
    win9x::Win9xHost host;

    if (words[0] == legacy::MsiSteps::kOut)
    {
        legacy::MsiSteps::out(host, folder);
        return legacy::Cli::Ok;
    }

    if (words.size() != 3)
    {
        return end("The .msi does this by itself", legacy::Cli::Usage);
    }

    std::string why;

    // the files as well: they came before the folder was closed, and Power Users may write into Program Files
    for (const char* file : { "", "\\updraftnt.exe", "\\Updraft.exe", "\\roots.pem" })
    {
        why = why.empty() ? win9x::AdminFolder::protect(folder + file) : why;
    }

    return ended(why.empty() ? legacy::MsiSteps::in(host, folder, words[1], words[2]) : why);
}

int MainClient::in(const std::string& folder, const Words& words, int patience)
{
    if (const std::string why = win9x::Win9xHost::distrust(folder); !why.empty())
    {
        return end(why, legacy::Cli::Exposed);
    }

    const win9x::ClientLock lock(patience);
    if (!lock)
    {
        return end("Updraft is already running", legacy::Cli::Busy);
    }

    win9x::TakeOver::clear(folder);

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
