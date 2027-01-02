#include "KnownHere.h"

namespace updraft::ui
{

using base::Json;

QStringList KnownHere::namesOf(const char* path, const settings::SettingDrafts& drafts)
{
    QStringList out;

    if (const settings::SettingRow* row = drafts.find(path))
    {
        const Json all = drafts.now(*row).value; // it has to outlive the loop
        for (const auto& [name, value] : all.object())
        {
            out << QString::fromStdString(name);
        }
    }

    return out;
}

KnownHere::Answers KnownHere::of(const QString& path, const Json& looked, const settings::SettingDrafts& drafts)
{
    Answers all;

    if (path == u"vms.pools") // made of a template and a network that are set up here
    {
        all[QStringLiteral("template")] = namesOf("vms.templates", drafts);
        all[QStringLiteral("network")] = namesOf("vms.networks", drafts);
    }

    for (const auto& [setting, names] : looked.object())
    {
        QStringList words;

        for (const Json& n : names.array())
        {
            words << QString::fromStdString(n.asString());
        }

        if (path == QString::fromStdString(setting))
        {
            all[setting == "self_service.admin" ? QStringLiteral("=name") : QString()] = words;
        }

        if (setting == "netboot.address" && path == u"nearby")
        {
            all[QStringLiteral("serve.bind")] = words;
        }
    }

    return all;
}

} // namespace updraft::ui
