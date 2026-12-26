#include "updraft/agent/PackageProducts.h"

#include <utility>

namespace updraft::agent {

PackageProducts::PackageProducts(PackageRunner &runner, std::vector<ProductConfig> products, std::vector<std::string> dirs, Host host)
    : m_runner(runner), m_products(std::move(products)), m_dirs(std::move(dirs)), m_host(std::move(host))
{
}

void PackageProducts::apply(const Policy &policy, const std::function<ResolveContext(const ProductConfig &)> &contextFor, const Gates &gates)
{
    for (const ProductConfig &pc : m_products) consider(pc, policy.packageTarget(contextFor(pc)), gates);
}

// Nothing runs twice at once, outside its gates, or more often than retryMinutes for the same target; a target whose
// health check failed is not tried again until the policy names another.
void PackageProducts::consider(const ProductConfig &pc, const PackageTarget &target, const Gates &gates)
{
    const auto kind = m_runner.kind();
    if (target.version.empty() || !kind || m_runner.holdsLabel(pc.name)) return;
    if (!gates.deferral.empty() || (!pc.installSchedule.empty() && !pc.installSchedule.allows(gates.now))) return;
    if (m_host.setting(badKey(pc.name)) == target.version) return;
    const auto last = m_attempts.find(pc.name);
    if (last != m_attempts.end() && last->second.target == target.version && gates.now - last->second.at < std::chrono::minutes(gates.retryMinutes)) return;
    const auto move = moveFor(pc, target);
    if (!move) return m_host.log("warn", pc.name, "cannot tell which version of " + pc.package + " is installed");
    if (!move->from.empty() && m_host.setting(hadKey(pc.name)) != move->from) m_host.setSetting(hadKey(pc.name), move->from);
    if (!move->wanted || (!move->latest && PackageManager::sameVersion(move->from, move->to))) return;
    if (!move->held.empty()) {
        if (std::exchange(m_said[pc.name], move->held) != move->held) m_host.log("warn", pc.name, pc.package + " stays as it is: " + move->held);
        return;
    }
    m_said.erase(pc.name);
    if (const std::string why = submit(pc, *move, gates.now, {}); !why.empty()) return m_host.log("warn", pc.name, pc.package + " cannot be installed: " + why);
    m_host.log("info", pc.name, std::string(move->downgrade ? "going back" : "updating") + " " + pc.package + " " + (move->from.empty() ? "(none)" : move->from) + " -> " +
                                    target.version + " (" + target.reason + ")");
}

std::string PackageProducts::installNow(const ProductConfig &pc, const PackageTarget &target, base::TimePoint now, PackageRunner::Done done)
{
    if (!m_runner.kind()) return "no-manager";
    if (target.version.empty()) return "no-version";
    if (m_runner.holdsLabel(pc.name)) return "busy";
    const auto move = moveFor(pc, target);
    if (move && !move->held.empty()) return "goes-back";
    return move ? submit(pc, *move, now, std::move(done)) : "unknown";
}

// "" when it is newer, or a person allowed going back. Two versions that can't be compared count as going back: not known is no.
std::string PackageProducts::heldBack(const ProductConfig &pc, const Move &m) const
{
    const std::string had = m.from.empty() ? m_host.setting(hadKey(pc.name)) : m.from;
    if (had.empty() || m.latest || PackageManager::sameVersion(had, m.to)) return {};
    const auto older = [this](const std::string &a, const std::string &b) { return PackageJob::older(*m_runner.kind(), a, b, m_dirs); };
    if (!older(m.to, had).value_or(true)) return {};
    return m_host.mayGoBack && m_host.mayGoBack(pc.name, had, m.to, older) ? std::string() : GoingBack::reason(had, m.to);
}

std::optional<PackageProducts::Move> PackageProducts::moveFor(const ProductConfig &pc, const PackageTarget &target) const
{
    const PackageManager::Kind kind = *m_runner.kind();
    const auto installed = PackageJob::installed(kind, pc.package, m_dirs);
    if (!installed) return std::nullopt;
    Move m{*installed, target.version, target.version == "latest"};
    m.wanted = !m_host.installed || m_host.installed(pc.name, *installed);
    m.downgrade = !m.latest && !m.from.empty() && PackageJob::older(kind, m.to, m.from, m_dirs).value_or(false);
    m.held = heldBack(pc, m);
    return m;
}

std::string PackageProducts::submit(const ProductConfig &pc, const Move &move, base::TimePoint now, PackageRunner::Done done)
{
    PackageRunner::Extras x;
    x.refreshFirst = move.latest;
    x.downgrade = move.downgrade;
    x.healthCheck = pc.healthCheck;
    x.healthCheckTimeoutMs = pc.healthCheckTimeoutMs;
    const fleet::Packages p{fleet::Packages::Op::Install, {{pc.package, move.latest ? std::string() : move.to}}};
    const auto finished = [this, pc, move, done = std::move(done)](const PackageJob::Result &r) {
        onInstalled(pc, move.from, move.to, r);
        if (done) done(r);
    };
    if (!m_runner.submit(pc.name, p, x, finished)) return m_runner.refusal(p);
    m_attempts[pc.name] = {move.to, now};
    return {};
}

void PackageProducts::onInstalled(const ProductConfig &pc, const std::string &from, const std::string &target, const PackageJob::Result &r)
{
    const std::string now = r.versions.contains(pc.package) ? r.versions.at(pc.package) : std::string();
    if (m_host.installed && r.versions.contains(pc.package)) m_host.installed(pc.name, now);
    if (r.outcome == "applied") {
        if (!now.empty()) m_host.setSetting(hadKey(pc.name), now);
        m_host.setSetting(badKey(pc.name), {});
        return m_host.log("info", pc.name, pc.package + " is at " + now + (now == from ? " (already)" : " (was " + (from.empty() ? std::string("none") : from) + ")"));
    }
    m_host.log("warn", pc.name, pc.package + " " + target + ": " + r.code + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    if (r.code != "health") return;   // the tool's own failures are tried again later
    m_host.setSetting(badKey(pc.name), target);
    rollBack(pc, from, r.detail);
}

// Back to the version installed before, downgrade allowed and not health-gated (that could flap between two versions).
void PackageProducts::rollBack(const ProductConfig &pc, const std::string &from, const std::string &why)
{
    if (from.empty()) return m_host.log("warn", pc.name, why + "; it was not installed before, so it stays");
    PackageRunner::Extras x;
    x.downgrade = true;
    const fleet::Packages p{fleet::Packages::Op::Install, {{pc.package, from}}};
    const bool queued = m_runner.submit(pc.name, p, x, [this, pc, from](const PackageJob::Result &r) {
        if (r.outcome == "applied") return m_host.log("info", pc.name, "rolled back " + pc.package + " to " + from);
        m_host.log("error", pc.name, "rollback-unavailable: " + pc.package + " " + from + " could not be installed again (" + r.code +
                                         (r.detail.empty() ? "" : ": " + r.detail) + "); it may no longer be in the repositories");
    });
    if (!queued) m_host.log("error", pc.name, "rollback-unavailable: " + m_runner.refusal(p));
}

} // namespace updraft::agent
