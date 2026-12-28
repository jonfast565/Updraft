#include "updraft/fleet_setup/ServerUnit.h"

#include "updraft/base/Plist.h"
#include "updraft/base/Text.h"
#include "updraft/fleet_setup/ServerService.h"

#include <algorithm>
#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::fleet_setup
{

using base::Plist;
using base::Text;

std::string ServerUnit::launchd(const ServerService::Spec& s)
{
    return Plist(Plist::Dict
    {
        { "Label", kLaunchd },
        { "ProgramArguments", Plist::strings({ s.program, "--config", s.config }) },
        { "RunAtLoad", Plist::boolean(true) },
        { "KeepAlive", Plist::boolean(true) },
        { "Umask", Plist::integer(63) }, // 0077: its log and data are for this person only
        { "StandardOutPath", s.log },
        { "StandardErrorPath", s.log }
    })
        .toXml(nullptr);
}

// systemd reads '%' and '$' in a command as its own, and '\' and '"' in quotes.
std::string ServerUnit::systemd(const ServerService::Spec& s)
{
    std::string command;

    const auto isControl = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20;
    };

    for (const std::string& word : { s.program, std::string("--config"), s.config })
    {
        if (std::ranges::any_of(word, isControl))
        {
            return {};
        }

        std::string safe = word;

        for (const auto& [from, to] :
             { std::pair{ "\\", "\\\\" }, std::pair{ "\"", "\\\"" }, std::pair{ "%", "%%" }, std::pair{ "$", "$$" } })
        {
            safe = Text::replaceAll(safe, from, to);
        }

        command += (command.empty() ? "\"" : " \"") + safe + '"';
    }

    return "[Unit]\nDescription=Updraft fleet server\n\n[Service]\nExecStart=" + command +
           "\nRestart=always\nRestartSec=5\nUMask=0077\n\n[Install]\nWantedBy=default.target\n";
}

} // namespace updraft::fleet_setup
