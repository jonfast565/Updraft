// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsPty.h                                                                        |
// | Description: Windows: a shell on a pseudo-console.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Api.h"
#include "Handle.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/terminal/Pty.h"

#include <atomic>
#include <mutex>
#include <windows.h>

namespace updraft::terminal
{

class WindowsPty final : public Pty
{
    static bool failed(std::string* why, const char* what, DWORD error = GetLastError())
    {
        if (why)
        {
            *why = std::string(what) + ": error " + std::to_string(error);
        }

        return false;
    }

    static std::wstring wide(const std::string& s) { return base::Fs::path(s).wstring(); }

    // "NAME=value" one after another, each and the whole ended by a zero; the names are sorted already.
    static std::wstring block(const base::Environment& env);

public:
    ~WindowsPty() override;

    bool begin(const Options& o, std::string* why);

    bool read(std::string* out, std::size_t max) override;

    bool write(std::string_view data) override;

    void resize(int cols, int rows) override
    {
        const std::lock_guard lock(m_lock);

        if (m_console)
        {
            Api::get().resize(m_console, size(cols, rows));
        }
    }

    // The job holds the shell and all it started.
    void hangUp() override;

    std::optional<int> exitCode() override;

private:
    static COORD size(int cols, int rows) { return { SHORT(cols), SHORT(rows) }; }

    void closeConsole();

    void drain()
    {
        char rest[4096];
        DWORD n = 0;
        while (ReadFile(m_out.get(), rest, sizeof rest, &n, nullptr) && n > 0)
        {
        }
    }

    bool launch(const Options& o, std::string* why);

    // Suspended until it is in the job, so nothing it starts can be outside.
    bool create(const Options& o, STARTUPINFOEXW* s, std::string*);

    Handle m_in;
    Handle m_out;
    Handle m_process;
    Handle m_job;
    std::mutex m_lock;
    void* m_console = nullptr;
    std::atomic<bool> m_hungUp{ false };
    base::ThreadHandle m_waiter;
};

} // namespace updraft::terminal
