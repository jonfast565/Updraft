#include "updraft/terminal/Pty.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>

#include <windows.h>
#include <utility>

namespace updraft::terminal
{

namespace
{

// The pseudoconsole is part of Windows 10 1809 and later: looked up, so the agent still starts on older ones.
struct Api
{
    using Create = HRESULT(WINAPI*)(COORD, HANDLE, HANDLE, DWORD, void**);
    using Resize = HRESULT(WINAPI*)(void*, COORD);
    using Close = void(WINAPI*)(void*);
    Create create = nullptr;
    Resize resize = nullptr;
    Close close = nullptr;

    static const Api& get()
    {
        static const Api api = []
        {
            Api a;
            const HMODULE k = GetModuleHandleW(L"kernel32.dll");
            a.create = reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(k, "CreatePseudoConsole")));
            a.resize = reinterpret_cast<Resize>(reinterpret_cast<void*>(GetProcAddress(k, "ResizePseudoConsole")));
            a.close = reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(k, "ClosePseudoConsole")));
            return a;
        }();
        return api;
    }

    bool ok() const { return create && resize && close; }
};

class Handle
{
public:
    Handle() = default;

    ~Handle() { close(); }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    HANDLE get() const { return m_h; }

    HANDLE* put() { return &m_h; }

    void set(HANDLE h)
    {
        close();
        m_h = h;
    }

    void close()
    {
        if (m_h && m_h != INVALID_HANDLE_VALUE)
        {
            CloseHandle(m_h);
        }

        m_h = nullptr;
    }

private:
    HANDLE m_h = nullptr;
};

bool failed(std::string* why, const char* what, DWORD error = GetLastError())
{
    if (why)
    {
        *why = std::string(what) + ": error " + std::to_string(error);
    }

    return false;
}

std::wstring wide(const std::string& s)
{
    return base::Fs::path(s).wstring();
}

// "NAME=value" one after another, each and the whole ended by a zero; the names are sorted already.
std::wstring block(const base::Environment& env)
{
    std::wstring out;

    for (const std::string& e : env.entries())
    {
        out.append(wide(e)).push_back(L'\0');
    }

    out.push_back(L'\0');
    return out;
}

class WindowsPty final : public Pty
{
public:
    ~WindowsPty() override
    {
        hangUp();
        // Closing the console waits, on some versions of Windows, for someone to read its last output.
        std::thread rest(
            [this]
            {
                drain();
            });

        if (m_waiter.joinable())
        {
            m_waiter.join();
        }

        closeConsole();
        rest.join();
    }

    bool begin(const Options& o, std::string* why)
    {
        if (!Api::get().ok())
        {
            if (why)
            {
                *why = "this version of Windows has no pseudoconsole";
            }

            return false;
        }

        Handle childIn, childOut;

        if (!CreatePipe(childIn.put(), m_in.put(), nullptr, 0) || !CreatePipe(m_out.put(), childOut.put(), nullptr, 0))
        {
            return failed(why, "no pipe");
        }

        const HRESULT r = Api::get().create(size(o.cols, o.rows), childIn.get(), childOut.get(), 0, &m_console);
        if (FAILED(r))
        {
            m_console = nullptr;
            return failed(why, "no pseudoconsole", DWORD(r));
        }

        childIn.close();
        childOut.close();

        if (!launch(o, why))
        {
            return false;
        }

        // The console stays open when the program ends, so its end has to be waited for.
        m_waiter = std::thread(
            [this]
            {
                WaitForSingleObject(m_process.get(), INFINITE);
                closeConsole();
            });
        return true;
    }

    bool read(std::string* out, std::size_t max) override
    {
        out->resize(max);
        DWORD n = 0;

        // After a hang-up it goes on, without handing anything over: the console waits for a reader to close.
        do
        {
            if (!ReadFile(m_out.get(), out->data(), DWORD(max), &n, nullptr) || n == 0)
            {
                return false;
            }
        } while (m_hungUp);

        out->resize(n);
        return true;
    }

    bool write(std::string_view data) override
    {
        while (!data.empty())
        {
            DWORD n = 0;

            if (m_hungUp || !WriteFile(m_in.get(), data.data(), DWORD(data.size()), &n, nullptr))
            {
                return false;
            }

            data.remove_prefix(n);
        }

        return true;
    }

    void resize(int cols, int rows) override
    {
        const std::lock_guard lock(m_lock);

        if (m_console)
        {
            Api::get().resize(m_console, size(cols, rows));
        }
    }

    // The job holds the shell and all it started.
    void hangUp() override
    {
        if (m_hungUp.exchange(true))
        {
            return;
        }

        if (m_job.get())
        {
            TerminateJobObject(m_job.get(), 1);
        }
    }

    std::optional<int> exitCode() override
    {
        DWORD code = 0;

        if (m_hungUp || WaitForSingleObject(m_process.get(), 1000) != WAIT_OBJECT_0 ||
            !GetExitCodeProcess(m_process.get(), &code))
        {
            return std::nullopt;
        }

        return int(code);
    }

private:
    static COORD size(int cols, int rows) { return { SHORT(cols), SHORT(rows) }; }

    void closeConsole()
    {
        void* console = nullptr;

        {
            const std::lock_guard lock(m_lock);
            console = std::exchange(m_console, nullptr);
        }

        if (console)
        {
            Api::get().close(console); // not under the lock: it may wait for a reader
        }
    }

    void drain()
    {
        char rest[4096];
        DWORD n = 0;
        while (ReadFile(m_out.get(), rest, sizeof rest, &n, nullptr) && n > 0)
        {
        }
    }

    bool launch(const Options& o, std::string* why)
    {
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        std::vector<char> room(bytes);
        STARTUPINFOEXW s{};
        s.StartupInfo.cb = sizeof s;
        // Said to be none, or the agent's own output, when it has one, would be the shell's too.
        s.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        s.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());

        if (!InitializeProcThreadAttributeList(s.lpAttributeList, 1, 0, &bytes))
        {
            return failed(why, "no process");
        }

        constexpr DWORD_PTR kPseudoConsole = 0x00020016; // PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
        const bool ok = UpdateProcThreadAttribute(s.lpAttributeList, 0, kPseudoConsole, m_console, sizeof m_console,
                                                  nullptr, nullptr) &&
                        create(o, &s, why);
        const DWORD error = GetLastError();
        DeleteProcThreadAttributeList(s.lpAttributeList);
        return ok || failed(why, "it cannot be started", error);
    }

    // Suspended until it is in the job, so nothing it starts can be outside.
    bool create(const Options& o, STARTUPINFOEXW* s, std::string*)
    {
        std::vector<std::string> argv{ o.program };
        // cmd.exe reads its own command line, where the "/Windows" of "C:/Windows/..." would be a switch
        std::replace(argv[0].begin(), argv[0].end(), '/', '\\');
        argv.insert(argv.end(), o.args.begin(), o.args.end());
        std::wstring line = wide(base::Process::windowsCommandLine(argv)), env = block(o.environment),
                     dir = wide(o.workingDir);
        std::replace(dir.begin(), dir.end(), L'/', L'\\');
        const wchar_t* where = GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES ? dir.c_str() : nullptr;
        m_job.set(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

        if (!m_job.get() ||
            !SetInformationJobObject(m_job.get(), JobObjectExtendedLimitInformation, &limit, sizeof limit))
        {
            return false;
        }

        PROCESS_INFORMATION p{};

        const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
        if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags, env.data(), where, &s->StartupInfo,
                            &p))
        {
            return false;
        }

        m_process.set(p.hProcess);
        const bool held = AssignProcessToJobObject(m_job.get(), p.hProcess);
        const DWORD error = GetLastError();

        if (held)
        {
            ResumeThread(p.hThread);
        }
        else
        {
            TerminateProcess(p.hProcess, 1);
        }

        CloseHandle(p.hThread);
        SetLastError(error);
        return held;
    }

    Handle m_in, m_out, m_process, m_job;
    std::mutex m_lock;
    void* m_console = nullptr;
    std::atomic<bool> m_hungUp{ false };
    std::thread m_waiter;
};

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

} // namespace

std::optional<Shell> Shell::find(const std::string& configured, std::string* why)
{
    const base::Environment env = base::Environment::system();
    const std::string system = env.value("SystemRoot") + "\\System32\\";
    std::vector<std::string> tries{ system + "WindowsPowerShell\\v1.0\\powershell.exe", system + "cmd.exe" };

    if (!configured.empty())
    {
        tries = { configured };
    }

    const auto it = std::find_if(tries.begin(), tries.end(),
                                 [](const std::string& p)
                                 {
                                     return base::Fs::isAbsolute(p) && isFile(p);
                                 });

    if (it == tries.end())
    {
        if (why)
        {
            *why = configured.empty() ? "there is no shell here" : configured + " cannot be run";
        }

        return std::nullopt;
    }

    Shell s;
    s.program = *it;

    if (base::Text::lower(s.program).ends_with("powershell.exe") || base::Text::lower(s.program).ends_with("pwsh.exe"))
    {
        s.args = { "-NoLogo" };
    }

    s.account = accountName();
    s.home = env.value("USERPROFILE");
    return s;
}

base::Environment Shell::environment(base::Environment clean) const
{
    if (!account.empty())
    {
        clean.insert("USERNAME", account);
    }

    return clean;
}

std::unique_ptr<Pty> Pty::start(const Options& o, std::string* why)
{
    auto pty = std::make_unique<WindowsPty>();
    return pty->begin(o, why) ? std::unique_ptr<Pty>(std::move(pty)) : nullptr;
}

} // namespace updraft::terminal
