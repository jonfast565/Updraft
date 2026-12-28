// +--------------------------------------------------------------------------------------------------+
// | File:        Process.h                                                                           |
// | Description: Runs a program in the background through an interface like QProcess.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// A child process for the suites, on base::Process: started on a worker thread, so a suite can wait for it with a
// timeout or keep serving while it runs, and read what it has printed so far. As with QProcess, stdout and stderr are
// captured apart (SeparateChannels), together (MergedChannels) or left on the console (ForwardedChannels). processId()
// is the child's pid once it runs, for a suite that hands it on; kill() ends the child through base::Process.

namespace updraft::test
{

class Process
{
public:
    enum ProcessState
    {
        NotRunning,
        Starting,
        Running
    };

    enum ExitStatus
    {
        NormalExit,
        CrashExit
    };

    enum ProcessChannelMode
    {
        SeparateChannels,
        MergedChannels,
        ForwardedChannels
    };

    Process() = default;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    ~Process()
    {
        kill();

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void setProcessChannelMode(int mode) { m_mode = mode; }

    void setWorkingDirectory(std::string dir) { m_options.workingDir = std::move(dir); }

    void setProcessEnvironment(base::Environment env) { m_options.environment = std::move(env); }

    void setProgram(std::string program) { m_program = std::move(program); }

    void setArguments(std::vector<std::string> args) { m_args = std::move(args); }

    void start(std::string program, std::vector<std::string> args = {})
    {
        m_program = std::move(program);
        m_args = std::move(args);
        start();
    }

    void start()
    {
        if (m_thread.joinable())
        {
            return;
        }

        m_options.mergeStderr = m_mode == MergedChannels;
        m_options.forwardOutput = m_mode == ForwardedChannels;
        m_options.captureStderr = m_mode == SeparateChannels;

        m_options.onErrorOutput = [this](std::string_view piece)
        {
            std::lock_guard lock(m_mutex);

            m_errorOutput.append(piece);
            m_done.notify_all();
        };

        m_options.timeoutMs = 24 * 60 * 60 * 1000;

        m_options.cancelled = [this]
        {
            return m_kill.load();
        };

        m_options.onOutput = [this](std::string_view piece)
        {
            std::lock_guard lock(m_mutex);

            m_output.append(piece);
            m_done.notify_all();
        };

        m_options.onStarted = [this](std::int64_t pid)
        {
            std::lock_guard lock(m_mutex);

            m_pid = pid;
            m_done.notify_all();
        };

        m_state = Running;

        const auto work = [this]
        {
            base::Process::Outcome outcome = base::Process::run(m_program, m_args, m_options);
            std::lock_guard lock(m_mutex);

            m_outcome = std::move(outcome);
            m_state = NotRunning;
            m_done.notify_all();
        };

        m_thread = std::thread(work);
    }

    // Until the child runs (true) or could not be started (false).
    bool waitForStarted(int ms = 30000)
    {
        std::unique_lock lock(m_mutex);

        if (!m_thread.joinable())
        {
            return false;
        }

        const auto hasLineOrEnded = [this]
        {
            return m_pid > 0 || m_outcome.has_value();
        };

        m_done.wait_for(lock, std::chrono::milliseconds(ms), hasLineOrEnded);
        return m_pid > 0;
    }

    std::int64_t processId() const
    {
        std::lock_guard lock(m_mutex);

        return m_outcome ? 0 : m_pid;
    }

    bool atEnd() const { return m_state == NotRunning; }

    bool waitForFinished(int ms = 30000)
    {
        std::unique_lock lock(m_mutex);

        if (!m_thread.joinable())
        {
            return false;
        }

        const auto done = [this]
        {
            return m_outcome.has_value();
        };

        if (ms < 0)
        {
            m_done.wait(lock, done);
        }
        else if (!m_done.wait_for(lock, std::chrono::milliseconds(ms), done))
        {
            return false;
        }

        return m_outcome->started;
    }

    // Waits until there is output not read yet (or the child has ended).
    bool waitForReadyRead(int ms = 30000)
    {
        std::unique_lock lock(m_mutex);

        const auto hasOutputOrEnded = [this]
        {
            return !m_output.empty() || m_outcome.has_value();
        };

        return m_done.wait_for(lock, std::chrono::milliseconds(ms), hasOutputOrEnded) && !m_output.empty();
    }

    ProcessState state() const { return m_state; }

    void kill() { m_kill = true; }

    void terminate() { m_kill = true; }

    int exitCode() const { return m_outcome ? m_outcome->exitCode : -1; }

    ExitStatus exitStatus() const
    {
        return m_outcome && (m_outcome->crashed || m_outcome->cancelled) ? CrashExit : NormalExit;
    }

    std::string readAllStandardOutput() { return take(); }

    std::string readAllStandardError()
    {
        std::lock_guard lock(m_mutex);

        return lines(std::exchange(m_errorOutput, {}));
    }

    std::string readAll() { return take(); }

    // A whole line of output (up to and with its '\n') is waiting.
    bool canReadLine() const
    {
        std::lock_guard lock(m_mutex);

        return m_output.find('\n') != std::string::npos;
    }

    // The next line with its '\n', or what is left when no whole line is.
    std::string readLine()
    {
        std::lock_guard lock(m_mutex);
        const std::size_t end = m_output.find('\n');
        std::string line = m_output.substr(0, end == std::string::npos ? std::string::npos : end + 1);

        m_output.erase(0, line.size());
        return line;
    }

    std::string errorString() const { return m_outcome ? m_outcome->error : std::string(); }

    static int execute(const std::string& program, const std::vector<std::string>& args = {})
    {
        base::Process::Options options;
        options.forwardOutput = true;
        const auto result = base::Process::run(program, args, options);

        return result.started ? (result.crashed ? -2 : result.exitCode) : -2;
    }

    static std::vector<std::string> splitCommand(std::string_view command)
    {
        return base::Process::splitCommand(command);
    }

private:
    std::string take()
    {
        std::lock_guard lock(m_mutex);

        return lines(std::exchange(m_output, {}));
    }

    // Windows' runtime writes a line's end as CR LF.
    static std::string lines(std::string text)
    {
#ifdef _WIN32
        for (std::size_t at = 0; (at = text.find("\r\n", at)) != std::string::npos;)
        {
            text.erase(at, 1);
        }
#endif

        return text;
    }

    std::string m_program;
    std::vector<std::string> m_args;
    base::Process::Options m_options;
    int m_mode = SeparateChannels;
    std::atomic<ProcessState> m_state{ NotRunning };
    std::atomic<bool> m_kill{ false };
    std::thread m_thread;
    mutable std::mutex m_mutex;
    std::int64_t m_pid = 0;
    std::condition_variable m_done;
    std::optional<base::Process::Outcome> m_outcome;
    std::string m_output;      // printed and not read yet
    std::string m_errorOutput; // the same for stderr, with SeparateChannels
};

} // namespace updraft::test
