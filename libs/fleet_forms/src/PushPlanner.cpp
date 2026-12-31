#include "updraft/fleet_forms/PushPlanner.h"

#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/PushPlan.h"

#include "updraft/base/Process.h"
#include "updraft/base/Version.h"
#include "updraft/qt_convert/QtVersion.h"

#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::CommandAction;

namespace
{

bool inTarget(const QJsonObject& m, const PushTarget& t)
{
    if (t.all)
    {
        return true;
    }

    const auto has = [](const std::vector<std::string>& v, const QString& x)
    {
        return std::ranges::find(v, x.toStdString()) != v.end();
    };

    if (has(t.machines, m.value(u"id").toString()))
    {
        return true;
    }

    for (const QJsonValue& g : m.value(u"host_groups").toArray())
    {
        if (has(t.groups, g.toString()))
        {
            return true;
        }
    }

    return false;
}

} // namespace

QString PushPlanner::installedOf(const QJsonObject& m, const QString& product, bool* runs)
{
    for (const QJsonValue& v : m.value(u"products").toArray())
    {
        if (v.toObject().value(u"product").toString() == product)
        {
            *runs = true;

            return v.toObject().value(u"installed").toString();
        }
    }

    *runs = false;

    return {};
}

PushPlan PushPlanner::plan(const QJsonArray& machines, CommandAction action, const QString& product,
                           const QString& version, const PushTarget& target)
{
    PushPlan out;

    for (const QJsonValue& value : machines)
    {
        const QJsonObject machine = value.toObject();

        if (!inTarget(machine, target))
        {
            continue;
        }

        const QString id = machine.value(u"id").toString();

        const QString why = needsProduct(action) ? whySkipped(machine, action, product, version) : QString();
        if (!why.isEmpty())
        {
            out.skipped.append({ id, MachinesModel::displayName(machine), why });
            continue;
        }

        const QString presence = machine.value(u"presence").toString();

        (presence == u"Offline" || presence == u"NeverSeen" ? out.waiting : out.receive).append(id);
    }

    return out;
}

QString PushPlanner::whySkipped(const QJsonObject& machine, CommandAction action, const QString& product,
                                const QString& version)
{
    bool runs = false;
    const QString have = installedOf(machine, product, &runs);

    if (!runs)
    {
        return QStringLiteral("Doesn't run %1").arg(product);
    }

    const auto wanted = QtVersion::parse(version);
    const auto installed = QtVersion::parse(have);
    if (action == CommandAction::Install && wanted && installed && *wanted == *installed)
    {
        return QStringLiteral("Already on %1").arg(version);
    }

    return {};
}

QStringList PushPlanner::groups(const QJsonArray& machines)
{
    QSet<QString> all;

    for (const QJsonValue& v : machines)
    {
        for (const QJsonValue& g : v.toObject().value(u"host_groups").toArray())
        {
            all.insert(g.toString());
        }
    }

    QStringList texts(all.begin(), all.end());

    texts.sort();
    return texts;
}

QStringList PushPlanner::products(const QJsonArray& machines)
{
    QSet<QString> all;

    for (const QJsonValue& v : machines)
    {
        for (const QJsonValue& p : v.toObject().value(u"products").toArray())
        {
            all.insert(p.toObject().value(u"product").toString());
        }
    }

    QStringList texts(all.begin(), all.end());

    texts.sort();
    return texts;
}

QStringList PushPlanner::factWords(const QJsonArray& machines, const QString& key)
{
    static const QRegularExpression between(QStringLiteral("[, ]+"));
    QSet<QString> all;

    for (const QJsonValue& v : machines)
    {
        for (const QString& w : v[u"facts"][key].toString().split(between, Qt::SkipEmptyParts))
        {
            all.insert(w);
        }
    }

    all.remove(QStringLiteral("none"));
    all.remove(QStringLiteral("all"));

    QStringList texts(all.begin(), all.end());

    texts.sort();
    return texts;
}

QStringList PushPlanner::factKeys(const QJsonArray& machines, const QString& prefix, const QStringList& suffixes)
{
    QSet<QString> all;

    for (const QJsonValue& machine : machines)
    {
        const QJsonObject facts = machine[u"facts"].toObject();
        for (auto it = facts.begin(); it != facts.end(); ++it)
        {
            addBetween(it.key(), prefix, suffixes, &all);
        }
    }

    QStringList texts(all.begin(), all.end());

    texts.sort();
    return texts;
}

void PushPlanner::addBetween(const QString& key, const QString& prefix, const QStringList& suffixes,
                             QSet<QString>* names)
{
    for (const QString& suffix : suffixes)
    {
        if (key.startsWith(prefix) && key.endsWith(suffix))
        {
            names->insert(key.mid(prefix.size(), key.size() - prefix.size() - suffix.size()));
        }
    }
}

QStringList PushPlanner::packageChoices(const QJsonArray& machines, fleet::Packages::Op op)
{
    using Op = fleet::Packages::Op;

    if (!fleet::Packages::takesKbs(op))
    {
        return factKeys(machines, QStringLiteral("package."), { QStringLiteral(".version"), QStringLiteral(".state") });
    }

    QStringList kbs = factWords(machines, QStringLiteral("os.updates_held"));

    if (op != Op::ReleaseUpdates)
    {
        kbs += factWords(machines, QStringLiteral("os.updates_waiting"));
    }

    kbs.removeDuplicates();
    return kbs;
}

QStringList PushPlanner::versionsOn(const QJsonValue& machine, const QString& product)
{
    QStringList versions;

    for (const QJsonValue& listed : machine[u"products"].toArray())
    {
        if (listed[u"product"].toString() == product)
        {
            versions << listed[u"installed"].toString() << listed[u"ready"].toString();
        }
    }

    return versions;
}

QStringList PushPlanner::versions(const QJsonArray& machines, const QString& product)
{
    QSet<QString> all;

    for (const QJsonValue& machine : machines)
    {
        for (const QString& version : versionsOn(machine, product))
        {
            all.insert(version);
        }
    }

    all.remove(QString());

    QStringList texts(all.begin(), all.end());

    const auto isBefore = [](const QString& a, const QString& b)
    {
        // newest first
        const auto first = base::Version::parse(a.toStdString());
        const auto second = base::Version::parse(b.toStdString());

        return first && second ? *second < *first : a > b;
    };

    std::ranges::sort(texts, isBefore);
    return texts;
}

std::optional<std::vector<fleet::ScriptCheck>> PushPlanner::parseChecks(const QString& text, QString* why)
{
    std::vector<fleet::ScriptCheck> out;

    int n = 0;
    for (const QString& line : text.split(QLatin1Char('\n')))
    {
        ++n;

        if (line.trimmed().isEmpty())
        {
            continue;
        }

        std::vector<std::string> parts = base::Process::splitCommand(line.toStdString());
        const auto kind = parts.size() >= 3 ? fleet::Script::kindFromName(parts[1]) : std::nullopt;

        if (!kind)
        {
            *why = QStringLiteral("Check %1 needs a name, a known kind and a value.").arg(n);

            return std::nullopt;
        }

        out.push_back({ parts[0], *kind, parts[2], std::vector<std::string>(parts.begin() + 3, parts.end()) });
    }

    return out;
}

QString PushPlanner::summary(const PushPlan& p)
{
    if (p.matched() == 0)
    {
        return QStringLiteral("No machines match.");
    }

    QStringList parts
    {
        QStringLiteral("%1 machine%2 will receive it").arg(p.receive.size()).arg(p.receive.size() == 1 ? "" : "s")
    };

    if (!p.waiting.isEmpty())
    {
        parts << QStringLiteral("%1 offline (only if back in time)").arg(p.waiting.size());
    }

    if (!p.skipped.isEmpty())
    {
        parts << QStringLiteral("%1 skipped").arg(p.skipped.size());
    }

    return parts.join(QStringLiteral(" · "));
}

QString PushPlanner::packageNames(const fleet::Packages& p)
{
    QStringList names;

    for (const auto& r : p.packages)
    {
        names << QString::fromStdString(r.version.empty() ? r.name : r.name + "=" + r.version);
    }

    return names.join(QLatin1Char(' '));
}

std::vector<fleet::PackageRef> PushPlanner::packageRefs(const QString& text)
{
    std::vector<fleet::PackageRef> out;

    for (const QString& word : text.split(QLatin1Char(' '), Qt::SkipEmptyParts))
    {
        const qsizetype eq = word.indexOf(QLatin1Char('='));

        out.push_back(
        {
            word.left(eq < 0 ? word.size() : eq).toStdString(), eq < 0 ? std::string() : word.mid(eq + 1).toStdString()
        });
    }

    return out;
}

} // namespace updraft::fleet_ui
