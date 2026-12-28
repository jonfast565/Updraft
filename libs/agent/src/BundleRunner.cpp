#include "updraft/agent/BundleRunner.h"

#include "updraft/base/Crypto.h"
#include "updraft/bundle/BundleMaker.h"

#include <algorithm>

namespace updraft::agent
{

BundleRunner::BundleRunner(io::Scheduler& scheduler, Options options, Host host)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host))
{}

BundleRunner::~BundleRunner()
{
    *m_alive = false;

    m_cancel = true;

    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

std::string BundleRunner::refusal(const fleet::Collect& c) const
{
    if (!c.names.empty() && !m_opt.config.enabled)
    {
        return "collect-off";
    }

    for (const std::string& vm : c.vms)
    {
        if (const std::string why = m_host.picture ? m_host.picture(vm, nullptr) : "pictures-off"; !why.empty())
        {
            return why;
        }
    }

    for (const std::string& n : c.names)
    {
        if (!m_opt.config.entries.count(n))
        {
            return "not-listed";
        }
    }

    return idle() ? "" : "busy";
}

std::string BundleRunner::start(const std::string& id, const fleet::Collect& c, std::vector<std::string> readers)
{
    if (const std::string why = refusal(c); !why.empty())
    {
        return why;
    }

    if (!m_opt.identity || !m_opt.identity->joined())
    {
        return "key";
    }

    if (m_worker.joinable())
    {
        m_worker.join(); // the last one has already posted its result
    }

    m_id = id;
    m_seq = 0;
    m_cancel = false;
    m_host.running(id);

    bundle::BundleMaker::Options options;
    options.entries = m_opt.config.entries;
    options.command = id;
    options.machine = m_opt.machine;
    options.never = m_opt.stateDir;
    options.readers = std::move(readers);

    options.sign = [me = MachineIdentity(*m_opt.identity)](std::string_view text)
    {
        return me.sign(DocumentKind::Output, text);
    }; // a copy: it is another thread's

    options.maxSealed = std::size_t(m_opt.config.maxKib) * 1024;
    options.cancel = &m_cancel;

    Pictures pictures;

    for (const std::string& vm : c.vms)
    {
        (void)m_host.picture(vm, &pictures[vm]);
    }

    auto work = [this, options = std::move(options), pictures = std::move(pictures), wanted = fleet::Collect(c),
                 alive = m_alive]() mutable
    {
        std::string missed;

        if (!pictures.empty())
        {
            // else the owner may have a file list of that name
            missed = take(pictures, m_cancel, &options.whole[fleet::Collect::kPictures]);
            wanted.names.push_back(fleet::Collect::kPictures);
        }

        auto otherMade = bundle::BundleMaker::make(wanted, options);
        otherMade.summary = missed + otherMade.summary;

        deliver({ otherMade.code, std::move(otherMade.sealed), std::move(otherMade.summary) }, alive);
    };

    m_worker = std::thread(std::move(work));
    return {};
}

// The pictures by file name, and a line for each VM that gave none.
std::string BundleRunner::take(const Pictures& pictures, const std::atomic<bool>& cancel,
                               std::map<std::string, std::string>* files)
{
    std::string missed;

    for (const auto& [vm, picture] : pictures)
    {
        if (cancel)
        {
            return missed;
        }

        std::string image;
        const std::string why = picture(&image);
        if (why.empty())
        {
            (*files)[vm + "." + VmRunner::pictureType(image)] = std::move(image);
        }
        else
        {
            missed += vm + ": no picture: " + why + "\n";
        }
    }

    return missed;
}

void BundleRunner::deliver(Made made, const std::shared_ptr<bool>& alive)
{
    auto finish = [this, alive, made = std::move(made)]
    {
        if (*alive)
        {
            done(made);
        }
    };

    m_scheduler.post(std::move(finish));
}

void BundleRunner::done(const Made& made)
{
    const std::string id = m_id;

    if (!made.summary.empty())
    {
        m_host.chunk(id, { ++m_seq, "out", made.summary });
    }

    const std::string code = !made.code.empty() ? made.code : m_cancel ? "cancelled" : send(made.sealed);

    m_id.clear();
    m_host.running({});
    m_host.result(id, code.empty() ? "applied" : "failed", code);
}

// All of it or nothing: a full outbox would push the oldest reports out.
std::string BundleRunner::send(const std::string& sealed)
{
    const std::size_t pieces = (sealed.size() + kPiece - 1) / kPiece;
    if (std::int64_t(pieces) + 50 > m_host.room())
    {
        return "backlog";
    }

    for (std::size_t at = 0; at < sealed.size(); at += kPiece)
    {
        m_host.chunk(m_id, { ++m_seq, "file", base::Crypto::toBase64(std::string_view(sealed).substr(at, kPiece)) });
    }

    return {};
}

void BundleRunner::interrupted(const std::string& id)
{
    m_host.running({});

    if (!id.empty())
    {
        m_host.result(id, "failed", "interrupted");
    }
}

} // namespace updraft::agent
