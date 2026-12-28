#include "updraft/software_ui/SoftwareShelf.h"

#include "updraft/base/Version.h"
#include "updraft/quick_style/IconItem.h"
#include "updraft/quick_style/Theme.h"

#include <algorithm>
#include <utility>

namespace updraft::software_ui
{

namespace
{

const QString kViewKey = QStringLiteral("software/view");
const QString kCategory = QStringLiteral("category:");
const QString kCollection = QStringLiteral("collection:");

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

    const auto onCame = [this](const QString& hash)
    {
        for (int row = 0; row < m_shown.size(); ++row)
        {
            if (m_items[m_shown[row]].icon == hash)
            {
                emit dataChanged(index(row), index(row), { PictureRole });
            }
        }
    };

    connect(m_pictures, &quick_style::PictureShelf::came, this, onCame);
}

void SoftwareShelf::keepIn(QSettings* settings)
{
    m_settings = settings;

    if (settings)
    {
        setIcons(settings->value(kViewKey).toString() != u"list");
    }
}

void SoftwareShelf::put(QList<Item> items)
{
    const auto isSameItem = [](const Item& a, const Item& b)
    {
        return a.id == b.id && a.category == b.category && a.publisher == b.publisher && a.tags == b.tags;
    };

    const bool same = !m_waiting && items.size() == m_items.size() &&
                      std::equal(items.begin(), items.end(), m_items.begin(), isSameItem);

    m_waiting.reset();

    const QList<Item> was = std::exchange(m_items, std::move(items));
    if (same)
    {
        updateRows(was);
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

void SoftwareShelf::updateRows(const QList<Item>& was)
{
    // rows that keep their order are changed in place, so the view keeps its place
    const QList<int> order = m_shown;

    arrange();

    if (order != m_shown)
    {
        const QList<int> arranged = std::exchange(m_shown, order);

        beginResetModel();
        m_shown = arranged;
        endResetModel();
        return;
    }

    for (int row = 0; row < m_shown.size(); ++row)
    {
        if (!(was[m_shown[row]] == m_items[m_shown[row]]))
        {
            emit dataChanged(index(row), index(row));
        }
    }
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

    const QSet<QString> used = gatherNames();

    keepOnly(m_publisher, m_publishers);
    keepOnly(m_tag, m_tags);

    for (const Group& top : m_categories)
    {
        if (top.parent.isEmpty() && used.contains(top.id))
        {
            addCategory(top, used);
        }
    }

    const auto isHere = [this](const QString& id)
    {
        return m_at.contains(id);
    };

    for (const Group& collection : m_collections)
    {
        if (std::ranges::any_of(collection.packages, isHere))
        {
            m_filters << Filter
            {
                kCollection + collection.id,
                tr("Collection: %1").arg(collection.name)
            };
        }
    }

    if (std::ranges::find(m_filters, m_filter, &Filter::key) == m_filters.end())
    {
        m_filter.clear();
    }
}

QSet<QString> SoftwareShelf::gatherNames()
{
    QSet<QString> used;
    QSet<QString> publishers;
    QSet<QString> tags;

    for (const Item& item : m_items)
    {
        used << item.category << topOf(item.category);

        if (!item.publisher.isEmpty())
        {
            publishers << item.publisher;
        }

        for (const QString& tag : item.tags)
        {
            tags << tag;
        }
    }

    m_publishers = publishers.values();
    m_tags = tags.values();

    const auto byName = [this](const QString& a, const QString& b)
    {
        return m_order.compare(a, b) < 0;
    };

    for (QStringList* names : { &m_publishers, &m_tags })
    {
        std::ranges::sort(*names, byName);
    }

    return used;
}

void SoftwareShelf::addCategory(const Group& top, const QSet<QString>& used)
{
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
        const auto change = [&]
        {
            m_wanted = SoftwareOffer::Wanted(what);
        };

        ask(change);
    }
}

void SoftwareShelf::setPublisher(int index)
{
    if (index != publisher() && index >= 0 && index <= m_publishers.size())
    {
        const auto change = [&]
        {
            m_publisher = index == 0 ? QString() : m_publishers[index - 1];
        };

        ask(change);
    }
}

void SoftwareShelf::setTag(int index)
{
    if (index != tag() && index >= 0 && index <= m_tags.size())
    {
        const auto change = [&]
        {
            m_tag = index == 0 ? QString() : m_tags[index - 1];
        };

        ask(change);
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
    if (key == m_filter || std::ranges::find(m_filters, key, &Filter::key) == m_filters.end())
    {
        return;
    }

    const auto change = [&]
    {
        m_filter = key;
    };

    ask(change);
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
    if (text == m_search)
    {
        return;
    }

    const auto change = [&]
    {
        m_search = text;
    };

    ask(change);
}

void SoftwareShelf::clearFilters()
{
    const auto change = [this]
    {
        for (QString* s : { &m_search, &m_filter, &m_publisher, &m_tag })
        {
            s->clear();
        }

        m_wanted = SoftwareOffer::Wanted::Any;
    };

    ask(change);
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

    if (const Group* group = collection())
    {
        return group->packages.contains(i.id);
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

    const auto matches = [&all](const QString& w)
    {
        return all.contains(w, Qt::CaseInsensitive);
    };

    return std::ranges::all_of(words, matches);
}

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
        const auto version = base::Version::parse(a.version.toStdString());
        const auto parsedVersion = base::Version::parse(b.version.toStdString());
        if (version && parsedVersion)
        {
            return *version < *parsedVersion ? -1 : *parsedVersion < *version ? 1 : 0;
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

    const auto isBefore = [this](int a, int b)
    {
        return before(m_items[a], m_items[b]);
    };

    std::ranges::stable_sort(m_shown, isBefore);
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

    const Item& item = m_items[m_shown[index.row()]];
    switch (role)
    {
    case Qt::DisplayRole:
    case NameRole:
        return item.name;
    case KeyRole:
        return item.id;
    case LineRole:
        return item.line;
    case ToneRole:
        return int(item.tone);
    case VersionRole:
        return item.version;
    case CategoryRole:
        return categoryName(item.category);
    case PublisherRole:
        return item.publisher;
    case PictureRole:
        return m_pictures ? m_pictures->get(item.icon) : QImage();
    case HueRole:
        return hueOf(topOf(item.category));
    case GlyphRole:
        return glyphOf(topOf(item.category));
    case ProgressRole:
        return item.progress;
    case QuietRole:
        return item.mark != SoftwareOffer::Mark::Words;
    case BadgeRole:
        return int(item.mark == SoftwareOffer::Mark::Tick   ? quick_style::IconItem::Tick
                   : item.mark == SoftwareOffer::Mark::Lock ? quick_style::IconItem::Lock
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
