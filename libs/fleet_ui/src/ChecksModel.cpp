#include "updraft/fleet_ui/ChecksModel.h"

#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_ui/CheckKinds.h"

#include <algorithm>

namespace updraft::fleet_ui
{

ChecksModel::ChecksModel(QObject* parent)
    : QObject(parent),
      m_shown({ "name", "kind", "value", "hint", "problem" })
{}

QStringList ChecksModel::kinds()
{
    QStringList out;

    for (const auto& k : CheckKinds::kinds())
    {
        out << k.label;
    }

    return out;
}

QString ChecksModel::whyNotAdd() const
{
    return m_rows.size() < qsizetype(fleet::Script::kMaxChecks)
               ? QString()
               : tr("At most %1 checks.").arg(fleet::Script::kMaxChecks);
}

QString ChecksModel::line(const Row& r)
{
    return QStringLiteral("%1 %2 %3").arg(r.name.trimmed(), r.kind, CheckKinds::written(r.kind, r.value.trimmed()));
}

QString ChecksModel::text() const
{
    QStringList lines;

    for (const Row& r : m_rows)
    {
        lines << line(r);
    }

    return lines.join(u'\n');
}

void ChecksModel::setText(const QString& lines)
{
    m_rows.clear();

    for (const QString& one : lines.split(u'\n', Qt::SkipEmptyParts))
    {
        const QString trimmed = one.trimmed();
        const QString rest = trimmed.section(u' ', 1, -1, QString::SectionSkipEmpty);
        const QString kind = rest.section(u' ', 0, 0, QString::SectionSkipEmpty);

        if (trimmed.isEmpty())
        {
            continue;
        }

        m_rows << Row
        {
            QString::number(++m_made),
            trimmed.section(u' ', 0, 0, QString::SectionSkipEmpty),
            kind,
            CheckKinds::shown(kind, rest.mid(rest.indexOf(kind) + kind.size()).trimmed())
        };
    }

    put();
}

void ChecksModel::add()
{
    if (!whyNotAdd().isEmpty())
    {
        return;
    }

    QString name;

    for (int n = int(m_rows.size()) + 1; name.isEmpty(); ++n)
    {
        const QString free = QStringLiteral("check-%1").arg(n);

        const auto hasName = [&](const Row& r)
        {
            return r.name == free;
        };

        if (std::ranges::none_of(m_rows, hasName))
        {
            name = free;
        }
    }

    m_rows << Row
    {
        QString::number(++m_made),
        name,
        CheckKinds::kinds().first().id,
        QStringLiteral("0")
    };

    put();
}

void ChecksModel::remove(const QString& row)
{
    const auto isOfRow = [&](const Row& r)
    {
        return r.key == row;
    };

    m_rows.removeIf(isOfRow);
    put();
}

template <class Change>
void ChecksModel::edit(const QString& row, Change change)
{
    for (Row& r : m_rows)
    {
        if (r.key == row)
        {
            change(r);
        }
    }

    put();
}

void ChecksModel::setName(const QString& row, const QString& name)
{
    const auto change = [&](Row& r)
    {
        r.name = name;
    };

    edit(row, change);
}

void ChecksModel::setValue(const QString& row, const QString& value)
{
    const auto change = [&](Row& r)
    {
        r.value = value;
    };

    edit(row, change);
}

void ChecksModel::setKind(const QString& row, int kind)
{
    const auto all = CheckKinds::kinds();
    if (kind >= 0 && kind < all.size())
    {
        const auto change = [&](Row& r)
        {
            r.kind = all[kind].id;
        };

        edit(row, change);
    }
}

QString ChecksModel::problemOf(const Row& r) const
{
    const QString name = r.name.trimmed();

    if (name.isEmpty())
    {
        return tr("Give it a name.");
    }

    if (r.value.trimmed().isEmpty())
    {
        return tr("Say what to look for.");
    }

    const auto matches = [&](const Row& o)
    {
        return o.name.trimmed() == name;
    };

    if (std::ranges::count_if(m_rows, matches) > 1)
    {
        return tr("Another check has this name.");
    }

    QString why;
    const auto parsed = PushPlanner::parseChecks(line(r), &why);

    if (!parsed)
    {
        return tr("It needs a name of one word, a kind and a value.");
    }

    // by the agents' own rules
    fleet::Script probe;
    fleet::Script read;
    probe.interpreter = "sh";
    probe.body = "x";
    probe.checks = *parsed;
    std::string bad;

    if (fleet::Script::read(fleet::Script::toJson(probe), &read, &bad))
    {
        return {};
    }

    if (bad == "invalid check name")
    {
        return tr("A name has letters, digits, dots, dashes and underscores.");
    }

    if (r.kind == u"exit-code")
    {
        return tr("An exit code is a whole number.");
    }

    return r.kind == u"output-contains" ? tr("One line of at most 200 characters.") : tr("Give the whole path.");
}

QString ChecksModel::problem() const
{
    for (const Row& r : m_rows)
    {
        if (const QString why = problemOf(r); !why.isEmpty())
        {
            return tr("Check %1: %2").arg(r.name.trimmed(), why);
        }
    }

    return {};
}

void ChecksModel::put()
{
    const auto all = CheckKinds::kinds();
    QList<QVariantMap> rows;

    for (const Row& r : m_rows)
    {
        const auto hasId = [&](const auto& one)
        {
            return one.id == r.kind;
        };

        const auto found = std::ranges::find_if(all, hasId);
        rows << QVariantMap
        {
            {
                "key",
                r.key
            },
            {
                "name",
                r.name
            },
            {
                "kind",
                found == all.end() ? -1 : int(found - all.begin())
            },
            {
                "value",
                r.value
            },
            {
                "hint",
                found == all.end() ? QString() : found->hint
            },
            {
                "problem",
                problemOf(r)
            }
        };
    }

    m_shown.put(rows);
    emit changed();
}

} // namespace updraft::fleet_ui
