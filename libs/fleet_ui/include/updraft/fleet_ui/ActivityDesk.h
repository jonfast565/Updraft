#pragma once
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/RowsModel.h"

#include <deque>

namespace updraft::fleet_ui {

// What happened: in this console since it started (in memory only), or what the server says every admin did. The server is
// only a relay, so its record can be wrong; it is asked for only while it is on screen.
class UPDRAFT_FLEET_UI_EXPORT ActivityDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel *rows READ rows CONSTANT FINAL)   // when, text, result, tone, details
    Q_PROPERTY(int view READ view WRITE setView NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool problemsOnly READ problemsOnly WRITE setProblemsOnly NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)                 // in place of the rows
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
public:
    enum View { Session, Record };
    Q_ENUM(View)
    enum State { Shown, Loading, Empty, NoMatch, Failed };
    Q_ENUM(State)
    static constexpr int kMaxSession = 200;
    static constexpr int kMaxRecord = 500;
    static constexpr int kPollMs = 10000;
    explicit ActivityDesk(ConsoleCore *core, QObject *parent = nullptr);
    void add(const QString &text, ui_style::Tone tone, const QDateTime &when = QDateTime::currentDateTime());
    void setShown(bool on);                                                    // the page is on screen
    void empty();                                                              // somebody else signs in: nothing of it stays

    RowsModel *rows() { return &m_rows; }
    int view() const { return m_view; }
    void setView(int view);
    QString search() const { return m_search; }
    void setSearch(const QString &s);
    bool problemsOnly() const { return m_problemsOnly; }
    void setProblemsOnly(bool on);
    int state() const;
    QString title() const;
    QString words() const;
    QString note() const;
    Q_INVOKABLE void clearFilters();
    Q_INVOKABLE void retry() { fetch(); }

signals:
    void changed();

private:
    struct Entry { QString key, when, text, result, details; ui_style::Tone tone = ui_style::Tone::Neutral; };
    const std::deque<Entry> &entries() const { return m_view == Session ? m_session : m_record; }
    static Entry entryOf(const fleet::AuditEntry &e);
    bool fits(const Entry &e) const;
    void show();
    void watch();
    void fetch();
    void take(int status, const QJsonObject &body);
    void forgetRecord();
    ConsoleCore *m_core;
    RowsModel m_rows;
    std::deque<Entry> m_session, m_record;                                     // newest first
    int m_view = Session, m_made = 0;
    QString m_search, m_problem, m_problemWords;                               // m_problem: why there is no record to show
    bool m_problemsOnly = false, m_onScreen = false, m_inFlight = false;
    LiveTimer m_timer;
    QUrl m_server;                                                             // whose record it is: another server's starts from nothing
    qint64 m_after = -1, m_keptDays = 0;                                       // m_after: -1 = nothing received yet
    int m_generation = 0;                                                      // answers from an earlier server are dropped
};

} // namespace updraft::fleet_ui
