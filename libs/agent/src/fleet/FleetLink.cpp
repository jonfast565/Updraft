#include "FleetLink.h"

#include "../files/FileLine.h"

#include "ServerFinder.h"

#include "../StateDbReportStore.h"
#include "updraft/agent/TrustKeeper.h"

#include "../StateDbReportStore.h"
#include "updraft/agent/Enrollment.h"
#include "updraft/agent/Joining.h"
#include "updraft/agent/ReportOutbox.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/agent_config/WakeLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/io/ScopedHttpClient.h"

#include <algorithm>

namespace updraft::agent
{

FleetLink::FleetLink(const Around& around, Host host)
    : m_config(around.config),
      m_db(around.db),
      m_voice(around.voice),
      m_scheduler(around.scheduler),
      m_sharedHttp(around.http),
      m_trust(around.trust),
      m_host(std::move(host)),
      m_identity(std::make_unique<MachineIdentity>(m_config.stateDir)),
      m_finder(
          std::make_unique<ServerFinder>(ServerFinder::Around
          {
              m_config,
              m_trust,
              m_voice,
              m_scheduler,
              around.seek,
              [this]
              {
                  tryNow();
              }
          })),
      m_joining(std::make_unique<Joining>(*m_identity, std::make_unique<io::ScopedHttpClient>(m_sharedHttp),
                                          m_config.report.url, m_config.github.userAgent)),
      m_outbox(makeOutbox()),
      m_files(std::make_shared<FileLine>(m_scheduler, std::make_unique<io::ScopedHttpClient>(m_sharedHttp), *m_identity,
                                         FileLine::Options
                                         {
                                             m_config.report.url,
                                             m_config.github.userAgent
                                         }))
{}

FleetLink::~FleetLink() = default;

void FleetLink::open()
{
    m_finder->load();
}

void FleetLink::trustChanged()
{
    m_finder->trustChanged();
}

void FleetLink::tryNow()
{
    m_joinNotBefore = {};

    if (m_wake)
    {
        m_wake->again();
    }

    flushSoon();
}

std::shared_ptr<files::Shelf> FleetLink::shelf(const std::string& command) const
{
    return m_files->shelf(command);
}

std::string FleetLink::machine() const
{
    return m_trust.machineHash();
}

// The outbox keeps its records in the state db; commands in the server's answer go through handleCommands.
std::unique_ptr<ReportOutbox> FleetLink::makeOutbox()
{
    ReportOutbox::Hooks hooks;

    hooks.authorization = [this](const std::string& m, const std::string& u, const std::string& b)
    {
        return m_identity->authorization(m, u, b);
    };

    hooks.refused = [this](const base::Json& answer)
    {
        return refused(answer);
    };

    hooks.taken = [this](const base::Json& answer)
    {
        m_serverRefusal.clear();
        m_host.answered(answer);
    };

    hooks.fields = [this]
    {
        base::Json fields = m_host.fields();

        return fields.set("lacks", m_host.lacks().toJson()).object();
    };

    hooks.onTrust = [this](const std::string& json, const std::string& sigFile, const std::string& roots)
    {
        const std::int64_t before = m_trust.trust().serial();

        m_trust.take(json, sigFile, roots);
        m_host.trustTaken(m_trust.trust().serial() != before);
    };

    hooks.onCommands = [this](const base::Json& commands)
    {
        if (commands.isArray())
        {
            m_host.commands(commands);
        }
    };

    hooks.warn = [this](const std::string& m)
    {
        m_voice.log("warn", {}, m);
    };

    hooks.heard = [this](bool there)
    {
        m_finder->heard(there);
    };

    hooks.settled = [this](bool taken)
    {
        if (m_wake)
        {
            m_wake->reported(taken);
        }
    };

    ReportOutbox::Settings settings
    {
        m_config.report.url,
        m_config.github.userAgent,
        m_config.report.commands
    };

    if (m_config.report.url.empty())
    {
        settings.url.clear();
    }

    return std::make_unique<ReportOutbox>(std::make_unique<StateDbReportStore>(m_db),
                                          std::make_unique<io::ScopedHttpClient>(m_sharedHttp), std::move(settings),
                                          std::move(hooks));
}

// Why the server does not take this machine's requests. Whether to try once more.
bool FleetLink::refused(const base::Json& answer)
{
    const std::string& code = answer["code"].asString();

    if (const auto next = answer["next"].integer(); code == "behind" && next)
    {
        // this machine was set back to an earlier state
        m_identity->goOnFrom(*next);
        return true;
    }

    if (std::exchange(m_serverRefusal, code) != code)
    {
        m_voice.log("error", {}, "the fleet server refuses this machine: " + answer["message"].asString());
    }

    return false;
}

// Into the fleet with the code an installer left, or because someone ran `updraftd enroll` meanwhile.
void FleetLink::join()
{
    if (m_config.report.url.empty() || m_identity->joined() || m_joining->busy() ||
        std::chrono::steady_clock::now() < m_joinNotBefore)
    {
        return;
    }

    std::string why;

    if (!m_identity->load(&why))
    {
        return m_voice.log("error", {}, why);
    }

    const std::string file = m_config.stateDir + MachineIdentity::kCodeFile;
    const bool inFile = base::Fs::existsAny(file);

    if (m_identity->joined() || (!inFile && m_config.enrollCode.empty()))
    {
        return;
    }

    const auto code = inFile ? base::Fs::readFile(file, 256, &why) : std::optional(m_config.enrollCode);

    if (!code)
    {
        return m_voice.log("error", {}, why);
    }

    auto done = [this, file](const Joining::Result& r)
    {
        m_finder->heard(r.ok || !r.code.empty());

        if (!r.ok)
        {
            m_joinNotBefore = std::chrono::steady_clock::now() + std::chrono::minutes(5);
            return m_voice.record("warn", {}, "this machine could not join the fleet: " + r.message);
        }

        base::Fs::remove(file);
        m_voice.record("info", {}, "this machine has joined the fleet");

        const std::string left =
            m_config.enrollCode.empty() || m_config.file.empty() ? std::string() : Enrollment::dropCode(m_config.file);
        if (!left.empty())
        {
            m_voice.log("warn", {}, "the enrollment code is still in " + m_config.file + ": " + left);
        }

        m_config.enrollCode.clear();
        listen();
        flush();
    };

    m_joining->join(*code, machine(), std::move(done));
}

// With report.live: the server says at once when a command waits, and the usual report fetches it.
void FleetLink::listen()
{
    if (!m_config.report.live || !m_identity->joined() || m_wake)
    {
        return;
    }

    WakeLine::Hooks hooks;

    hooks.fields = [this]
    {
        return m_host.fields();
    };

    hooks.allowed = [this]
    {
        return m_host.mayListen();
    };

    hooks.wake = [this](std::optional<WakeLine::Clock::time_point> check)
    {
        m_host.hinted(check);
    };

    hooks.heard = [this](bool there)
    {
        m_finder->heard(there);
    };

    const auto authorizeRequest = [this](const std::string& m, const std::string& u, const std::string& b)
    {
        return m_identity->authorization(m, u, b);
    };

    m_wake =
        std::make_unique<WakeLine>(m_scheduler, std::make_unique<io::ScopedHttpClient>(m_sharedHttp),
                                   WakeLine::Settings
                                   {
                                       WakeLine::urlFor(m_config.report.url),
                                       m_config.github.userAgent,
                                       authorizeRequest,
                                       m_config.report.liveTransports
                                   },
                                   std::move(hooks));
    m_wake->start();
}

void FleetLink::renew(const base::Json& certificate)
{
    std::string why;
    if (certificate.isString() && !m_identity->keepCertificate(certificate.asString(), &why))
    {
        m_voice.log("warn", {}, why);
    }

    const auto done = [this](const Joining::Result& r)
    {
        m_voice.record(r.ok ? "info" : "warn", {},
                       r.ok ? "this machine has a new key" : "this machine could not renew its key: " + r.message);
    };

    m_joining->renewIfDue(base::Time::now(), done);
}

void FleetLink::queue(const base::Json& record)
{
    m_outbox->queue(record.dump());
    flushSoon();
}

void FleetLink::flush()
{
    join();
    m_outbox->flush();
}

void FleetLink::flushSoon()
{
    const auto now = [this]
    {
        flush();
    };

    m_scheduler.post(now);
}

} // namespace updraft::agent
