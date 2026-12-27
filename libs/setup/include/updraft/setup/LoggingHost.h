// +--------------------------------------------------------------------------------------------------+
// | File:        LoggingHost.h                                                                       |
// | Description: Decorator (GoF): forwards to another Host and appends every line to a log file.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup/Export.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/RunResult.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft::setup
{

// Decorator (GoF): forwards to another Host and appends every line to a log file.
class UPDRAFT_SETUP_EXPORT LoggingHost : public uds::Host
{
public:
    // `redact` rewrites each line before it is written (the session masks the license key).
    LoggingHost(uds::Host* inner, std::string logFile, std::function<std::string(const std::string&)> redact = {})
        : m_inner(inner),
          m_log(std::move(logFile)),
          m_redact(std::move(redact))
    {}

    void detail(const std::string& line) override;
    void progress(int i, int n, const std::string& d) override;

    void stepProgress(std::int64_t done, std::int64_t total, const std::string& item) override
    {
        if (m_inner)
        {
            m_inner->stepProgress(done, total, item);
        }
    }

    void prerequisite(const std::string& what) override
    {
        if (m_inner)
        {
            m_inner->prerequisite(what);
        }
    }

    void finished(const uds::RunResult& r, bool uninstall)
    {
        for (const std::string& l : resultLines(r, uninstall))
        {
            write(l);
        }
    }

    std::string messageBox(const std::string& type, const std::string& text, const std::string& sd) override;

    bool cancelled() override { return m_inner && m_inner->cancelled(); }

    void betweenOps() override
    {
        if (m_inner)
        {
            m_inner->betweenOps();
        }
    }

    // The activity log's lines, shared by the --log file and the wizard's log pane so both read the same:
    // one line per step ("" for DetailPrint, whose own text follows), then what happened at the end (warnings,
    // rollback, the result).
    static std::string stepLine(int index, int count, const std::string& detail);
    static std::vector<std::string> resultLines(const uds::RunResult& result, bool uninstall = false);

private:
    static void addSuccess(const uds::RunResult& result, bool uninstall, std::vector<std::string>* list);
    static void addRollback(const uds::RollbackReport& rollback, std::vector<std::string>* list);
    void write(const std::string& line);
    uds::Host* m_inner;
    std::string m_log;
    std::function<std::string(const std::string&)> m_redact;
};

} // namespace updraft::setup
