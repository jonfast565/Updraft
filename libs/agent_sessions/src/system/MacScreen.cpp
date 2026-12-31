#include "MacScreen.h"
#include "updraft/agent_sessions/SessionHelper.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <sys/stat.h>
#include <unistd.h>

namespace updraft::agent
{

namespace
{

using base::Fs;
using base::Process;
constexpr const char* kPlist = "/Library/LaunchAgents/com.updraft.desk.plist";

// The person at the screen; 0 at the sign-in screen.
uid_t atScreen()
{
    struct stat st{};

    return ::stat("/dev/console", &st) == 0 ? st.st_uid : 0;
}

}

bool MacScreen::holds(const ipc::Peer& peer) const
{
    struct stat st{};

    return peer.known && ::stat("/dev/console", &st) == 0 && st.st_uid != 0 && std::int64_t(st.st_uid) == peer.uid;
}

// launchctl puts the command into that person's login session, sudo makes it theirs, and `open` starts the app as if
// they had.
std::string MacScreen::startFor(const std::string& program, const std::vector<std::string>& args) const
{
    struct stat st{};

    if (::stat("/dev/console", &st) != 0 || st.st_uid == 0)
    {
        return "nobody is logged in at the screen";
    }

    const std::string uid = std::to_string(st.st_uid);
    std::vector<std::string> all{ "asuser", uid, "/usr/bin/sudo", "-u", "#" + uid, "/usr/bin/open", "-g", program };

    if (!args.empty() && args[0] == "--unattended")
    {
        all.emplace_back("-n"); // beside the app that may be running
    }

    if (!args.empty())
    {
        all.emplace_back("--args");
        all.insert(all.end(), args.begin(), args.end());
    }

    std::string why;

    return Process::startDetached("/bin/launchctl", all, {}, &why) ? std::string() : why;
}

// At the sign-in screen it is running already and waits for the file (prepare). In somebody's session `open` starts it,
// so that macOS takes it for the Updraft app, which has the permission.
std::string MacScreen::startHelper(const std::string& ipcName, const std::string& pass) const
{
    const std::string exe = SessionHelper::program(Process::executableDir());

    if (exe.empty())
    {
        return "the Updraft app is not installed beside the agent";
    }

    const uid_t uid = atScreen();
    const std::string file = SessionHelper::passFile(ipcName);
    std::string why;

    ::unlink(file.c_str());

    if (!Fs::writeFileAtomic(file, pass, Fs::Access::Private, &why))
    {
        return why;
    }

    if (uid == 0)
    {
        return {};
    }

    if (::chown(file.c_str(), uid, gid_t(-1)) != 0)
    {
        return "the session's pass could not be handed over";
    }

    return startFor(Fs::cleanPath(exe + "/../../.."), { "--unattended", "--socket", ipcName, "--pass-file", file });
}

void MacScreen::lock() const
{
    const uid_t uid = atScreen();
    const std::string exe = SessionHelper::program(Process::executableDir());

    if (uid == 0 || exe.empty())
    {
        return;
    }

    const std::string id = std::to_string(uid);
    std::string why;

    Process::startDetached("/bin/launchctl", { "asuser", id, "/usr/bin/sudo", "-u", "#" + id, exe, "--lock-screen" },
                           {}, &why);
}

bool MacScreen::nobody() const
{
    struct stat st{};

    return ::stat("/dev/console", &st) == 0 && st.st_uid == 0;
}

std::vector<std::string> MacScreen::appPlaces() const
{
    return { "/../Updraft.app", "/../updraft/Updraft.app" }; // installed, and in a build folder
}

// Where Updraft Setup puts it, or whoever copied it.
std::vector<std::string> MacScreen::appFolders() const
{
    return { "/Applications", base::Platform::homeDir() + "/Applications" };
}

std::string MacScreen::open(const std::string& app, const std::vector<std::string>& args) const
{
    std::vector<std::string> all{ "-g", app };

    if (!args.empty())
    {
        all.emplace_back("--args");
        all.insert(all.end(), args.begin(), args.end());
    }

    std::string why;

    return Process::startDetached("/usr/bin/open", all, {}, &why) ? std::string() : why;
}

// It has the system's permission; never one in /Applications, which others can change: this runs as root.
std::vector<std::string> MacScreen::helperPlaces() const
{
    return { "/../Updraft.app/Contents/MacOS/Updraft", "/../updraft/Updraft.app/Contents/MacOS/Updraft" };
}

std::string MacScreen::prepareHelper(const std::string& ipcName, bool on) const
{
    const std::string exe = SessionHelper::program(Process::executableDir());
    std::string why;

    ::unlink(SessionHelper::passFile(ipcName).c_str());

    if (!on || exe.empty())
    {
        ::unlink(kPlist);
        return on ? "the Updraft app is not installed beside the agent" : "";
    }

    std::string text =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\"><dict>\n<key>Label</key><string>com.updraft.desk</string>\n<key>ProgramArguments</key><array>";

    for (const std::string& a :
         {
             exe, std::string("--unattended"), std::string("--socket"), ipcName, std::string("--pass-file"),
             SessionHelper::passFile(ipcName), std::string("--wait"), std::string("yes")
         })
    {
        text += "<string>" + base::Text::escaped(a) + "</string>";
    }

    text +=
        "</array>\n<key>LimitLoadToSessionType</key><string>LoginWindow</string>\n<key>RunAtLoad</key><true/>\n<key>KeepAlive</key><true/>\n</dict></plist>\n";

    if (Fs::readFile(kPlist, 64 * 1024) == text)
    {
        return {};
    }

    return Fs::writeFileAtomic(kPlist, text, Fs::Access::KeepOrShared, &why) ? std::string() : why;
}

} // namespace updraft::agent
