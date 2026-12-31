#include "updraft/fleet_forms/MachinesModel.h"

#include "updraft/ui_style/ComputerWords.h"

#include <QDateTime>
#include <QJsonObject>

namespace updraft::fleet_ui
{

using ui_style::Tone;

void MachinesModel::setMachines(const QJsonArray& machines)
{
    beginResetModel();
    m_rows = machines;
    forget();
    endResetModel();
}

void MachinesModel::update(const QJsonArray& machines)
{
    QHash<QString, QJsonObject> now;

    for (const QJsonValue& machine : machines)
    {
        now.insert(machine.toObject().value(u"id").toString(), machine.toObject());
    }

    for (int i = int(m_rows.size()) - 1; i >= 0; --i)
    {
        const QJsonObject was = m_rows[i].toObject();
        const QJsonObject is = now.take(was.value(u"id").toString());
        if (is.isEmpty())
        {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            m_rowOf.clear();
            m_texts.remove(was.value(u"id").toString());
            endRemoveRows();
        }
        else if (is != was)
        {
            m_rows[i] = is;
            m_texts.remove(is.value(u"id").toString());
            emit dataChanged(index(i, 0), index(i, ColumnCount - 1));
        }
    }

    appendNew(machines, std::move(now));

    if (!m_rows.isEmpty())
    {
        emit dataChanged(index(0, 0), index(int(m_rows.size()) - 1, 0), { LastSeenText }); // "3 min ago" ages by itself
    }
}

void MachinesModel::appendNew(const QJsonArray& machines, QHash<QString, QJsonObject> added)
{
    if (added.isEmpty())
    {
        return;
    }

    beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + added.size()) - 1);

    for (const QJsonValue& machine : machines)
    {
        if (added.remove(machine.toObject().value(u"id").toString()))
        {
            m_rows.append(machine);
        }
    }

    m_rowOf.clear();
    endInsertRows();
}

QHash<int, QByteArray> MachinesModel::roleNames() const
{
    return
    {
        { IdRole, "key" },
        { NameText, "name" },
        { PresenceRole, "status" },
        { StatusTone, "statusTone" },
        { GroupsText, "groups" },
        { TagsText, "tags" },
        { SoftwareText, "software" },
        { LastSeenText, "lastSeen" },
        { SeenAtText, "seenAt" },
        { ComplianceText, "compliance" },
        { ComplianceTone, "complianceTone" }
    };
}

int MachinesModel::rowOfId(const QString& id) const
{
    if (m_rowOf.isEmpty())
    {
        for (int i = int(m_rows.size()) - 1; i >= 0; --i)
        {
            m_rowOf.insert(m_rows[i][u"id"].toString(), i);
        }
    }

    return m_rowOf.value(id, -1);
}

void MachinesModel::forget()
{
    m_rowOf.clear();
    m_texts.clear();
}

// All a search looks at but the time since the last report, which passes by itself.
QString MachinesModel::searched(int row) const
{
    const QJsonObject machine = machineAt(row);
    QString& text = m_texts[machine.value(u"id").toString()];

    if (!text.isEmpty())
    {
        return text;
    }

    QStringList all;

    for (const int c : { Name, Status, Platform, Groups, Tags, Software, Compliance })
    {
        all << display(machine, c);
    }

    all << ui_style::ComputerWords::searched(machine.value(u"computer").toObject())
        << machine.value(u"note").toString();
    return text = all.join(u'\n').toLower();
}

QString MachinesModel::displayName(const QJsonObject& m)
{
    for (const char* key : { "label", "hostname" })
    {
        if (const QString text = m.value(QLatin1String(key)).toString(); !text.isEmpty())
        {
            return text;
        }
    }

    return QStringLiteral("Machine %1").arg(m.value(u"id").toString().left(8));
}

QString MachinesModel::relativeTime(const QDateTime& when, const QDateTime& now)
{
    if (!when.isValid())
    {
        return QStringLiteral("Never");
    }

    const qint64 secs = when.secsTo(now);

    if (secs < 45)
    {
        return QStringLiteral("Just now");
    }

    if (secs < 3600)
    {
        return QStringLiteral("%1 min ago").arg(qMax<qint64>(1, secs / 60));
    }

    if (secs < 86400)
    {
        return QStringLiteral("%1 h ago").arg(secs / 3600);
    }

    return QStringLiteral("%1 d ago").arg(secs / 86400);
}

QString MachinesModel::seenAt(const QJsonObject& m)
{
    const QDateTime when = QDateTime::fromString(m.value(u"last_seen").toString(), Qt::ISODate).toLocalTime();

    return when.isValid() ? QLocale().toString(when, QStringLiteral("MMM d, yyyy, HH:mm:ss")) : QString();
}

QString MachinesModel::softwareText(const QJsonObject& m)
{
    QStringList parts;

    for (const QJsonValue& p : m.value(u"products").toArray())
    {
        const QJsonObject object = p.toObject();
        const QString value = object.value(u"installed").toString();

        parts << (value.isEmpty() ? object.value(u"product").toString()
                                  : QStringLiteral("%1 %2").arg(object.value(u"product").toString(), value));
    }

    return parts.isEmpty() ? QStringLiteral("None reported") : parts.join(QStringLiteral(", "));
}

QString MachinesModel::complianceText(const QJsonObject& m)
{
    const QJsonObject object = m.value(u"compliance").toObject();
    const double rate = object.value(u"rate").toDouble(-1);

    if (rate < 0)
    {
        return QStringLiteral("No rules");
    }

    if (object.value(u"fail").toInt() == 0 && object.value(u"unknown").toInt() > 0)
    {
        return QStringLiteral("Unknown");
    }

    if (object.value(u"fail").toInt() == 0 && object.value(u"excepted").toInt() > 0)
    {
        return QStringLiteral("Excepted");
    }

    return QStringLiteral("%1%").arg(qRound(rate * 100));
}

Tone MachinesModel::presenceTone(const QString& p)
{
    if (p == u"Online")
    {
        return Tone::Success;
    }

    if (p == u"Stale")
    {
        return Tone::Warning;
    }

    if (p == u"Offline")
    {
        return Tone::Danger;
    }

    return Tone::Neutral;
}

Tone MachinesModel::complianceTone(const QJsonObject& m)
{
    const QJsonObject object = m.value(u"compliance").toObject();

    if (object.value(u"rate").toDouble(-1) < 0)
    {
        return Tone::None;
    }

    if (object.value(u"fail").toInt() > 0)
    {
        return Tone::Danger;
    }

    if (object.value(u"unknown").toInt() > 0)
    {
        return Tone::Warning;
    }

    return object.value(u"excepted").toInt() > 0 ? Tone::Neutral : Tone::Success; // allowed is not compliant
}

QString MachinesModel::display(const QJsonObject& m, int column) const
{
    switch (column)
    {
    case Name:
        return displayName(m);
    case Status:
        return m.value(u"presence").toString();
    case Platform:
        return m.value(u"platform").toString();
    case Groups:
    {
        QStringList texts;

        for (const QJsonValue& v : m.value(u"host_groups").toArray())
        {
            texts << v.toString();
        }

        return texts.join(QStringLiteral(", "));
    }
    case Tags:
    {
        const QStringList texts = m.value(u"tags").toVariant().toStringList();

        return (m_tagNames ? m_tagNames(texts) : texts).join(QStringLiteral(", "));
    }
    case Software:
        return softwareText(m);
    case LastSeen:
        return relativeTime(QDateTime::fromString(m.value(u"last_seen").toString(), Qt::ISODate),
                            QDateTime::currentDateTimeUtc());
    case Compliance:
        return complianceText(m);
    }

    return {};
}

void MachinesModel::named()
{
    m_texts.clear();

    if (!m_rows.isEmpty())
    {
        emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1), { Qt::DisplayRole, TagsText, SortRole });
    }
}

QVariant MachinesModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
    {
        return {};
    }

    const QJsonObject machine = m_rows[index.row()].toObject();
    switch (role)
    {
    case Qt::DisplayRole:
        return display(machine, index.column());
    case Qt::ToolTipRole:
        return toolTip(machine, index.column());
    case IdRole:
        return machine.value(u"id").toString();
    case PresenceRole:
        return machine.value(u"presence").toString();
    case GroupsRole:
        return machine.value(u"host_groups").toVariant();
    case TagsRole:
        return machine.value(u"tags").toVariant();
    case ComputerRole:
        return ui_style::ComputerWords::searched(machine.value(u"computer").toObject());
    case NoteRole:
        return machine.value(u"note").toString();
    case NameText:
        return display(machine, Name);
    case StatusTone:
        return int(presenceTone(machine.value(u"presence").toString()));
    case GroupsText:
        return display(machine, Groups);
    case TagsText:
        return display(machine, Tags);
    case SoftwareText:
        return softwareText(machine);
    case LastSeenText:
        return display(machine, LastSeen);
    case SeenAtText:
        return seenAt(machine);
    case ComplianceText:
        return complianceText(machine);
    case ComplianceTone:
        return int(complianceTone(machine));
    case SortRole:
        return sortValue(machine, index.column());
    case ToneRole:
        return int(columnTone(machine, index.column()));
    }

    return {};
}

QVariant MachinesModel::toolTip(const QJsonObject& machine, int column)
{
    if (column == LastSeen)
    {
        return machine.value(u"last_seen").toString();
    }

    if (column == Name)
    {
        return machine.value(u"id").toString();
    }

    if (column == Tags && !machine.value(u"note").toString().isEmpty())
    {
        return machine.value(u"note").toString().toHtmlEscaped();
    }

    return {};
}

QVariant MachinesModel::sortValue(const QJsonObject& machine, int column) const
{
    if (column == LastSeen)
    {
        return machine.value(u"last_seen").toString();
    }

    if (column == Compliance)
    {
        return machine.value(u"compliance").toObject().value(u"rate").toDouble(-1);
    }

    return display(machine, column).toLower();
}

Tone MachinesModel::columnTone(const QJsonObject& machine, int column)
{
    if (column == Status)
    {
        return presenceTone(machine.value(u"presence").toString());
    }

    if (column == Compliance)
    {
        return complianceTone(machine);
    }

    return Tone::None;
}

QVariant MachinesModel::headerData(int section, Qt::Orientation o, int role) const
{
    static const char* names[] =
    {
        "Name", "Status", "Platform", "Groups", "Tags", "Software", "Last seen", "Compliance"
    };

    if (o != Qt::Horizontal || role != Qt::DisplayRole || section < 0 || section >= ColumnCount)
    {
        return {};
    }

    return QString::fromLatin1(names[section]);
}

QStringList MachinesModel::tagsOf(const QJsonArray& machines)
{
    QSet<QString> seen;

    for (const QJsonValue& m : machines)
    {
        for (const QJsonValue& t : m.toObject().value(u"tags").toArray())
        {
            seen.insert(t.toString());
        }
    }

    QStringList out(seen.begin(), seen.end());

    out.sort();
    return out;
}

} // namespace updraft::fleet_ui
