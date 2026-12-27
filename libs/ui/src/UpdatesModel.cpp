#include "updraft/ui/UpdatesModel.h"

#include "updraft/quick_style/Items.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/software_ui/SoftwareShelf.h"
#include "updraft/ui/WorkWords.h"

#include <algorithm>

namespace updraft::ui
{

using ui_style::Tone;

UpdatesModel::UpdatesModel(QtAgentClient* agent, QObject* parent)
    : QAbstractListModel(parent),
      m_agent(agent)
{
    for (const auto signal :
    {
        &QtAgentClient::productsChanged, &QtAgentClient::progressChanged, &QtAgentClient::workChanged,
        &QtAgentClient::statusChanged
    })
    {
        connect(agent, signal, this, &UpdatesModel::refresh);
    }

    connect(agent, &QtAgentClient::connectionChanged, this, &UpdatesModel::refresh);
    refresh();
}

int UpdatesModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QHash<int, QByteArray> UpdatesModel::roleNames() const
{
    return
    {
        { KeyRole, "key" },
        { NameRole, "name" },
        { GroupRole, "group" },
        { LineRole, "line" },
        { ToneRole, "tone" },
        { VersionRole, "version" },
        { HueRole, "hue" },
        { GlyphRole, "glyph" },
        { ProgressRole, "progress" }
    };
}

QVariant UpdatesModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const Row& r = m_rows[index.row()];
    switch (role)
    {
    case Qt::DisplayRole:
    case NameRole:
        return r.name;
    case KeyRole:
        return r.key;
    case GroupRole:
        return groupName(r.group);
    case LineRole:
        return r.line;
    case ToneRole:
        return int(r.tone);
    case VersionRole:
        return r.version;
    case HueRole:
        return quick_style::Theme::hueOf(r.name);
    case GlyphRole:
        return int(r.product ? quick_style::IconItem::None : quick_style::IconItem::Activity);
    case ProgressRole:
        return r.progress;
    default:
        return {};
    }
}

QString UpdatesModel::groupName(Group g)
{
    switch (g)
    {
    case Group::Ready:
        return tr("Ready");
    case Group::Working:
        return tr("Working");
    case Group::Current:
        return tr("Up to date");
    case Group::Other:
        break;
    }

    return tr("Other");
}

UpdatesModel::Group UpdatesModel::group(const ProductView& p)
{
    if (p.asks())
    {
        return Group::Ready;
    }

    const Tone tone = p.status().tone;

    if (tone == Tone::Success)
    {
        return Group::Current;
    }

    return p.updateHeld().isEmpty() && tone == Tone::Accent ? Group::Ready : Group::Other;
}

QJsonObject UpdatesModel::workOn(const QString& product) const
{
    for (const QJsonValue& w : WorkWords::pieces(m_agent->work(), m_agent->progress()))
    {
        if (w.toObject().value(u"kind").toString() == u"install" &&
            w.toObject().value(u"product").toString() == product)
        {
            return w.toObject();
        }
    }

    return {};
}

UpdatesModel::Row UpdatesModel::row(const ProductView& p) const
{
    const ProductView::Status s = p.status();
    const QString next = p.available();
    Row r
    {
        productKey(p.name()),
        p.name(),
        s.text,
        next.isEmpty() ? p.installed() : next,
        group(p),
        s.tone,
        -1,
        true,
        p.asks()
    };

    const QJsonObject work = workOn(p.name()), now = m_agent->progress();

    if (work.isEmpty())
    {
        return r;
    }

    const QString phase = work.value(u"phase").toString();
    const bool runs = work.value(u"state").toString() == u"running";
    r.group = Group::Working;
    r.line = runs && !phase.isEmpty() ? WorkWords::phaseName(phase) : WorkWords::stateText(work);
    r.tone = WorkWords::held(work) ? Tone::Warning : Tone::Accent;

    if (now.isEmpty() || now.value(u"job") != work.value(u"job"))
    {
        return r;
    }

    r.progress = now.value(u"progress").toDouble();
    r.version = QStringLiteral("%1%").arg(int(r.progress * 100));
    return r;
}

UpdatesModel::Row UpdatesModel::row(const QJsonObject& work)
{
    return
    {
        WorkWords::key(work),
        WorkWords::describe(work),
        WorkWords::stateText(work),
        {},
        Group::Working,
        WorkWords::held(work) ? Tone::Warning : Tone::Accent,
        -1,
        false,
        false
    };
}

// An install stands in its product's row; everything else that is being done has one of its own.
QList<UpdatesModel::Row> UpdatesModel::rows() const
{
    QList<Row> all;
    QStringList products;

    for (const QJsonValue& v : m_agent->products())
    {
        all << row(ProductView(v.toObject()));
        products << all.last().name;
    }

    for (const QJsonValue& v : WorkWords::pieces(m_agent->work(), m_agent->progress()))
    {
        const QJsonObject w = v.toObject();
        if (w.value(u"kind").toString() != u"install" || !products.contains(w.value(u"product").toString()))
        {
            all << row(w);
        }
    }

    std::stable_sort(all.begin(), all.end(),
                     [](const Row& a, const Row& b)
                     {
                         return std::pair(a.group, !a.asks) < std::pair(b.group, !b.asks);
                     });
    return all;
}

// Rows that are still the same ones in the same order are changed in place, so the list keeps its place and its focus.
void UpdatesModel::put(QList<Row> rows)
{
    const bool same = std::equal(rows.begin(), rows.end(), m_rows.begin(), m_rows.end(),
                                 [](const Row& a, const Row& b)
                                 {
                                     return a.key == b.key && a.group == b.group;
                                 });
    if (!same)
    {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
        return;
    }

    for (int i = 0; i < rows.size(); ++i)
    {
        if (rows[i] == m_rows[i])
        {
            continue;
        }

        m_rows[i] = rows[i];
        emit dataChanged(index(i), index(i));
    }
}

void UpdatesModel::refresh()
{
    m_all = rows();
    show();
}

QList<UpdatesModel::Row> UpdatesModel::found() const
{
    QList<Row> out;

    for (const Row& r : m_all)
    {
        if (software_ui::SoftwareShelf::has({ r.name, r.line, r.version, groupName(r.group) }, m_search))
        {
            out << r;
        }
    }

    return out;
}

bool UpdatesModel::holds(const QList<Row>& rows, const QString& key)
{
    return std::any_of(rows.begin(), rows.end(),
                       [&key](const Row& r)
                       {
                           return r.key == key;
                       });
}

void UpdatesModel::show()
{
    put(found());
    emit rowsChanged();

    if (!holds(m_rows, m_current))
    {
        select(m_rows.isEmpty() ? QString() : m_rows.first().key); // the first is the one that waits for an answer
    }

    emit refreshed();
}

void UpdatesModel::setSearch(const QString& text)
{
    if (text == m_search)
    {
        return;
    }

    m_search = text;
    show();
}

void UpdatesModel::select(const QString& key)
{
    if (key == m_current)
    {
        return;
    }

    if (!holds(m_rows, key) && holds(m_all, key))
    {
        setSearch({}); // asked for from elsewhere, as from the tray
    }

    m_current = key;
    emit currentChanged();
}

int UpdatesModel::ready() const
{
    return int(std::count_if(m_all.begin(), m_all.end(),
                             [](const Row& r)
                             {
                                 return r.group == Group::Ready;
                             }));
}

ProductView UpdatesModel::product() const
{
    for (const QJsonValue& v : m_agent->products())
    {
        if (productKey(v.toObject().value(u"name").toString()) == m_current)
        {
            return ProductView(v.toObject());
        }
    }

    return ProductView();
}

QJsonObject UpdatesModel::work() const
{
    const ProductView p = product();
    if (!p.empty())
    {
        return workOn(p.name());
    }

    for (const QJsonValue& w : WorkWords::pieces(m_agent->work(), m_agent->progress()))
    {
        if (WorkWords::key(w.toObject()) == m_current)
        {
            return w.toObject();
        }
    }

    return {};
}

} // namespace updraft::ui
