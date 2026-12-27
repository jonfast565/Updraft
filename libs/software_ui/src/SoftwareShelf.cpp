#include "updraft/software_ui/SoftwareShelf.h"

#include "updraft/base/Version.h"
#include "updraft/quick_style/Items.h"
#include "updraft/quick_style/Theme.h"

#include <algorithm>

namespace updraft::software_ui
{

namespace
{

const QString kViewKey = QStringLiteral("software/view");
const QString kCategory = QStringLiteral("category:"), kCollection = QStringLiteral("collection:");

}

SoftwareShelf::SoftwareShelf(quick_style::PictureShelf* pictures, QObject* parent)
    : KeyedList(parent),
      m_pictures(pictures)
{
    m_order.setCaseSensitivity(Qt::CaseInsensitive);
    m_order.setNumericMode(true);
    makeFilters();

    if (!m_pictures)
    {
        return;
    }

    connect(m_pictures, &quick_style::PictureShelf::came, this,
            [this](const QString& hash)
            {
                for (int row = 0; row < m_shown.size(); ++row)
                {
                    if (m_items[m_shown[row]].icon == hash)
                    {
                        emit dataChanged(index(row), index(row), { PictureRole });
                    }
                }
            });
}

void SoftwareShelf::keepIn(QSettings* settings)
{
    m_settings = settings;

    if (settings)
    {
        setIcons(settings->value(kViewKey).toString() != u"list");
    }
}

// ---------------------------------------------------------------- what there is

void SoftwareShelf::put(QList<Item> items)
{
    const bool same = !m_waiting && items.size() == m_items.size() &&
                      std::equal(items.begin(), items.end(), m_items.begin(),
                                 [](const Item& a, const Item& b)
                                 {
                                     return a.id == b.id && a.category == b.category && a.publisher == b.publisher &&
                                            a.tags == b.tags;
                                 });
    m_waiting.reset();

    const QList<Item> was = std::exchange(m_items, std::move(items));
    if (same)
    {
        // rows that keep their order are changed in place, so the view keeps its place
        const QList<int> order = m_shown;
        arrange();

        if (order != m_shown)
        {
            const QList<int> next = std::exchange(m_shown, order);
            beginResetModel();
            m_shown = next;
            endResetModel();
        }
        else
        {
            for (int row = 0; row < m_shown.size(); ++row)
            {
                if (!(was[m_shown[row]] == m_items[m_shown[row]]))
                {
                    emit dataChanged(index(row), index(row));
                }
            }
        }

        emit rowsChanged();
        return;
    }

    beginResetModel();
    m_at.clear();

    for (int i = 0; i < m_items.size(); ++i)
    {
        m_at.insert(m_items[i].id, i);
    }

    makeFilters();
    arrange();
    endResetModel();

    if (!m_current.isEmpty() && !m_at.contains(m_current))
    {
        select({});
    }

    emit filtersChanged();
    emit askedChanged();
    emit rowsChanged();
}

void SoftwareShelf::change(const Item& item)
{
    const auto it = m_at.constFind(item.id);

    if (it == m_at.constEnd() || m_items[*it] == item)
    {
        return;
    }

    m_items[*it] = item;

    if (const int row = rowOf(item.id); row >= 0)
    {
        emit dataChanged(index(row), index(row));
    }
}

void SoftwareShelf::groups(QList<Group> categories, QList<Group> collections)
{
    if (categories == m_categories && collections == m_collections)
    {
        return;
    }

    beginResetModel();
    m_categories = std::move(categories);
    m_collections = std::move(collections);
    makeFilters();
    arrange();
    endResetModel();
    emit filtersChanged();
    emit askedChanged();
    emit rowsChanged();
}

void SoftwareShelf::waiting(State state)
{
    if (m_waiting == state)
    {
        return;
    }

    beginResetModel();
    m_waiting = state;
    m_items.clear();
    m_at.clear();
    m_shown.clear();
    endResetModel();
    emit rowsChanged();
}

SoftwareShelf::State SoftwareShelf::state() const
{
    if (m_waiting)
    {
        return *m_waiting;
    }

    if (m_items.isEmpty())
    {
        return Empty;
    }

    return m_shown.isEmpty() ? NoMatch : Shown;
}

const SoftwareShelf::Item* SoftwareShelf::item(const QString& id) const
{
    const auto it = m_at.constFind(id);
    return it == m_at.constEnd() ? nullptr : &m_items[*it];
}

// ---------------------------------------------------------------- what is looked for

QString SoftwareShelf::topOf(const QString& category) const
{
    for (const Group& g : m_categories)
    {
        if (g.id == category)
        {
            return g.parent.isEmpty() ? g.id : g.parent;
        }
    }

    return category;
}

QString SoftwareShelf::categoryName(const QString& id) const
{
    const auto find = [this](const QString& one)
    {
        return std::ranges::find(m_categories, one, &Group::id);
    };

    const auto it = find(id);

    if (it == m_categories.end())
    {
        return {};
    }

    const auto parent = it->parent.isEmpty() ? m_categories.end() : find(it->parent);
    return parent == m_categories.end() ? it->name : tr("%1: %2").arg(parent->name, it->name);
}

// Only those that have something in them.
void SoftwareShelf::makeFilters()
{
    m_filters =
    {
        {
            {},
            tr("All software")
        }
    };

    QSet<QString> used, publishers, tags;

    for (const Item& i : m_items)
    {
        used << i.category << topOf(i.category);

        if (!i.publisher.isEmpty())
        {
            publishers << i.publisher;
        }

        for (const QString& t : i.tags)
        {
            tags << t;
        }
    }

    m_publishers = publishers.values();
    m_tags = tags.values();

    for (QStringList* names : { &m_publishers, &m_tags })
    {
        std::ranges::sort(*names,
                          [this](const QString& a, const QString& b)
                          {
                              return m_order.compare(a, b) < 0;
                          });
    }

    keepOnly(m_publisher, m_publishers);
    keepOnly(m_tag, m_tags);

    for (const Group& top : m_categories)
    {
        if (!top.parent.isEmpty() || !used.contains(top.id))
        {
            continue;
        }

        m_filters << Filter
        {
            kCategory + top.id,
            top.name
        };

        for (const Group& sub : m_categories)
        {
            if (sub.parent == top.id && used.contains(sub.id))
            {
                m_filters << Filter
                {
                    kCategory + sub.id,
                    categoryName(sub.id)
                };
            }
        }
    }

    for (const Group& c : m_collections)
    {
        if (std::ranges::any_of(c.packages,
                                [this](const QString& id)
                                {
                                    return m_at.contains(id);
                                }))
        {
            m_filters << Filter
            {
                kCollection + c.id,
                tr("Collection: %1").arg(c.name)
            };
        }
    }

    if (std::ranges::find(m_filters, m_filter, &Filter::key) == m_filters.end())
    {
        m_filter.clear();
    }
}

void SoftwareShelf::keepOnly(QString& chosen, const QStringList& names)
{
    if (!names.contains(chosen))
    {
        chosen.clear();
    }
}

QStringList SoftwareShelf::states()
{
    return
    {
        tr("Any state"), tr("Available"), tr("Installed"), tr("Updates"), tr("Needs approval"), tr("Not available")
    };
}

template <typename Change>
void SoftwareShelf::ask(Change change)
{
    beginResetModel();
    change();
    arrange();
    endResetModel();
    emit askedChanged();
    emit rowsChanged();
}

void SoftwareShelf::setWanted(int what)
{
    if (what != wanted() && what >= 0 && what <= int(SoftwareOffer::Wanted::Unavailable))
    {
        ask(
            [&]
            {
                m_wanted = SoftwareOffer::Wanted(what);
            });
    }
}

void SoftwareShelf::setPublisher(int index)
{
    if (index != publisher() && index >= 0 && index <= m_publishers.size())
    {
        ask(
            [&]
            {
                m_publisher = index == 0 ? QString() : m_publishers[index - 1];
            });
    }
}

void SoftwareShelf::setTag(int index)
{
    if (index != tag() && index >= 0 && index <= m_tags.size())
    {
        ask(
            [&]
            {
                m_tag = index == 0 ? QString() : m_tags[index - 1];
            });
    }
}

QStringList SoftwareShelf::filters() const
{
    QStringList names;

    for (const Filter& f : m_filters)
    {
        names << f.name;
    }

    return names;
}

int SoftwareShelf::filter() const
{
    return int(std::ranges::find(m_filters, m_filter, &Filter::key) - m_filters.begin());
}

void SoftwareShelf::setFilter(int index)
{
    if (index >= 0 && index < m_filters.size())
    {
        setFilterKey(m_filters[index].key);
    }
}

void SoftwareShelf::setFilterKey(const QString& key)
{
    if (key != m_filter && std::ranges::find(m_filters, key, &Filter::key) != m_filters.end())
    {
        ask(
            [&]
            {
                m_filter = key;
            });
    }
}

const SoftwareShelf::Group* SoftwareShelf::collection() const
{
    if (!m_filter.startsWith(kCollection))
    {
        return nullptr;
    }

    const auto it = std::ranges::find(m_collections, m_filter.mid(kCollection.size()), &Group::id);
    return it == m_collections.end() ? nullptr : &*it;
}

void SoftwareShelf::setSearch(const QString& text)
{
    if (text != m_search)
    {
        ask(
            [&]
            {
                m_search = text;
            });
    }
}

void SoftwareShelf::clearFilters()
{
    ask(
        [this]
        {
            for (QString* s : { &m_search, &m_filter, &m_publisher, &m_tag })
            {
                s->clear();
            }

            m_wanted = SoftwareOffer::Wanted::Any;
        });
}

bool SoftwareShelf::fits(const Item& i) const
{
    if (!SoftwareOffer::wanted(m_wanted, i.standing, i.installed))
    {
        return false;
    }

    if ((!m_publisher.isEmpty() && i.publisher != m_publisher) || (!m_tag.isEmpty() && !i.tags.contains(m_tag)))
    {
        return false;
    }

    if (m_filter.isEmpty())
    {
        return true;
    }

    if (const Group* c = collection())
    {
        return c->packages.contains(i.id);
    }

    const QString category = m_filter.mid(kCategory.size());
    return i.category == category || topOf(i.category) == category;
}

bool SoftwareShelf::found(const Item& i) const
{
    return has(QStringList{ i.name, i.id, i.summary, i.publisher, categoryName(i.category), i.tags.join(u' ') },
               m_search);
}

bool SoftwareShelf::has(const QStringList& texts, const QString& search)
{
    const QString all = texts.join(u'\n');
    const QStringList words = search.simplified().split(u' ', Qt::SkipEmptyParts);
    return std::ranges::all_of(words,
                               [&all](const QString& w)
                               {
                                   return all.contains(w, Qt::CaseInsensitive);
                               });
}

// ---------------------------------------------------------------- the order

int SoftwareShelf::compared(const Item& a, const Item& b) const
{
    switch (m_column)
    {
    case Name:
        break;
    case Category:
        return m_order.compare(categoryName(a.category), categoryName(b.category));
    case Publisher:
        return m_order.compare(a.publisher, b.publisher);
    case Status:
        return a.rank - b.rank;
    case Version:
    {
        const auto x = base::Version::parse(a.version.toStdString()), y = base::Version::parse(b.version.toStdString());
        if (x && y)
        {
            return *x < *y ? -1 : *y < *x ? 1 : 0;
        }

        return m_order.compare(a.version, b.version);
    }
    }

    return m_order.compare(a.name, b.name);
}

bool SoftwareShelf::before(const Item& a, const Item& b) const
{
    if (const int c = compared(a, b); c != 0)
    {
        return m_descending ? c > 0 : c < 0;
    }

    if (const int c = m_order.compare(a.name, b.name); c != 0)
    {
        return c < 0;
    }

    return a.id < b.id;
}

void SoftwareShelf::arrange()
{
    m_shown.clear();

    for (int i = 0; i < m_items.size(); ++i)
    {
        if (fits(m_items[i]) && found(m_items[i]))
        {
            m_shown << i;
        }
    }

    std::ranges::stable_sort(m_shown,
                             [this](int a, int b)
                             {
                                 return before(m_items[a], m_items[b]);
                             });
}

void SoftwareShelf::sortBy(Column column)
{
    beginResetModel();
    m_descending = column == m_column && !m_descending;
    m_column = column;
    arrange();
    endResetModel();
    emit askedChanged();
    emit rowsChanged();
}

void SoftwareShelf::setIcons(bool on)
{
    if (on == m_icons)
    {
        return;
    }

    m_icons = on;

    if (m_settings)
    {
        m_settings->setValue(kViewKey, on ? QStringLiteral("icons") : QStringLiteral("list"));
    }

    emit viewChanged();
}

void SoftwareShelf::select(const QString& key)
{
    if (key == m_current)
    {
        return;
    }

    m_current = key;
    emit currentChanged();
}

// ---------------------------------------------------------------- the rows

int SoftwareShelf::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_shown.size());
}

int SoftwareShelf::rowOf(const QString& key) const
{
    const auto it = m_at.constFind(key);
    return it == m_at.constEnd() ? -1 : int(m_shown.indexOf(*it));
}

QString SoftwareShelf::keyAt(int row) const
{
    return row >= 0 && row < m_shown.size() ? m_items[m_shown[row]].id : QString();
}

int SoftwareShelf::match(const QString& text, int from) const
{
    const int n = int(m_shown.size());
    for (int i = 0; i < n; ++i)
    {
        const int row = (std::max(0, from) + i) % n;
        if (m_items[m_shown[row]].name.startsWith(text, Qt::CaseInsensitive))
        {
            return row;
        }
    }

    return -1;
}

QHash<int, QByteArray> SoftwareShelf::roleNames() const
{
    return
    {
        { KeyRole, "key" },
        { NameRole, "name" },
        { LineRole, "line" },
        { ToneRole, "tone" },
        { VersionRole, "version" },
        { CategoryRole, "category" },
        { PublisherRole, "publisher" },
        { PictureRole, "picture" },
        { HueRole, "hue" },
        { GlyphRole, "glyph" },
        { ProgressRole, "progress" },
        { QuietRole, "quiet" },
        { BadgeRole, "badge" }
    };
}

QVariant SoftwareShelf::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
    {
        return {};
    }

    const Item& i = m_items[m_shown[index.row()]];
    switch (role)
    {
    case Qt::DisplayRole:
    case NameRole:
        return i.name;
    case KeyRole:
        return i.id;
    case LineRole:
        return i.line;
    case ToneRole:
        return int(i.tone);
    case VersionRole:
        return i.version;
    case CategoryRole:
        return categoryName(i.category);
    case PublisherRole:
        return i.publisher;
    case PictureRole:
        return m_pictures ? m_pictures->get(i.icon) : QImage();
    case HueRole:
        return hueOf(topOf(i.category));
    case GlyphRole:
        return glyphOf(topOf(i.category));
    case ProgressRole:
        return i.progress;
    case QuietRole:
        return i.mark != SoftwareOffer::Mark::Words;
    case BadgeRole:
        return int(i.mark == SoftwareOffer::Mark::Tick   ? quick_style::IconItem::Tick
                   : i.mark == SoftwareOffer::Mark::Lock ? quick_style::IconItem::Lock
                                                         : quick_style::IconItem::None);
    default:
        return {};
    }
}

int SoftwareShelf::hueOf(const QString& category)
{
    return quick_style::Theme::hueOf(category);
}

int SoftwareShelf::glyphOf(const QString& category)
{
    using I = quick_style::IconItem;

    static const QHash<QString, int> known
    {
        {
            QStringLiteral("security"),
            I::Shield
        },
        {
            QStringLiteral("drivers"),
            I::Computer
        },
        {
            QStringLiteral("utilities"),
            I::Settings
        },
        {
            QStringLiteral("browsers"),
            I::Window
        },
        {
            QStringLiteral("development"),
            I::Channel
        },
        {
            QStringLiteral("communication"),
            I::Person
        },
        {
            QStringLiteral("productivity"),
            I::Details
        },
        {
            QStringLiteral("design"),
            I::Overview
        }
    };

    return known.value(category, I::Package);
}

} // namespace updraft::software_ui
