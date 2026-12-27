// +--------------------------------------------------------------------------------------------------+
// | File:        HistoryModel.h                                                                      |
// | Description: What happened on this computer, newest first and by day: the installs, and what the |
// |              agent noted.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QtQml/qqmlregistration.h>

#include <utility>

namespace updraft::ui
{

// What happened on this computer, newest first and by day: the installs, and what the agent noted. The selected entry's
// whole text is in the detail.
class UPDRAFT_UI_EXPORT HistoryModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(int count READ rowCount NOTIFY refreshed FINAL)
    Q_PROPERTY(bool anything READ anything NOTIFY refreshed FINAL) // something happened, whatever the filter shows
    Q_PROPERTY(bool hasOlder READ hasOlder NOTIFY refreshed FINAL)
    Q_PROPERTY(int show READ show WRITE setShow NOTIFY refreshed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY refreshed FINAL)
    Q_PROPERTY(QString current READ current WRITE select NOTIFY refreshed FINAL)
    Q_PROPERTY(bool chosen READ chosen NOTIFY refreshed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY refreshed FINAL)
    Q_PROPERTY(QString result READ result NOTIFY refreshed FINAL)
    Q_PROPERTY(int tone READ tone NOTIFY refreshed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY refreshed FINAL) // when, and how long it took
    Q_PROPERTY(QString text READ text NOTIFY refreshed FINAL)   // what went wrong, or the note
public:
    enum Role
    {
        KeyRole = Qt::UserRole + 1,
        DayRole,
        TitleRole,
        ResultRole,
        ToneRole,
        TimeRole
    };

    enum Show
    {
        Installs,
        Problems,
        All
    };
    Q_ENUM(Show)

    struct Entry
    {
        QDateTime at;
        QString result;
        QString title;
        QString took;
        QString text;
        ui_style::Tone tone = ui_style::Tone::Neutral;
        bool install = false;
        bool problem = false;
        bool fetched = false; // only downloaded so far: not among the installs
        QString key;          // the same entry after a refresh
        bool operator==(const Entry&) const = default;
    };

    explicit HistoryModel(QtAgentClient* agent, QObject* parent = nullptr);

    static Entry install(const QJsonObject& job, const QJsonArray& work);
    static Entry note(const QJsonObject& event);
    static QList<Entry> merged(const QJsonArray& jobs, const QJsonArray& events, const QJsonArray& work, Show show);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool anything() const { return !m_agent->jobs().isEmpty() || !m_agent->history().isEmpty(); }

    bool hasOlder() const;

    int show() const { return m_show; }

    void setShow(int show);

    QString search() const { return m_search; }

    void setSearch(const QString& text);
    Q_INVOKABLE void showAll(); // without the search and the filter

    QString current() const { return m_current; }

    void select(const QString& key);

    bool chosen() const { return !selected().key.isEmpty(); }

    QString title() const { return selected().title; }

    QString result() const { return selected().result; }

    int tone() const { return int(selected().tone); }

    QString about() const;

    QString text() const { return selected().text; }

    Q_INVOKABLE void loadOlder();
    Q_INVOKABLE void copy() const; // the selected entry, for a message to somebody

signals:
    void refreshed();

private:
    static std::pair<QString, ui_style::Tone> resultOf(const QJsonObject& job,
                                                       const QJsonArray& work); // what became of it
    void refresh();
    Entry selected() const;
    static constexpr int kMost = 1000; // the agent sends no more
    QtAgentClient* m_agent;
    QList<Entry> m_entries;
    Show m_show = Installs;
    QString m_current;
    QString m_search;
    bool m_picked = false; // an older one was picked; else the newest is shown
};

} // namespace updraft::ui
