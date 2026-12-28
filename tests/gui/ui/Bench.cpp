#include "Bench.h"

#include "../support/QuickLook.h"
#include "SettingsPageAgent.h"
#include "updraft/agent/OwnFile.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/ui/TrayController.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <mutex>

using namespace updraft;

Bench::Bench(const QStringList& names)
    : client(names),
      notifier(&sink, &settings),
      win(&client, &notifier)
{
    const auto run = [this](const ui::AgentHelper::Job& job)
    {
        const std::lock_guard guard(lock);

        jobs.push_back(job);
        return refuse ? *refuse : apply(job);
    };

    desk()->setRun(run);

    const auto look = [](const std::string&)
    {
        return SettingsPageAgent::json(
            R"({"self_service.services":["cups","ssh"],"netboot.interface":["en0","en7"],"self_service.admin":["anna"],"terminal.shell":["/bin/zsh"],"os_packages.manager":["auto","brew"]})");
    };

    desk()->setLook(look);
    win.show();
    win.showPlace(ui::AgentDesk::Settings);
    test::QuickLook::settle();
}

QVariantMap Bench::row(const QString& path)
{
    for (const QVariantMap& r : desk()->rows()->rows())
    {
        if (r["key"] == path)
        {
            return r;
        }
    }

    return {};
}

ui::AgentHelper::Result Bench::apply(ui::AgentHelper::Job job)
{
    if (!job.everybody)
    {
        job.program = UPDRAFTD_EXE;
        return ui::AgentHelper::run(job);
    } // the real one, as this user

    std::string why;

    const auto edit = settings::SettingsEdit::parse(job.text, &why);
    if (edit)
    {
        why = agent::OwnFile::apply(job.args.at(1), *edit);
    }

    return { why.empty(), false, why.empty() ? 0 : 1, why };
}
