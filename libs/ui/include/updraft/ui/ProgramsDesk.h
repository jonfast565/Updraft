// +--------------------------------------------------------------------------------------------------+
// | File:        ProgramsDesk.h                                                                      |
// | Description: The programs of whoever uses this window, the largest first, and ending one of      |
// |              them; and the services an administrator lets people restart.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/manage/Process.h"
#include "updraft/quick_style/RowsModel.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/PortalLink.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <string>
#include <vector>

namespace updraft::ui
{

// The programs of whoever uses this window, the largest first, and ending one of them; and the services an
// administrator lets people restart. The programs are read and ended by this process with that person's rights, never
// by the agent. The services are the agent's.
class UPDRAFT_UI_EXPORT ProgramsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, load, memory
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)
    Q_PROPERTY(bool programs READ programs NOTIFY changed FINAL)
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY changed FINAL) // somebody looks
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int sort READ sort WRITE setSort NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // the chosen one can't be ended
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList services READ services NOTIFY changed FINAL) // [{name, title, state, tone, on, why}]
    // the question that was begun
    Q_PROPERTY(QString question READ question NOTIFY asked FINAL)
    Q_PROPERTY(QString consequence READ consequence NOTIFY asked FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY asked FINAL)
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

    enum Sort
    {
        ByMemory,
        ByLoad,
        ByName
    };
    Q_ENUM(Sort)

    // Whose programs, and how one is ended: both may take a while and run on a thread of their own.
    struct Source
    {
        std::function<std::vector<manage::Process>()> list;
        std::function<std::string(std::uint64_t pid, std::uint64_t started, bool force)> end;
        bool person = true; // whoever runs this has programs of their own
    };

    static Source here();
    explicit ProgramsDesk(PortalLink* link, QObject* parent = nullptr);

    void setSource(Source s) { m_source = std::move(s); } // tests

    quick_style::RowsModel* rows() { return &m_rows; }

    bool offered() const { return m_programs || m_restarts; }

    bool programs() const { return m_programs; }

    bool shown() const { return m_shown; }

    void setShown(bool on);
    State state() const;

    QString search() const { return m_search; }

    void setSearch(const QString& text);

    int sort() const { return m_sort; }

    void setSort(int by);

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);
    QString whyNot() const;

    QString said() const { return m_said; }

    int saidTone() const { return m_saidTone; }

    QVariantList services() const;

    QString question() const { return m_question.title; }

    QString consequence() const { return m_question.words; }

    QString verb() const { return m_question.verb; }

    static QString reasonText(const QString& code);

    Q_INVOKABLE void askToEnd(bool force);
    Q_INVOKABLE void askToRestart(const QString& service);
    Q_INVOKABLE void confirm();

    Q_INVOKABLE void forget() { m_question = {}; }

signals:
    void changed();
    void asked();

private:
    struct Row
    {
        manage::Process process;
        double load = -1;
    }; // load: percent of one processor; -1 = not known yet

    struct Question
    {
        QString title;
        QString words;
        QString verb;
        std::function<void()> yes;
    };

    // How a service stands, in words.
    struct Said
    {
        QString text;
        ui_style::Tone tone;
    };

    static QString clean(const std::string& s);

    static QString key(const manage::Process& p) { return QString::number(p.pid) + u'/' + QString::number(p.started); }

    const Row* one() const;
    void connected();
    void look();
    void take(std::vector<manage::Process> all);
    void order();
    void askServices();
    static Said stateWords(const std::string& state, bool isKnown); // isKnown: the agent has looked at them
    Said standingOf(const base::Json& service) const;
    QVariantMap serviceRow(const base::Json& service, bool isBusy) const; // isBusy: one of them is being restarted
    void say(const QString& text, int tone);
    void end(const manage::Process& p, bool force);

    PortalLink* m_link;
    Source m_source;
    QTimer m_again;
    std::vector<Row> m_all;
    quick_style::RowsModel m_rows; // what the search lets through, in order
    base::Json m_services;
    std::chrono::steady_clock::time_point m_at; // of m_all
    QString m_search;
    QString m_chosen;
    QString m_said;
    Question m_question;
    int m_sort = ByMemory;
    int m_saidTone = 1;
    bool m_programs = false;
    bool m_restarts = false;
    bool m_shown = false;
    bool m_online = false;
    bool m_looking = false;
    bool m_loaded = false;
};

} // namespace updraft::ui
