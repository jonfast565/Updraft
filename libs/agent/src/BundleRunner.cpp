#include "updraft/agent/BundleRunner.h"

#include "updraft/base/Crypto.h"
#include "updraft/bundle/BundleMaker.h"

#include <algorithm>

namespace updraft::agent {

BundleRunner::BundleRunner(io::Scheduler &scheduler, Options options, Host host) : m_scheduler(scheduler), m_opt(std::move(options)), m_host(std::move(host)) {}

BundleRunner::~BundleRunner()
{
    *m_alive = false;
    m_cancel = true;
    if (m_worker.joinable()) m_worker.join();
}

std::string BundleRunner::refusal(const fleet::Collect &c) const
{
    for (const std::string &n : c.names) if (!m_opt.config.entries.count(n)) return "not-allowed";
    return idle() ? "" : "busy";
}

std::string BundleRunner::start(const std::string &id, const fleet::Collect &c)
{
    if (const std::string why = refusal(c); !why.empty()) return why;
    if (m_worker.joinable()) m_worker.join();   // the last one has already posted its result
    m_id = id;
    m_seq = 0;
    m_cancel = false;
    m_host.running(id);
    bundle::BundleMaker::Options o;
    o.entries = m_opt.config.entries;
    o.command = id;
    o.machine = m_opt.machine;
    o.never = m_opt.stateDir;
    o.maxSealed = std::size_t(m_opt.config.maxKib) * 1024;
    o.cancel = &m_cancel;
    m_worker = std::thread([this, o = std::move(o), c, alive = m_alive] {
        auto r = bundle::BundleMaker::make(c, o);
        m_scheduler.post([this, alive, made = Made{r.code, std::move(r.sealed), std::move(r.summary)}] { if (*alive) done(made); });
    });
    return {};
}

void BundleRunner::done(const Made &made)
{
    const std::string id = m_id;
    if (!made.summary.empty()) m_host.chunk(id, {++m_seq, "out", made.summary});
    const std::string code = !made.code.empty() ? made.code : m_cancel ? "cancelled" : send(made.sealed);
    m_id.clear();
    m_host.running({});
    m_host.result(id, code.empty() ? "applied" : "failed", code);
}

// All of it or nothing: a full outbox would push the oldest reports out.
std::string BundleRunner::send(const std::string &sealed)
{
    const std::size_t pieces = (sealed.size() + kPiece - 1) / kPiece;
    if (std::int64_t(pieces) + 50 > m_host.room()) return "backlog";
    for (std::size_t at = 0; at < sealed.size(); at += kPiece)
        m_host.chunk(m_id, {++m_seq, "file", base::Crypto::toBase64(std::string_view(sealed).substr(at, kPiece))});
    return {};
}

void BundleRunner::interrupted(const std::string &id)
{
    m_host.running({});
    if (!id.empty()) m_host.result(id, "failed", "interrupted");
}

} // namespace updraft::agent
