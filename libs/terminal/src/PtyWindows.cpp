#include "Api.h"
#include "WindowsPty.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/terminal/Pty.h"
#include "updraft/terminal/Shell.h"

#include <filesystem>
#include <windows.h>
#include <algorithm>

namespace updraft::terminal
{

namespace
{

bool isFile(const std::string& p)
{
    std::error_code none;

    return std::filesystem::is_regular_file(base::Fs::path(p), none);
}

std::string accountName()
{
    wchar_t name[257];
    DWORD n = 257;

    return GetUserNameW(name, &n) ? base::Fs::utf8(std::filesystem::path(name)) : std::string();
}

}

std::optional<Shell> Shell::find(const std::string& configured, std::string* why)
{
    const base::Environment env = base::Environment::system();
    const std::string system = env.value("SystemRoot") + "\\System32\\";
    std::vector<std::string> tries{ system + "WindowsPowerShell\\v1.0\\powershell.exe", system + "cmd.exe" };

    if (!configured.empty())
    {
        tries = { configured };
    }

    const auto matches = [](const std::string& p)
    {
        return base::Fs::isAbsolute(p) && isFile(p);
    };

    const auto it = std::ranges::find_if(tries, matches);

    if (it == tries.end())
    {
        if (why)
        {
            *why = configured.empty() ? "there is no shell here" : configured + " cannot be run";
        }

        return std::nullopt;
    }

    Shell shell;
    shell.program = *it;

    if (base::Text::lower(shell.program).ends_with("powershell.exe") ||
        base::Text::lower(shell.program).ends_with("pwsh.exe"))
    {
        shell.args = { "-NoLogo" };
    }

    shell.account = accountName();
    shell.home = env.value("USERPROFILE");
    return shell;
}

base::Environment Shell::environment(base::Environment clean) const
{
    if (!account.empty())
    {
        clean.insert("USERNAME", account);
    }

    return clean;
}

bool Pty::possible()
{
    return Api::get().ok();
}

std::unique_ptr<Pty> Pty::start(const Options& o, std::string* why)
{
    auto pty = std::make_unique<WindowsPty>();

    return pty->begin(o, why) ? std::unique_ptr<Pty>(std::move(pty)) : nullptr;
}

} // namespace updraft::terminal
