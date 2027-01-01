// +--------------------------------------------------------------------------------------------------+
// | File:        DiskFolder.h                                                                        |
// | Description: What is in one folder of a machine: sorted, filtered, and which of it is ticked.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/session_ui/Export.h"

#include <QAbstractListModel>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// What is in one folder of a machine: sorted, filtered, and which of it is ticked. It may be very long, so the texts of
// a row are made when a view asks for them.
class UPDRAFT_SESSION_UI_EXPORT DiskFolder : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DiskDesk")
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // why there is nothing, or that it is not all
    Q_PROPERTY(QString path READ path NOTIFY changed FINAL) // "": where looking around begins
    Q_PROPERTY(QVariantList columns READ columns CONSTANT FINAL)
    Q_PROPERTY(int sort READ sort NOTIFY changed FINAL)
    Q_PROPERTY(bool down READ down NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool hidden READ hidden WRITE setHidden NOTIFY changed FINAL) // these are shown, too
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(int ticked READ ticked NOTIFY changed FINAL) // how many
    Q_PROPERTY(bool allTicked READ allTicked NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL) // what the buttons are for
public:
    enum State
    {
        Loading,
        Filled,
        Empty,
        NoMatch,
        Failed
    };
    Q_ENUM(State)

    enum Column
    {
        Name,
        Size,
        Changed,
        Kind
    };
    Q_ENUM(Column)

    using QAbstractListModel::QAbstractListModel;

    State state() const;

    QString note() const { return m_note; }

    QString path() const { return QString::fromStdString(m_path); }

    static QVariantList columns(); // {text, chars}

    int sort() const { return m_sort; }

    bool down() const { return m_down; }

    QString search() const { return m_search; }

    void setSearch(const QString& text);

    bool hidden() const { return m_hidden; }

    void setHidden(bool on);

    QString chosen() const { return m_chosen; }

    int ticked() const { return int(m_ticked.size()); }

    bool allTicked() const;
    QString about() const;

    void load(const std::string& path); // until put() it is on its way
    void put(std::vector<files::Entry> all, const QString& why, bool isAll);
    void clear();

    std::string pathOf(const files::Entry& entry) const;
    std::vector<files::Entry> picked() const; // what is ticked, and without that the chosen one
    const files::Entry* find(const QString& key) const;
    bool has(const std::string& name) const; // whatever its case: then it may be the same

    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void choose(const QString& key);
    Q_INVOKABLE void tick(const QString& key);
    Q_INVOKABLE void tickAll(); // that are shown, or none
    Q_INVOKABLE int rowOf(const QString& key) const;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }

    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void changed();

private:
    enum Role
    {
        Key = Qt::UserRole,
        Cells,
        Glyph,
        Ticked,
        Faint,
        IsFolder
    };

    QString keyOf(const files::Entry& entry) const { return QString::fromStdString(entry.name); }

    static QString kindOf(const files::Entry& entry);
    static int glyphOf(const files::Entry& entry);
    QStringList cells(const files::Entry& entry) const;
    bool wanted(const files::Entry& entry) const;
    void show();
    void ticksChanged();

    std::string m_path;
    std::vector<files::Entry> m_all;
    std::vector<int> m_rows; // their places in m_all, as they are shown
    QHash<QString, int> m_places;
    QSet<QString> m_ticked;
    QString m_chosen;
    QString m_search;
    QString m_note;
    int m_sort = Name;
    bool m_down = false;
    bool m_hidden = false;
    bool m_loaded = false;
    bool m_failed = false;
};

} // namespace updraft::fleet_ui
