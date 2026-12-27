#include "updraft/fleet_setup/ServerService.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::fleet_setup
{

using base::Fs;
using base::Plist;
using base::Process;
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

    for (const std::string& word : { s.program, std::string("--config"), s.config })
    {
        for (const char c : word)
        {
            if (static_cast<unsigned char>(c) < 0x20)
            {
                return {};
            }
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

namespace
{

#if defined(__APPLE__) || defined(__linux__)
class OwnSession : public ServerService
{
public:
    std::string problem() const override
    {
        if (home().empty())
        {
            return "This account has no home folder.";
        }

        if (Fs::existsAny(file()))
        {
            return "A fleet server is set up on this computer already.";
        }

#ifdef __linux__
        if (!run({ "--user", "show-environment" }).empty())
        {
            return "This needs systemd, which doesn't run here for your account.";
        }
#endif

        return {};
    }

    // The file first: after an interruption the next login starts the server.
    std::string replace(const Spec& s) override
    {
        if (const std::string why = write(s); !why.empty())
        {
            return why;
        }

#ifdef __APPLE__
        constexpr int kTries = 40; // launchd refuses while the one before is still ending
        run({ "bootout", domain() + "/" + ServerUnit::kLaunchd });
        std::string why;

        for (int i = 0; i < kTries; ++i)
        {
            if (why = run({ "bootstrap", domain(), file() }); why.empty())
            {
                return {};
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }

        return why;
#else
        const std::string why = run({ "--user", "daemon-reload" });
        return why.empty() ? run({ "--user", "restart", ServerUnit::kSystemd }) : why;
#endif
    }

    std::string start(const Spec& s) override
    {
        std::string why = write(s);

        if (!why.empty())
        {
            return why;
        }

#ifdef __APPLE__
        why = run({ "bootstrap", domain(), file() });
#else
        why = run({ "--user", "daemon-reload" });

        if (why.empty())
        {
            why = run({ "--user", "enable", "--now", ServerUnit::kSystemd });
        }
#endif

        if (!why.empty())
        {
            stop();
        }

        return why;
    }

    void stop() override
    {
#ifdef __APPLE__
        run({ "bootout", domain() + "/" + ServerUnit::kLaunchd });
        Fs::remove(file());
#else
        run({ "--user", "disable", "--now", ServerUnit::kSystemd });
        Fs::remove(file());
        run({ "--user", "daemon-reload" });
#endif
    }

private:
    static std::string write(const Spec& s)
    {
        const std::string text = unit(s);
        std::string why;

        if (text.empty())
        {
            return "The server's path can't be used here.";
        }

        const bool written = Fs::makeDirs(Fs::utf8(Fs::path(file()).parent_path()), &why) &&
                             Fs::writeFileAtomic(file(), text, Fs::Access::KeepOrShared, &why);
        return written ? std::string() : why;
    }

    static std::string home()
    {
        const char* h = std::getenv("HOME");
        return h ? h : "";
    }

    static std::string run(const std::vector<std::string>& args)
    {
#ifdef __APPLE__
        const char* tool = "/bin/launchctl";
#else
        const char* tool = "systemctl";
#endif
        Process::Options o;
        o.timeoutMs = 20000;
        const auto r = Process::run(tool, args, o);

        if (r.ok())
        {
            return {};
        }

        const std::string said = Text::trimmed(r.output);
        return said.empty() ? (r.error.empty() ? "The system did not start it." : r.error) : said;
    }
#ifdef __APPLE__
    static std::string domain() { return "gui/" + std::to_string(::getuid()); }

    static std::string file() { return home() + "/Library/LaunchAgents/" + ServerUnit::kLaunchd + ".plist"; }

    static std::string unit(const Spec& s) { return ServerUnit::launchd(s); }
#else
    static std::string file() { return home() + "/.config/systemd/user/" + ServerUnit::kSystemd; }

    static std::string unit(const Spec& s) { return ServerUnit::systemd(s); }
#endif
};
#else
class OwnSession : public ServerService
{
public:
    std::string problem() const override
    {
#ifdef _WIN32
        return "On Windows the fleet server has an installer of its own.";
#else
        return "The fleet server can't be set up on this system from here.";
#endif
    }

    std::string start(const Spec&) override { return problem(); }

    std::string replace(const Spec&) override { return problem(); }

    void stop() override {}
};
#endif

} // namespace

std::unique_ptr<ServerService> ServerService::system()
{
    return std::make_unique<OwnSession>();
}

} // namespace updraft::fleet_setup
