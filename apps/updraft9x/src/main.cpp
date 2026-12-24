// updraft9x.exe (Windows 95, 98, Me) and updraftnt.exe (NT 4 to 8.1): the verbs of lite::Cli. The window (Updraft.exe) starts it
// and reads status.ini; a person can use it from a DOS prompt too. Settings, records and private copies are in its folder.
#include "NoRandom.h"
#include "NtService.h"
#include "NtSystem.h"
#include "TakeOver.h"
#include "Win9xHost.h"
#include "updraft/lite/Cli.h"
#include "updraft/lite/Files.h"

#include <cstdio>
#include <string>
#include <vector>
#include <windows.h>

using namespace updraft;

class Client {
public:
    using Words = std::vector<std::string>;

    static int start(const Words &words)
    {
        if (const std::string why = win9x::NtSystem::wrongProgram(); !why.empty()) return end(why, lite::Cli::Failed);
        int code = 0;
        if (lite::Cli::answersVersion(words, &code)) return code;
        if (words.size() == 2 && words[0] == "take-over") return takeOver(words);
        const std::string verb = words.size() == 1 ? words[0] : std::string();
        if (win9x::NtService::there() && verb == "service") return ended(win9x::NtService::serve([] { once({"check"}); }));
        if (win9x::NtService::there() && verb == "service-remove") return ended(win9x::NtService::remove());
        if (win9x::NtService::there() && verb == "service-restart") return ended(win9x::NtService::restart());
        if (const std::string why = win9x::Win9xHost::distrust(win9x::Win9xHost::programFolder()); !why.empty()) return end(why, lite::Cli::Exposed);
        if (win9x::NtService::there() && verb == "service-install") return ended(win9x::NtService::install());
        return once(words);
    }

private:
    // One client at a time. Windows lets go of the lock when the program ends, however that happens.
    class Lock {
    public:
        explicit Lock(int patience)
        {
            while (!take() && patience-- > 0) Sleep(1000);
        }
        ~Lock() { if (m_mutex) CloseHandle(m_mutex); }
        Lock(const Lock &) = delete;
        Lock &operator=(const Lock &) = delete;
        explicit operator bool() const { return m_mine; }

    private:
        bool take()   // no mutex: someone else's program holds it
        {
            m_mutex = CreateMutexA(nullptr, FALSE, win9x::NtSystem::lockName());
            m_mine = m_mutex && GetLastError() != ERROR_ALREADY_EXISTS;
            if (m_mine || !m_mutex) return m_mine;
            CloseHandle(m_mutex);
            m_mutex = nullptr;
            return false;
        }
        HANDLE m_mutex = nullptr;
        bool m_mine = false;
    };

    static int once(const Words &words)
    {
        return in(win9x::Win9xHost::programFolder(), words, 0);
    }

    static int takeOver(const Words &words)
    {
        const std::string folder = win9x::TakeOver::folder();
        if (folder.empty()) return end("Updraft does this by itself", lite::Cli::Usage);
        constexpr int kPatience = 60;   // seconds, for the old client to end
        const win9x::TakeOver::Window window(folder);
        return in(folder, words, kPatience);
    }

    static int in(const std::string &folder, const Words &words, int patience)
    {
        if (const std::string why = win9x::Win9xHost::distrust(folder); !why.empty()) return end(why, lite::Cli::Exposed);
        const Lock lock(patience);
        if (!lock) return end("Updraft is already running", lite::Cli::Busy);
        win9x::Win9xHost host;
        lite::Cli cli(host, folder);
        const int code = cli.run(words);
        std::fputs(cli.output().c_str(), stdout);
        std::string why;
        if (code == lite::Cli::Usage || lite::Files::write(host, folder + "\\status.ini", cli.view().ini(), &why)) return code;
        return end(why, lite::Cli::NoAccess);
    }
    static int end(const std::string &why, lite::Cli::Exit code) { std::puts(why.c_str()); return int(code); }
    static int ended(const std::string &why) { return why.empty() ? int(lite::Cli::Ok) : end(why, lite::Cli::Failed); }
};

int main(int argc, char **argv)
{
    lite::NoRandom::install();
    SetErrorMode(SEM_FAILCRITICALERRORS);   // no CD in the drive is an answer, not a message box
    return Client::start(Client::Words(argv + 1, argv + argc));
}
