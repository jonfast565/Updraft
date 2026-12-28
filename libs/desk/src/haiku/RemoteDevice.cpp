#include "RemoteDevice.h"

#include "InputPost.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include <Application.h>
#include <Bitmap.h>
#include <File.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Roster.h>
#include <Screen.h>
#include <View.h>
#include <cstring>
#include <filesystem>
#include <thread>
#include <chrono>
#include <cstdlib>

namespace updraft::desk
{

bool RemoteDevice::ready(std::string* why)
{
    const std::string from =
        base::Fs::utf8(base::Fs::path(base::Process::executablePath()).parent_path() / "updraft-input");
    const auto device = base::Fs::readFile(from, 4 * 1024 * 1024);

    if (!device)
    {
        *why = "the file updraft-input is missing beside Updraft";

        return false;
    }

    const char* home = std::getenv("HOME");
    const std::string server = std::string(home ? home : "/boot/home") + "/config/non-packaged/add-ons/input_server";
    const std::string made = server + "/updraft-input";
    const std::string to = server + "/devices/updraft-input";
    const port_id before = port();

    if (before >= 0 && base::Fs::readFile(to, 4 * 1024 * 1024) == device)
    {
        return true;
    }

    base::Fs::remove(to); // of another version: Haiku lets go of it

    for (int i = 0; i < 50 && port() >= 0; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Haiku notices a whole file that comes in from another folder, but not one that only gets its name there.
    if (!base::Fs::makeDirs(server + "/devices", why) ||
        !base::Fs::writeFileAtomic(made, *device, base::Fs::Access::KeepOrShared, why))
    {
        return false;
    }

    std::error_code ec;

    std::filesystem::rename(base::Fs::path(made), base::Fs::path(to), ec);

    if (ec)
    {
        *why = "cannot put Updraft's input device into its folder: " + ec.message();

        return false;
    }

    for (int i = 0; i < 50; ++i)
    {
        if (const port_id now = port(); now >= 0 && now != before)
        {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    *why = "Haiku did not load Updraft's input device; restart the computer";

    return false;
}

port_id RemoteDevice::port()
{
    const port_id result = find_port(InputPost::kPort);
    port_info at;
    team_info team;

    if (result < 0 || get_port_info(result, &at) != B_OK || get_team_info(at.team, &team) != B_OK)
    {
        return -1;
    }

    return std::string_view(team.args, strnlen(team.args, sizeof team.args))
                   .starts_with("/boot/system/servers/input_server")
               ? result
               : -1;
}

} // namespace updraft::desk
