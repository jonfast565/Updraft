#include "updraft/fleet_ui/PushPlanner.h"

#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/PushPlan.h"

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

    const auto want = QtVersion::parse(version);
    for (const QJsonValue& v : machines)
    {
        const QJsonObject m = v.toObject();

        if (!inTarget(m, target))
        {
            continue;
        }

        const QString id = m.value(u"id").toString();

        const QString name = MachinesModel::displayName(m);
        if (needsProduct(action))
        {
            bool runs = false;
            const QString have = installedOf(m, product, &runs);

            if (!runs)
            {
                out.skipped.append({ id, name, QStringLiteral("Doesn't run %1").arg(product) });
                continue;
            }

            const auto cur = QtVersion::parse(have);
            if (action == CommandAction::Install && want && cur && *want == *cur)
            {
                out.skipped.append({ id, name, QStringLiteral("Already on %1").arg(version) });
                continue;
            }
        }

        const QString presence = m.value(u"presence").toString();
        (presence == u"Offline" || presence == u"NeverSeen" ? out.waiting : out.receive).append(id);
    }

    return out;
}

QStringList PushPlanner::groups(const QJsonArray& machines)
{
    QSet<QString> s;

    for (const QJsonValue& v : machines)
    {
        for (const QJsonValue& g : v.toObject().value(u"host_groups").toArray())
        {
            s.insert(g.toString());
        }
    }

    QStringList l(s.begin(), s.end());
    l.sort();
    return l;
}

QStringList PushPlanner::products(const QJsonArray& machines)
{
    QSet<QString> s;

    for (const QJsonValue& v : machines)
    {
        for (const QJsonValue& p : v.toObject().value(u"products").toArray())
        {
            s.insert(p.toObject().value(u"product").toString());
        }
    }

    QStringList l(s.begin(), s.end());
    l.sort();
    return l;
}

QStringList PushPlanner::factWords(const QJsonArray& machines, const QString& key)
{
    static const QRegularExpression between(QStringLiteral("[, ]+"));
    QSet<QString> s;

    for (const QJsonValue& v : machines)
    {
        for (const QString& w : v[u"facts"][key].toString().split(between, Qt::SkipEmptyParts))
        {
            s.insert(w);
        }
    }

    s.remove(QStringLiteral("none"));
    s.remove(QStringLiteral("all"));
    QStringList l(s.begin(), s.end());
    l.sort();
    return l;
}

QStringList PushPlanner::factKeys(const QJsonArray& machines, const QString& prefix, const QStringList& suffixes)
{
    QSet<QString> s;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject facts = v[u"facts"].toObject();
        for (auto it = facts.begin(); it != facts.end(); ++it)
        {
            for (const QString& suffix : suffixes)
            {
                if (it.key().startsWith(prefix) && it.key().endsWith(suffix))
                {
                    s.insert(it.key().mid(prefix.size(), it.key().size() - prefix.size() - suffix.size()));
                }
            }
        }
    }

    QStringList l(s.begin(), s.end());
    l.sort();
    return l;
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

QStringList PushPlanner::versions(const QJsonArray& machines, const QString& product)
{
    QSet<QString> s;

    for (const QJsonValue& v : machines)
    {
        for (const QJsonValue& p : v[u"products"].toArray())
        {
            if (p[u"product"].toString() != product)
            {
                continue;
            }

            for (const char16_t* key : { u"installed", u"ready" })
            {
                s.insert(p[key].toString());
            }
        }
    }

    s.remove(QString());
    QStringList l(s.begin(), s.end());
    const auto isBefore = [](const QString& a, const QString& b)
    {
        // newest first
        const auto x = base::Version::parse(a.toStdString());
        const auto y = base::Version::parse(b.toStdString());
        return x && y ? *y < *x : a > b;
    };

    std::ranges::sort(l, isBefore);
    return l;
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

        std::vector<std::string> w = base::Process::splitCommand(line.toStdString());
        const auto kind = w.size() >= 3 ? fleet::Script::kindFromName(w[1]) : std::nullopt;

        if (!kind)
        {
            *why = QStringLiteral("Check %1 needs a name, a known kind and a value.").arg(n);
            return std::nullopt;
        }

        out.push_back({ w[0], *kind, w[2], std::vector<std::string>(w.begin() + 3, w.end()) });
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
