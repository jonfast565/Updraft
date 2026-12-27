#include "ResultsCommandRunner.h"

#include "ResultsCommand.h"
#include "updraft/results/ResultFile.h"

#include <chrono>
#include <cstdio>
#include <iostream>

using namespace updraft;

int ResultsCommandRunner::run(int ring)
{
    const bool wait = m_p.isSet("wait");

    if (wait && m_p.isSet("timeout"))
    {
        m_deadline = Clock::now() + std::chrono::seconds(*ResultsCommand::seconds(m_p.value("timeout")));
    }

    m_collector.onRound = [this, wait]
    {
        const results::Report& r = m_collector.report();
        const auto matches = [](const results::Push& p)
        {
            return p.expired;
        };

        const bool nobody = r.rows.empty() && !r.pushes.empty() && std::ranges::all_of(r.pushes, matches);
        if (m_collector.refused() || !wait || (m_collector.problem().empty() && (r.complete() || nobody)))
        {
            m_admin.loop().stop();
            return;
        }

        say();

        if (m_deadline && Clock::now() >= *m_deadline)
        {
            m_timedOut = true;
            m_admin.loop().stop();
            return;
        }

        const auto callback = [this]
        {
            m_collector.poll();
        };

        m_admin.loop().after(std::chrono::seconds(kEverySeconds), callback);
    };

    m_collector.poll();
    m_admin.loop().run();

    if (m_collector.refused() || (m_collector.report().pushes.empty() && !m_collector.problem().empty()))
    {
        std::cerr << "error: " << m_collector.problem() << "\n";
        return kFail;
    }

    const int rc = write(ring);
    if (rc != 0)
    {
        return rc;
    }

    if (m_timedOut)
    {
        std::cerr << "stopped waiting: " << m_collector.report().summary().progress() << "\n";
        return results::Report::kTimedOut;
    }

    return m_collector.report().exitCode(ring);
}

void ResultsCommandRunner::say()
{
    const std::string now =
        m_collector.problem().empty() ? m_collector.report().summary().progress() : m_collector.problem();

    if (now != m_said)
    {
        std::cerr << now << "\n";
    }

    m_said = now;
}

int ResultsCommandRunner::write(int ring) const
{
    results::ResultFile::Options o;
    o.format = *results::ResultFile::formatFromName(m_p.isSet("format") ? m_p.value("format") : "text");
    o.grouped = m_p.isSet(m_groupOption);
    o.raw = m_p.isSet("raw");

    o.ignore =
    {
        m_p.isSet("ignore-blanks"), m_p.isSet("ignore-names"), results::IgnoreRules::parse(m_p.value("ignore"))
    };

    const results::Report& r = m_collector.report();

    for (std::size_t i = 0; ring >= 0 && i < r.rows.size(); ++i)
    {
        if (r.rows[i].ring == ring)
        {
            o.which.push_back(i);
        }
    }

    if (ring >= 0 && o.which.empty())
    {
        std::cerr << "error: that ring has no machines to show\n";
        return kFail;
    }

    if (!m_p.isSet("out"))
    {
        const auto printText = [](std::string_view s)
        {
            return std::fwrite(s.data(), 1, s.size(), stdout) == s.size();
        };

        results::ResultFile::write(r, *m_collector.texts(), o, printText);
        std::fflush(stdout);
        return 0;
    }

    std::string why;
    if (!results::ResultFile::save(m_p.value("out"), r, *m_collector.texts(), o, &why))
    {
        std::cerr << "error: --out: " << why << "\n";
        return kFail;
    }

    std::cerr << "saved to " << m_p.value("out") << ", readable only by you: output can hold secrets\n";
    return 0;
}
