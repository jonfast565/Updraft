#include "FilesStart.h"

#include "updraft/agent/ReportOutbox.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/QueueRecord.h"
#include "updraft/fleet/Rights.h"
#include "updraft/model/DocumentKind.h"

#include <utility>

namespace updraft::agent
{

void FilesStart::start(const PartContext& c, RunningParts& parts, TrustKeeper& trust)
{
    if (!c.config.files.enabled)
    {
        return;
    }

    MachineFiles::Host host;

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.changed = [&c, &parts]
    {
        c.voice.event("workChanged");

        if (parts.fileJobs)
        {
            parts.fileJobs->look();
        }

        if (parts.queueReports)
        {
            parts.queueReports->changed();
        }
    };

    host.allowed = [&trust](const files::Operation& op)
    {
        return allowed(trust.trust(), op);
    };

    parts.files = std::make_unique<MachineFiles>(
        c.scheduler,
        MachineFiles::Options
        {
            c.config.files,
            c.config.stateDir + "/files.json",
            own(c.config),
            c.config.buildFolder
        },
        std::move(host));

    if (!c.config.report.url.empty() && c.config.report.commands)
    {
        startJobs(c, parts);
        parts.queueReports = makeReports(c, parts, trust);
    }
}

void FilesStart::startJobs(const PartContext& c, RunningParts& parts)
{
    constexpr const char* kKept = "files.jobs";
    FileJobs::Host host;

    host.shelf = [&c](const std::string& command)
    {
        return c.link.shelf(command);
    };

    host.load = [&c]
    {
        return c.db.setting(kKept);
    };

    host.keep = [&c](const std::string& text)
    {
        c.db.setSetting(kKept, text);
    };

    host.sign = [&c](std::string_view text)
    {
        return c.link.identity().sign(DocumentKind::Files, text);
    };

    host.ended = [&c](const std::string& command, const std::string& outcome, const std::string& code)
    {
        c.told->ended(command, outcome, code);
    };

    host.machine = c.link.machine();
    parts.fileJobs = std::make_shared<FileJobs>(c.scheduler, *parts.files, std::move(host));
    parts.fileJobs->begin();
}

std::unique_ptr<QueueReports> FilesStart::makeReports(const PartContext& c, const RunningParts& parts,
                                                      TrustKeeper& trust)
{
    QueueReports::Host host;

    host.rows = [&parts]
    {
        return parts.files->rows();
    };

    host.readers = [&trust]
    {
        return fleet::QueueRecord::readers(trust.trust(), base::Time::now());
    };

    host.sign = [&c](std::string_view text)
    {
        return c.link.identity().sign(DocumentKind::Files, text);
    };

    host.ready = [&c]
    {
        return c.link.outbox().pending() == 0;
    };

    host.send = [&c](const base::Json& record)
    {
        c.link.queue(record);
    };

    host.machine = c.link.machine();
    return std::make_unique<QueueReports>(c.scheduler, std::move(host));
}

std::vector<std::string> FilesStart::own(const AgentConfig& c)
{
    std::vector<std::string> all
    {
        c.stateDir, base::AppPaths::stateDir(Scope::System), base::AppPaths::stateDir(Scope::User)
    };

    if (!c.file.empty())
    {
        all.push_back(c.file);
    }

    return all;
}

bool FilesStart::allowed(const Trust& trust, const files::Operation& op)
{
    const Account* account = trust.file() ? trust.file()->find(op.account) : nullptr;

    const auto action = op.command.empty() ? fleet::CommandAction::Files : fleet::CommandAction::FileJob;

    return account && fleet::Rights::may(*account, action);
}

} // namespace updraft::agent
