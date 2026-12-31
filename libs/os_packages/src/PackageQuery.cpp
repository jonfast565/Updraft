#include "updraft/os_packages/PackageQuery.h"

namespace updraft::os_packages
{

std::optional<base::Process::Outcome> PackageQuery::run(const PackageManager::Argv& argv, int timeoutMs) const
{
    const std::string program = argv.empty() ? std::string() : PackageManager::find(argv[0], m_manager.folders(m_dirs));

    if (program.empty())
    {
        return std::nullopt;
    }

    base::Process::Options options;
    options.timeoutMs = timeoutMs;
    options.mergeStderr = false;
    options.discardStderr = true;
    options.environment = m_manager.environment();
#ifndef _WIN32
    options.workingDir = "/";
#endif

    const auto outcome = base::Process::run(program, { argv.begin() + 1, argv.end() }, options);

    return outcome.started && !outcome.timedOut && !outcome.crashed ? std::optional(outcome) : std::nullopt;
}

std::optional<std::string> PackageQuery::installed(const std::string& name) const
{
    const auto said = run(m_manager.query(name));

    return said ? m_manager.versionFrom(said->output, said->exitCode, name) : std::nullopt;
}

std::optional<bool> PackageQuery::older(const std::string& a, const std::string& b) const
{
    if (PackageManager::sameVersion(a, b))
    {
        return false;
    }

    if (m_manager.lacksEpoch(a, b))
    {
        return std::nullopt;
    }

    if (const auto epochs = m_manager.compareEpochs(a, b); epochs && *epochs != 0)
    {
        return *epochs < 0;
    }

    const auto argv = m_manager.compare(m_manager.afterEpoch(a), m_manager.afterEpoch(b));
    std::optional<int> order;

    if (argv.empty())
    {
        order = PackageManager::compareNumbers(a, b);
    }
    else if (const auto said = run(argv))
    {
        order = m_manager.compareFrom(said->output, said->exitCode);
    }

    return order ? std::optional(*order < 0) : std::nullopt;
}

std::optional<int> PackageQuery::waiting() const
{
    const auto said = run(m_manager.waiting());

    return said ? m_manager.waitingFrom(said->output, said->exitCode).count : std::nullopt;
}

} // namespace updraft::os_packages
