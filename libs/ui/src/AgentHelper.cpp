#include "updraft/ui/AgentHelper.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Elevated.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/TrustedPath.h"
#include "updraft/ui_style/Working.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QThreadPool>

namespace updraft::ui
{

using base::Elevated;
using base::Fs;

AgentHelper::Result AgentHelper::run(const Job& job)
{
    const auto fail = [](const std::string& why)
    {
        return Result
        {
            false,
            false,
            -1,
            why
        };
    };

    if (job.program.empty())
    {
        return fail("updraftd is not on this computer.");
    }

    const bool asks = job.everybody && !Elevated::isElevated();

    if (asks && !base::TrustedPath::onlyAdministratorsChange(job.program))
    {
        return fail(job.program + " could be changed by others than administrators, so it is not started as one.");
    }

    const QTemporaryDir dir; // only for this person, gone afterwards
    const std::string file = dir.filePath(QStringLiteral("request.json")).toStdString();

    std::string why;
    if (!dir.isValid() || !Fs::writeFileAtomic(file, job.text, Fs::Access::Private, &why))
    {
        return fail("Cannot write a temporary file: " + why);
    }

    std::vector<std::string> args{ job.verb };

    args.insert(args.end(), job.args.begin(), job.args.end());

    for (const std::string& a : { job.option, file, std::string("--sha256"), base::Crypto::sha256Hex(job.text) })
    {
        args.push_back(a);
    }

    if (!asks)
    {
        const auto result = base::Process::run(job.program, args);

        return { result.exitCode == 0, false, result.exitCode, base::Text::trimmed(result.output) };
    }

    const auto result = Elevated::run(job.program, args, false, job.prompt);
    return
    {
        result.ran && result.exitCode == 0, result.denied, result.exitCode,
        base::Text::trimmed(result.ran ? result.output : result.why)
    };
}

std::string AgentHelper::installed()
{
    const std::string beside = QCoreApplication::applicationDirPath().toStdString();
#ifdef _WIN32
    const std::vector<std::string> places{ beside + "/updraftd.exe" };
#else
    const std::vector<std::string> places
    {
#ifdef __APPLE__
                base::Platform::homeDir() + "/Library/Application Support/Updraft/agent/bin/updraftd", // Updraft Setup
#endif
                beside + "/updraftd",
                "/usr/local/bin/updraftd",
                "/usr/sbin/updraftd",
                "/usr/bin/updraftd",
                "/opt/updraft/bin/updraftd"
    };
#endif

    for (const std::string& p : places)
    {
        if (Fs::existsAny(p))
        {
            return p;
        }
    }

    return {};
}

bool AgentHelper::isOwn(const std::string& program)
{
#ifdef _WIN32
    return false; // the service is the whole computer's
#else
    return program.starts_with(base::Platform::homeDir() + "/");
#endif
}

void AgentHelper::start(const Run& run, Job job, std::function<void(const Result&)> then)
{
    auto runInBackground =
        [run, job = std::move(job), then = std::move(then), mark = ui_style::Working::instance()->begin()]() mutable
    {
        const Result result = run(job);

        // the mark goes along: it may end on the window's thread only
        auto tellResult = [then, result, mark = std::move(mark)]
        {
            then(result);
        };

        QMetaObject::invokeMethod(qApp, std::move(tellResult), Qt::QueuedConnection);
    };

    QThreadPool::globalInstance()->start(std::move(runInBackground));
}

} // namespace updraft::ui
