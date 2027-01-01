#include "updraft/fleet_forms/ApproverText.h"

#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet_forms/SentCommand.h"
#include "updraft/results/RefusalWords.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>

namespace updraft::fleet_ui
{

using fleet::CommandAction;

QString ApproverText::of(const QJsonObject& result, const Trust& trust)
{
    fleet::ApprovedBy by;

    for (const QJsonValue& v : result.value(u"signers").toArray())
    {
        const std::string fp = v.toString().toStdString();
        if (fleet::KeyFingerprint::valid(fp))
        {
            by.approvers.push_back(fleet::Approver::of(trust, fp));
        }
    }

    return by.approvers.empty() ? QString() : QString::fromStdString(by.describe());
}

QString ApproverText::refusal(const QString& code)
{
    return QString::fromStdString(results::RefusalWords::of(code.toStdString()));
}

QString ApproverText::describe(const fleet::Command& c)
{
    QStringList names;

    if (c.action == CommandAction::Packages)
    {
        names << QString::fromStdString(fleet::Packages::describe(c.packages));
    }

    if (c.action == CommandAction::Vm)
    {
        for (const auto& v : c.vms.vms)
        {
            names << QString::fromStdString(fleet::Vms::opName(v.op) + " " + v.name);
        }
    }

    if (c.action == CommandAction::Collect)
    {
        names << QString::fromStdString(c.collect.describe());
    }

    if (c.action == CommandAction::Wake)
    {
        for (const auto& mac : c.wake.macs)
        {
            names << QString::fromStdString(mac);
        }
    }

    if (c.action == CommandAction::Macro)
    {
        names << QString::fromStdString(c.macro.name);
    }

    if (c.action == CommandAction::Message)
    {
        names << QString::fromStdString(c.message.title);
    }

    if (c.action == CommandAction::LocalAccount)
    {
        names << QString::fromStdString(c.localAccount.describe());
    }

    if (c.action == CommandAction::FileJob)
    {
        names << QString::fromStdString(c.fileJob.describe());
    }

    if (c.schedule)
    {
        names << QString::fromStdString(c.schedule->name + ", " + c.schedule->describe());
    }

    if (c.action == CommandAction::Job)
    {
        names << QString::fromStdString(c.job.describe());
    }

    QStringList hosts;

    for (const auto& p : c.netboot.profiles)
    {
        hosts << QString::fromStdString(p.hostname);
    }

    return SentCommand::describe(
    {
        { "action", QString::fromStdString(fleet::CommandCodec::actionName(c.action)) },
        { "product", QString::fromStdString(c.product) },
        { "version", QString::fromStdString(c.version) },
        { "file", QString::fromStdString(c.fetch.name) },
        { "hosts", hosts.join(QStringLiteral(", ")) },
        { "subject", names.join(QStringLiteral(", ")) }
    });
}

} // namespace updraft::fleet_ui
