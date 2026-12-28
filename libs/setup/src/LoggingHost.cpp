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

std::vector<std::string> LoggingHost::resultLines(const uds::RunResult& result, bool uninstall)
{
    std::vector<std::string> list;

    for (const std::string& warning : result.warnings)
    {
        list.push_back("Warning: " + warning);
    }

    if (result.ok)
    {
        addSuccess(result, uninstall, &list);
        return list;
    }

    list.push_back(result.cancelled ? std::string("Cancelled.") : "Error: " + result.error);

    if (result.rolledBack || result.rollback.entriesUndone > 0)
    {
        addRollback(result.rollback, &list);
    }

    return list;
}

void LoggingHost::addSuccess(const uds::RunResult& result, bool uninstall, std::vector<std::string>* list)
{
    list->push_back(std::string(uninstall ? "Removal" : "Installation") + " completed (" +
                    std::to_string(result.opsExecuted) + " operations).");

    if (result.rebootRequired)
    {
        list->push_back("A restart is needed to finish replacing files that were in use.");
    }

    for (const std::string& followUp : result.followUps)
    {
        if (followUp.starts_with("default-apps "))
        {
            list->push_back("To open its files by default, choose it in Settings > Default apps (" +
                            followUp.substr(followUp.find(' ') + 1) + ").");
        }
    }
}

void LoggingHost::addRollback(const uds::RollbackReport& rollback, std::vector<std::string>* list)
{
    list->push_back("Rolled back: " + std::to_string(rollback.entriesUndone) + " change(s) undone.");

    for (const std::string& warning : rollback.warnings)
    {
        list->push_back("Rollback warning: " + warning);
    }

    for (const std::string& what : rollback.irreversible)
    {
        list->push_back("Could not be undone: " + what);
    }
}

void LoggingHost::write(const std::string& line)
{
    if (m_log.empty())
    {
        return;
    }

    std::ofstream out(Fs::path(m_log), std::ios::app);

    if (!out)
    {
        return;
    }

    const base::LocalDateTime time = base::LocalTime::fromUtc(base::Time::now());
    char stamp[32];

    std::snprintf(stamp, sizeof stamp, "%04d-%02d-%02dT%02d:%02d:%02d", time.year, time.month, time.day, time.hour,
                  time.minute, time.second);
    out << stamp << ' ' << (m_redact ? m_redact(line) : line) << '\n';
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
    if (const std::string text = stepLine(i, n, d); !text.empty())
    {
        write(text);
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
