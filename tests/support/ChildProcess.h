#pragma once
// A child process for the suites, on base::Process: started on a worker thread, so a suite can wait for it with a
// timeout or keep serving while it runs, and read what it has printed so far. stdout is captured; stderr joins it
// with MergedChannels and otherwise goes to the console (readAllStandardError() is then empty). There is no pid:
// a suite that signals its child is ported by hand.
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

namespace updraft::test {

class Process {
public:
    enum ProcessState { NotRunning, Starting, Running };
    enum ExitStatus { NormalExit, CrashExit };
    enum ProcessChannelMode { SeparateChannels, MergedChannels, ForwardedChannels };

    Process() = default;
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;
    ~Process()
    {
        kill();
        if (m_thread.joinable()) m_thread.join();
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
        if (m_thread.joinable()) return;
        m_options.mergeStderr = m_mode == MergedChannels;
        m_options.forwardOutput = m_mode == ForwardedChannels;
        m_options.timeoutMs = 24 * 60 * 60 * 1000;
        m_options.cancelled = [this] { return m_kill.load(); };
        m_options.onOutput = [this](std::string_view piece) {
            std::lock_guard lock(m_mutex);
            m_output.append(piece);
            m_done.notify_all();
        };
        m_state = Running;
        m_thread = std::thread([this] {
            base::Process::Outcome o = base::Process::run(m_program, m_args, m_options);
            std::lock_guard lock(m_mutex);
            m_outcome = std::move(o);
            m_state = NotRunning;
            m_done.notify_all();
        });
    }
    bool waitForStarted(int = 30000) const { return m_state != NotRunning || (m_outcome && m_outcome->started); }
    bool atEnd() const { return m_state == NotRunning; }
    bool waitForFinished(int ms = 30000)
    {
        std::unique_lock lock(m_mutex);
        if (!m_thread.joinable()) return false;
        const auto done = [this] { return m_outcome.has_value(); };
        if (ms < 0) m_done.wait(lock, done);
        else if (!m_done.wait_for(lock, std::chrono::milliseconds(ms), done)) return false;
        return m_outcome->started;
    }
    // Waits until there is output not read yet (or the child has ended).
    bool waitForReadyRead(int ms = 30000)
    {
        std::unique_lock lock(m_mutex);
        return m_done.wait_for(lock, std::chrono::milliseconds(ms), [this] { return !m_output.empty() || m_outcome.has_value(); }) &&
               !m_output.empty();
    }
    ProcessState state() const { return m_state; }
    void kill() { m_kill = true; }
    void terminate() { m_kill = true; }

    int exitCode() const { return m_outcome ? m_outcome->exitCode : -1; }
    ExitStatus exitStatus() const { return m_outcome && (m_outcome->crashed || m_outcome->cancelled) ? CrashExit : NormalExit; }
    std::string readAllStandardOutput() { return take(); }
    std::string readAllStandardError() { return {}; }
    std::string readAll() { return take(); }
    std::string errorString() const { return m_outcome ? m_outcome->error : std::string(); }

    static int execute(const std::string &program, const std::vector<std::string> &args = {})
    {
        base::Process::Options o;
        o.forwardOutput = true;
        const auto r = base::Process::run(program, args, o);
        return r.started ? (r.crashed ? -2 : r.exitCode) : -2;
    }
    static std::vector<std::string> splitCommand(std::string_view command) { return base::Process::splitCommand(command); }

private:
    std::string take()
    {
        std::lock_guard lock(m_mutex);
        return std::exchange(m_output, {});
    }
    std::string m_program;
    std::vector<std::string> m_args;
    base::Process::Options m_options;
    int m_mode = SeparateChannels;
    std::atomic<ProcessState> m_state{NotRunning};
    std::atomic<bool> m_kill{false};
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_done;
    std::optional<base::Process::Outcome> m_outcome;
    std::string m_output;   // printed and not read yet
};

} // namespace updraft::test
