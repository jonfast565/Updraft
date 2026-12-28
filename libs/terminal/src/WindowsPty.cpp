#include "WindowsPty.h"

#include "Api.h"
#include "Handle.h"
#include "updraft/base/Process.h"

#include <mutex>
#include <thread>
#include <windows.h>
#include <utility>
#include <algorithm>

namespace updraft::terminal
{

std::wstring WindowsPty::block(const base::Environment& env)
{
    std::wstring out;

    for (const std::string& e : env.entries())
    {
        out.append(wide(e)).push_back(L'\0');
    }

    out.push_back(L'\0');
    return out;
}

WindowsPty::~WindowsPty()
{
    hangUp();

    // Closing the console waits, on some versions of Windows, for someone to read its last output.
    const auto work = [this]
    {
        drain();
    };

    std::thread rest(work);

    if (m_waiter.joinable())
    {
        m_waiter.join();
    }

    closeConsole();
    rest.join();
}

bool WindowsPty::begin(const Options& o, std::string* why)
{
    if (!Api::get().ok())
    {
        if (why)
        {
            *why = "this version of Windows has no pseudoconsole";
        }

        return false;
    }

    Handle childIn;
    Handle childOut;

    if (!CreatePipe(childIn.put(), m_in.put(), nullptr, 0) || !CreatePipe(m_out.put(), childOut.put(), nullptr, 0))
    {
        return failed(why, "no pipe");
    }

    const HRESULT status = Api::get().create(size(o.cols, o.rows), childIn.get(), childOut.get(), 0, &m_console);
    if (FAILED(status))
    {
        m_console = nullptr;
        return failed(why, "no pseudoconsole", DWORD(status));
    }

    childIn.close();
    childOut.close();

    if (!launch(o, why))
    {
        return false;
    }

    // The console stays open when the program ends, so its end has to be waited for.
    const auto work = [this]
    {
        WaitForSingleObject(m_process.get(), INFINITE);
        closeConsole();
    };

    m_waiter = std::thread(work);
    return true;
}

bool WindowsPty::read(std::string* out, std::size_t max)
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

bool WindowsPty::write(std::string_view data)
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

void WindowsPty::hangUp()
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

std::optional<int> WindowsPty::exitCode()
{
    DWORD code = 0;

    if (m_hungUp || WaitForSingleObject(m_process.get(), 1000) != WAIT_OBJECT_0 ||
        !GetExitCodeProcess(m_process.get(), &code))
    {
        return std::nullopt;
    }

    return int(code);
}

void WindowsPty::closeConsole()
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

bool WindowsPty::launch(const Options& o, std::string* why)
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

bool WindowsPty::create(const Options& o, STARTUPINFOEXW* s, std::string*)
{
    std::vector<std::string> argv{ o.program };

    // cmd.exe reads its own command line, where the "/Windows" of "C:/Windows/..." would be a switch
    std::ranges::replace(argv[0], '/', '\\');
    argv.insert(argv.end(), o.args.begin(), o.args.end());

    std::wstring line = wide(base::Process::windowsCommandLine(argv));
    std::wstring env = block(o.environment);
    std::wstring dir = wide(o.workingDir);

    std::ranges::replace(dir, L'/', L'\\');

    const wchar_t* where = GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES ? dir.c_str() : nullptr;

    m_job.set(CreateJobObjectW(nullptr, nullptr));

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;

    if (!m_job.get() || !SetInformationJobObject(m_job.get(), JobObjectExtendedLimitInformation, &limit, sizeof limit))
    {
        return false;
    }

    PROCESS_INFORMATION p{};

    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags, env.data(), where, &s->StartupInfo, &p))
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

} // namespace updraft::terminal
