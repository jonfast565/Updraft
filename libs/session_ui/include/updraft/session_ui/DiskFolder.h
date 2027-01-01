// +--------------------------------------------------------------------------------------------------+
// | File:        DiskFolder.h                                                                        |
// | Description: What is in one folder of a machine, or what a search found below it.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Entry.h"
#include "updraft/files/Messages.h"
#include "updraft/session_ui/Export.h"

#include <QTimer>
#include <QAbstractListModel>
#include <QMap>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

// What is in one folder of a machine, or what a search found below it. However much that is: the machine keeps it in
// order, and here are only the pages around what is in sight. Others come when somebody scrolls to them, and go again.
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
    Q_PROPERTY(bool results READ results NOTIFY changed FINAL) // of a search on the machine, in place of the folder
    Q_PROPERTY(bool searching READ searching NOTIFY changed FINAL)
    Q_PROPERTY(QString found READ found NOTIFY changed FINAL)                // how the search stands
    Q_PROPERTY(bool hidden READ hidden WRITE setHidden NOTIFY changed FINAL) // these are shown, too
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(int ticked READ ticked NOTIFY changed FINAL) // how many
    Q_PROPERTY(bool allTicked READ allTicked NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAll READ whyNotAll NOTIFY changed FINAL)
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

    static constexpr int kPage = 200; // rows

    using Ask = std::function<std::uint32_t(const files::Messages::Page&)>; // take() follows, with this number

    static constexpr int kPause = 300; // ms without a key

    explicit DiskFolder(Ask ask, QObject* parent = nullptr);

    State state() const;

    QString note() const { return m_note; }

    QString path() const { return QString::fromStdString(m_path); }

    static QVariantList columns(); // {text, chars}

    int sort() const { return m_sort; }

    bool down() const { return m_down; }

    QString search() const { return m_typed; }

    void setSearch(const QString& text); // as it is typed: the machine is asked once that pauses

    bool results() const { return m_results; }

    bool searching() const { return m_searching; }

    QString found() const;
    void beginSearch(const QString& text);
    void addFound(std::uint32_t count, std::uint64_t looked); // in all, so far
    void endSearch(const QString& why);

    bool hidden() const { return m_hidden; }

    void setHidden(bool on);

    QString chosen() const { return m_chosen; }

    int ticked() const { return int(m_ticked.size()); }

    bool allTicked() const;
    QString whyNotAll() const;
    QString about() const;

    // Reads it again on the machine. What is there stays until the answer is here when it is the same folder. `near` is
    // chosen then, and in sight.
    void load(const std::string& path, const QString& near = {});
    bool take(const files::Messages::Paged& page, const QString& why); // false: it was not asked for here
    void forget(const QSet<QString>& gone);                            // paths of what was ticked or chosen
    void clear();

    std::string pathOf(const files::Entry& entry) const;
    std::vector<files::Entry> picked() const; // what is ticked, and without that the chosen one
    std::vector<std::string> pickedPaths() const;
    const files::Entry* find(const QString& key) const;
    std::vector<std::string> held() const; // the paths of what is ticked and chosen
    int loaded() const;                    // rows that are here

    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void choose(const QString& key);
    Q_INVOKABLE void chooseRow(int row);         // also one that has to come first
    Q_INVOKABLE void watch(int first, int last); // the rows in sight
    Q_INVOKABLE void tick(const QString& key);
    Q_INVOKABLE void tickAll(); // that are shown, or none
    Q_INVOKABLE int rowOf(const QString& key) const;

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : m_total; }

    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void changed();
    void read();          // it was read again on the machine
    void placed(int row); // this one should be in sight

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
    files::Look look() const;
    const files::Entry* at(int row) const;
    void reset();
    void reopen(int row, const QString& near = {});
    void open();
    void opened(const files::Messages::Paged& page, const QString& why);
    void more();
    bool lacks(int page) const;
    void ask(int page);
    void dropFar();
    void gather(int page);
    void ticksChanged();

    Ask m_ask;
    std::string m_path;
    int m_total = 0;    // rows
    bool m_any = false; // there is something in it, shown or not
    std::map<int, std::vector<files::Entry>> m_pages;
    std::map<std::uint32_t, int> m_asked; // the page for each question
    std::uint32_t m_opening = 0;          // the question that everything here is replaced by
    bool m_again = false;                 // and since then something else is wanted
    bool m_fresh = false;
    bool m_wasFresh = false;
    int m_row = -1; // where the view goes once it is open
    QString m_near;
    int m_first = 0; // in sight
    int m_last = 0;
    std::set<int> m_gather; // pages that are still to be ticked
    bool m_allTicked = false;
    QMap<QString, files::Entry> m_ticked;
    QString m_chosen;
    files::Entry m_one; // that is chosen
    int m_chosenRow = -1;
    int m_wantRow = -1; // is chosen as soon as it is here
    QString m_typed;
    QString m_search; // what is shown goes by it
    QTimer m_typing;
    QString m_note;
    int m_sort = Name; // -1: as they were found
    int m_sortBefore = Name;
    bool m_downBefore = false;
    bool m_down = false;
    bool m_results = false;
    bool m_searching = false;
    std::uint32_t m_count = 0; // that were found
    std::uint64_t m_looked = 0;
    bool m_hidden = false;
    bool m_loaded = false;
    bool m_failed = false;
};

} // namespace updraft::fleet_ui
