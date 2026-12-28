#include "updraft/agent/PackageProducts.h"

#include <memory>
#include <utility>

namespace updraft::agent
{

PackageProducts::PackageProducts(PackageRunner& runner, std::vector<ProductConfig> products,
                                 std::vector<std::string> dirs, Host host)
    : m_runner(runner),
      m_products(std::move(products)),
      m_dirs(std::move(dirs)),
      m_host(std::move(host))
{}

void PackageProducts::apply(const Policy& policy, const std::function<ResolveContext(const ProductConfig&)>& contextFor,
                            const Gates& gates)
{
    for (const ProductConfig& pc : m_products)
    {
        consider(pc, policy.packageTarget(contextFor(pc)), gates);
    }
}

// Nothing runs twice at once, outside its gates, or more often than retryMinutes for the same target; a target whose
// health check failed is not tried again until the policy names another.
void PackageProducts::consider(const ProductConfig& pc, const PackageTarget& target, const Gates& gates)
{
    const auto kind = m_runner.kind();
    if (!kind || m_runner.holdsLabel(pc.name))
    {
        return;
    }

    const auto installed = installedNow(pc); // before the gates: whoever signs the policy decides about those

    if (target.version.empty())
    {
        return;
    }

    if (!gates.deferral.empty() || (!pc.installSchedule.empty() && !pc.installSchedule.allows(gates.now)))
    {
        return;
    }

    if (m_host.setting(badKey(pc.name)) == target.version)
    {
        return;
    }

    const auto last = m_attempts.find(pc.name);
    if (last != m_attempts.end() && last->second.target == target.version &&
        gates.now - last->second.at < std::chrono::minutes(gates.retryMinutes))
    {
        return;
    }

    if (!installed)
    {
        return m_host.log("warn", pc.name, "cannot tell which version of " + pc.package + " is installed");
    }

    const Move move = moveFor(pc, *installed, target.version);

    if (!move.wanted || (!move.latest && PackageManager::sameVersion(move.from, move.to)))
    {
        return;
    }

    if (!move.held.empty())
    {
        if (std::exchange(m_said[pc.name], move.held) != move.held)
        {
            m_host.log("warn", pc.name, pc.package + " stays as it is: " + move.held);
        }

        return;
    }

    m_said.erase(pc.name);

    if (const std::string why = submit(pc, move, gates.now, {}); !why.empty())
    {
        return m_host.log("warn", pc.name, pc.package + " cannot be installed: " + why);
    }

    m_host.log("info", pc.name,
               std::string(move.downgrade ? "going back" : "updating") + " " + pc.package + " " +
                   (move.from.empty() ? "(none)" : move.from) + " -> " + target.version + " (" + target.reason + ")");
}

std::string PackageProducts::installNow(const ProductConfig& pc, const PackageTarget& target, base::TimePoint now,
                                        PackageRunner::Done done)
{
    if (!m_runner.kind())
    {
        return "no-manager";
    }

    if (target.version.empty())
    {
        return "no-version";
    }

    if (m_runner.holdsLabel(pc.name))
    {
        return "busy";
    }

    const auto installed = installedNow(pc);

    if (!installed)
    {
        return "unknown";
    }

    const Move move = moveFor(pc, *installed, target.version);

    return move.held.empty() ? submit(pc, move, now, std::move(done)) : "goes-back";
}

// "" when it is newer, or a person allowed going back. Two versions that can't be compared count as going back: not
// known is no.
std::string PackageProducts::heldBack(const ProductConfig& pc, const Move& m) const
{
    const std::string had = m.from.empty() ? m_host.setting(hadKey(pc.name)) : m.from;

    if (had.empty() || m.latest || PackageManager::sameVersion(had, m.to))
    {
        return {};
    }

    const auto older = [this](const std::string& a, const std::string& b)
    {
        return PackageJob::older(*m_runner.kind(), a, b, m_dirs);
    };

    if (!older(m.to, had).value_or(true) || (m_host.mayGoBack && m_host.mayGoBack(pc, had, m.to, older)))
    {
        return {};
    }

    const bool epoch = PackageManager::lacksEpoch(*m_runner.kind(), m.to, had);

    return epoch ? "the policy names " + m.to + " without its epoch, and " + had + " has one: write it as in " + had
                 : GoingBack::reason(had, m.to);
}

std::optional<std::string> PackageProducts::installedNow(const ProductConfig& pc) const
{
    const auto installed = PackageJob::installed(*m_runner.kind(), pc.package, m_dirs);

    if (installed && !installed->empty() && m_host.setting(hadKey(pc.name)) != *installed)
    {
        m_host.setSetting(hadKey(pc.name), *installed);
    }

    return installed;
}

PackageProducts::Move PackageProducts::moveFor(const ProductConfig& pc, const std::string& installed,
                                               const std::string& target) const
{
    const PackageManager::Kind kind = *m_runner.kind();

    Move move
    {
        installed,
        target,
        target == "latest"
    };

    move.wanted = !m_host.installed || m_host.installed(pc.name, installed);
    move.downgrade =
        !move.latest && !move.from.empty() && PackageJob::older(kind, move.to, move.from, m_dirs).value_or(false);
    move.held = heldBack(pc, move);
    return move;
}

std::string PackageProducts::submit(const ProductConfig& pc, const Move& move, base::TimePoint now,
                                    PackageRunner::Done done)
{
    PackageRunner::Extras extras;
    extras.refreshFirst = move.latest;
    extras.downgrade = move.downgrade;
    extras.healthCheck = pc.healthCheck;
    extras.healthCheckTimeoutMs = pc.healthCheckTimeoutMs;

    const fleet::Packages packages
    {
        fleet::Packages::Op::Install,
        { { pc.package, move.latest ? std::string() : move.to } }
    };

    const auto from = std::make_shared<std::string>(move.from);

    extras.again = [this, pc, from, to = move.to](PackageRunner::Extras& mine) -> std::string
    {
        const auto installed = installedNow(pc);

        if (!installed)
        {
            return "unknown";
        }

        const Move now = moveFor(pc, *installed, to);
        *from = now.from;

        mine.downgrade = now.downgrade;
        return now.held.empty() ? "" : "goes-back";
    };

    const auto finished = [this, pc, from, to = move.to, done = std::move(done)](const PackageJob::Result& r)
    {
        onInstalled(pc, *from, to, r);

        if (done)
        {
            done(r);
        }
    };

    if (!m_runner.submit(pc.name, packages, extras, finished))
    {
        return m_runner.refusal(packages);
    }

    m_attempts[pc.name] = { move.to, now };
    return {};
}

void PackageProducts::onInstalled(const ProductConfig& pc, const std::string& from, const std::string& target,
                                  const PackageJob::Result& r)
{
    const std::string now = r.versions.contains(pc.package) ? r.versions.at(pc.package) : std::string();

    if (m_host.installed && r.versions.contains(pc.package))
    {
        m_host.installed(pc.name, now);
    }

    if (r.outcome == "applied")
    {
        if (!now.empty())
        {
            m_host.setSetting(hadKey(pc.name), now);
        }

        m_host.setSetting(badKey(pc.name), {});
        return m_host.log(
            "info", pc.name,
            pc.package + " is at " + now +
                (now == from ? " (already)" : " (was " + (from.empty() ? std::string("none") : from) + ")"));
    }

    m_host.log("warn", pc.name,
               pc.package + " " + target + ": " + r.code + (r.detail.empty() ? "" : " (" + r.detail + ")"));

    if (r.code != "health")
    {
        return; // the tool's own failures are tried again later
    }

    m_host.setSetting(badKey(pc.name), target);
    rollBack(pc, from, r.detail);
}

// Back to the version installed before, downgrade allowed and not health-gated (that could flap between two versions).
void PackageProducts::rollBack(const ProductConfig& pc, const std::string& from, const std::string& why)
{
    if (from.empty())
    {
        return m_host.log("warn", pc.name, why + "; it was not installed before, so it stays");
    }

    PackageRunner::Extras extras;
    extras.downgrade = true;

    const fleet::Packages packages
    {
        fleet::Packages::Op::Install,
        { { pc.package, from } }
    };

    auto done = [this, pc, from](const PackageJob::Result& r)
    {
        if (r.outcome == "applied")
        {
            return m_host.log("info", pc.name, "rolled back " + pc.package + " to " + from);
        }

        m_host.log("error", pc.name,
                   "rollback-unavailable: " + pc.package + " " + from + " could not be installed again (" + r.code +
                       (r.detail.empty() ? "" : ": " + r.detail) + "); it may no longer be in the repositories");
    };

    const bool queued = m_runner.submit(pc.name, packages, extras, std::move(done));
    if (!queued)
    {
        m_host.log("error", pc.name, "rollback-unavailable: " + m_runner.refusal(packages));
    }
}

} // namespace updraft::agent
