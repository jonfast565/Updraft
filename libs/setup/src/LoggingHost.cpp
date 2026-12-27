#include "updraft/setup/LoggingHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/LocalDateTime.h"
#include "updraft/base/LocalTime.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace updraft::setup
{

using namespace uds;
using base::Fs;

std::string LoggingHost::stepLine(int index, int count, const std::string& detail)
{
    if (detail.starts_with("DetailPrint"))
    {
        return {}; // the printed text itself is logged next
    }

    return "[" + std::to_string(index + 1) + "/" + std::to_string(std::max(count, index + 1)) + "] " + detail;
}

std::vector<std::string> LoggingHost::resultLines(const uds::RunResult& r, bool uninstall)
{
    std::vector<std::string> l;

    for (const std::string& w : r.warnings)
    {
        l.push_back("Warning: " + w);
    }

    if (r.ok)
    {
        l.push_back(std::string(uninstall ? "Removal" : "Installation") + " completed (" +
                    std::to_string(r.opsExecuted) + " operations).");

        if (r.rebootRequired)
        {
            l.push_back("A restart is needed to finish replacing files that were in use.");
        }

        for (const std::string& f : r.followUps)
        {
            if (f.starts_with("default-apps "))
            {
                l.push_back("To open its files by default, choose it in Settings > Default apps (" +
                            f.substr(f.find(' ') + 1) + ").");
            }
        }

        return l;
    }

    l.push_back(r.cancelled ? std::string("Cancelled.") : "Error: " + r.error);

    if (r.rolledBack || r.rollback.entriesUndone > 0)
    {
        l.push_back("Rolled back: " + std::to_string(r.rollback.entriesUndone) + " change(s) undone.");

        for (const std::string& w : r.rollback.warnings)
        {
            l.push_back("Rollback warning: " + w);
        }

        for (const std::string& i : r.rollback.irreversible)
        {
            l.push_back("Could not be undone: " + i);
        }
    }

    return l;
}

void LoggingHost::write(const std::string& line)
{
    if (m_log.empty())
    {
        return;
    }

    std::ofstream f(Fs::path(m_log), std::ios::app);

    if (!f)
    {
        return;
    }

    const base::LocalDateTime t = base::LocalTime::fromUtc(base::Time::now());
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%04d-%02d-%02dT%02d:%02d:%02d", t.year, t.month, t.day, t.hour, t.minute,
                  t.second);
    f << stamp << ' ' << (m_redact ? m_redact(line) : line) << '\n';
}

void LoggingHost::detail(const std::string& line)
{
    write(line);

    if (m_inner)
    {
        m_inner->detail(line);
    }
}

void LoggingHost::progress(int i, int n, const std::string& d)
{
    if (const std::string l = stepLine(i, n, d); !l.empty())
    {
        write(l);
    }

    if (m_inner)
    {
        m_inner->progress(i, n, d);
    }
}

std::string LoggingHost::messageBox(const std::string& type, const std::string& text, const std::string& sd)
{
    const std::string answer = m_inner ? m_inner->messageBox(type, text, sd) : sd;
    write("[" + type + "] " + text + " -> " + answer);
    return answer;
}

} // namespace updraft::setup
