// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareShelf.h                                                                     |
// | Description: Software on a shelf: what there is, what of it is looked for, in which order, and   |
// |              whether as icons or as a list.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/SoftwareOffer.h"
#include "updraft/quick_style/KeyedList.h"
#include "updraft/quick_style/PictureShelf.h"
#include "updraft/software_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QCollator>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace updraft::software_ui
{

// Software on a shelf: what there is, what of it is looked for, in which order, and whether as icons or as a list. Both
// views show this one model, so they always have the same software. Who fills it says what each package is and how it
// stands.
class UPDRAFT_SOFTWARE_UI_EXPORT SoftwareShelf : public quick_style::KeyedList
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made in C++")
    Q_PROPERTY(int count READ rowCount NOTIFY rowsChanged FINAL)
    Q_PROPERTY(int total READ total NOTIFY rowsChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY rowsChanged FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY askedChanged FINAL)
    Q_PROPERTY(QStringList filters READ filters NOTIFY filtersChanged FINAL)
    Q_PROPERTY(int filter READ filter WRITE setFilter NOTIFY askedChanged FINAL) // one of `filters`
    Q_PROPERTY(QString filterKey READ filterKey NOTIFY askedChanged FINAL)
    Q_PROPERTY(QStringList states READ states CONSTANT FINAL) // the other filters: they all go together
    Q_PROPERTY(int wanted READ wanted WRITE setWanted NOTIFY askedChanged FINAL)
    Q_PROPERTY(QStringList publishers READ publishers NOTIFY filtersChanged FINAL)
    Q_PROPERTY(int publisher READ publisher WRITE setPublisher NOTIFY askedChanged FINAL)
    Q_PROPERTY(QStringList tags READ tags NOTIFY filtersChanged FINAL)
    Q_PROPERTY(int tag READ tag WRITE setTag NOTIFY askedChanged FINAL)
    Q_PROPERTY(int narrowed READ narrowed NOTIFY askedChanged FINAL) // how many of these three are set
    Q_PROPERTY(Column sortColumn READ sortColumn NOTIFY askedChanged FINAL)
    Q_PROPERTY(bool descending READ descending NOTIFY askedChanged FINAL)
    Q_PROPERTY(bool icons READ icons WRITE setIcons NOTIFY viewChanged FINAL)
    Q_PROPERTY(QString current READ current WRITE select NOTIFY currentChanged FINAL)
public:
    enum Role
    {
        KeyRole = Qt::UserRole + 1,
        NameRole,
        LineRole,
        ToneRole,
        VersionRole,
        CategoryRole,
        PublisherRole,
        PictureRole,
        HueRole,
        GlyphRole,
        ProgressRole,
        QuietRole,
        BadgeRole
    };

    enum State
    {
        Loading,
        Failed,
        Empty,
        NoMatch,
        Shown
    };
    Q_ENUM(State)

    enum Column
    {
        Name,
        Version,
        Category,
        Publisher,
        Status
    };
    Q_ENUM(Column)

    struct Item
    {
        // category: its id
        QString id;
        QString name;
        QString summary;
        QString publisher;
        QString category;
        QString version;
        QStringList tags;
        QString icon; // SHA-256, "" without one
        bool installed = false;
        SoftwareOffer::Standing standing = SoftwareOffer::Standing::Available; // for the filter
        QString line;                                                          // how it stands
        ui_style::Tone tone = ui_style::Tone::Neutral;
        SoftwareOffer::Mark mark = SoftwareOffer::Mark::Words; // whether that is said in words
        int rank = 0;                                          // where that comes when sorted by it
        double progress = -1;
        bool operator==(const Item&) const = default;
    };

    // a category (with its parent, or "") or a collection
    struct Group
    {
        QString id;
        QString name;
        QString parent;
        QStringList packages; // of a collection
        bool operator==(const Group&) const = default;
    };

    explicit SoftwareShelf(quick_style::PictureShelf* pictures, QObject* parent = nullptr);
    static bool has(const QStringList& texts,
                    const QString& search); // every word of it is in one of them: how every search here looks
    void keepIn(QSettings* settings);       // the chosen view, remembered on this computer; null: not

    void put(QList<Item> items);
    void change(const Item& item); // one of them, where it stands
    void groups(QList<Group> categories, QList<Group> collections);
    void waiting(State state); // Loading or Failed, instead of what there is

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int rowOf(const QString& key) const override;
    QString keyAt(int row) const override;
    int match(const QString& text, int from) const override;

    int total() const { return int(m_items.size()); }

    State state() const;

    QString search() const { return m_search; }

    void setSearch(const QString& text);
    QStringList filters() const;
    int filter() const;
    void setFilter(int index);

    QString filterKey() const { return m_filter; } // "", "category:<id>" or "collection:<id>"

    void setFilterKey(const QString& key);
    static QStringList states(); // in the order of SoftwareOffer::Wanted

    int wanted() const { return int(m_wanted); }

    void setWanted(int what);

    QStringList publishers() const { return QStringList{ tr("Any publisher") } + m_publishers; }

    int publisher() const { return int(m_publishers.indexOf(m_publisher)) + 1; }

    void setPublisher(int index);

    QStringList tags() const { return QStringList{ tr("Any tag") } + m_tags; }

    int tag() const { return int(m_tags.indexOf(m_tag)) + 1; }

    void setTag(int index);

    int narrowed() const
    {
        return int(m_wanted != SoftwareOffer::Wanted::Any) + int(!m_publisher.isEmpty()) + int(!m_tag.isEmpty());
    }

    const Group* collection() const; // the one that is looked at, or null

    Column sortColumn() const { return m_column; }

    bool descending() const { return m_descending; }

    bool icons() const { return m_icons; }

    void setIcons(bool on);

    QString current() const { return m_current; }

    void select(const QString& key);
    const Item* item(const QString& id) const;
    QString categoryName(const QString& id) const; // "Design & media" or "Development: Databases"
    QString topOf(const QString& category) const;  // its parent, or itself
    static int hueOf(const QString& category);
    static int glyphOf(const QString& category); // for a package without a picture

    Q_INVOKABLE void sortBy(updraft::software_ui::SoftwareShelf::Column column); // again: the other way round
    Q_INVOKABLE void clearFilters();

signals:
    void rowsChanged();
    void askedChanged();
    void filtersChanged();
    void viewChanged();
    void currentChanged();

private:
    struct Filter
    {
        QString key;
        QString name;
    };

    void arrange();
    bool fits(const Item& i) const;
    bool found(const Item& i) const;
    bool before(const Item& a, const Item& b) const;
    int compared(const Item& a, const Item& b) const;
    void updateRows(const QList<Item>& was); // the same packages, with something about them changed
    void makeFilters();
    QSet<QString> gatherNames();                                   // publishers and tags; the categories in use
    void addCategory(const Group& top, const QSet<QString>& used); // and those below it
    static void keepOnly(QString& chosen, const QStringList& names);
    template <typename Change>
    void ask(Change change); // looks for something else

    quick_style::PictureShelf* m_pictures;
    QSettings* m_settings = nullptr;
    QList<Item> m_items;
    QList<int> m_shown;       // places in m_items, in order
    QHash<QString, int> m_at; // id -> place in m_items
    QList<Group> m_categories;
    QList<Group> m_collections;
    QList<Filter> m_filters;
    // that there are, in order
    QStringList m_publishers;
    QStringList m_tags;
    QString m_search;
    QString m_filter;
    QString m_publisher;
    QString m_tag;
    QString m_current;
    SoftwareOffer::Wanted m_wanted = SoftwareOffer::Wanted::Any;
    Column m_column = Name;
    bool m_descending = false;
    bool m_icons = true;
    std::optional<State> m_waiting = Loading;
    QCollator m_order;
};

} // namespace updraft::software_ui
