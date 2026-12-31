// +--------------------------------------------------------------------------------------------------+
// | File:        AccessKeysDesk.h                                                                    |
// | Description: What lets a program use this fleet server in somebody's name: access keys           |
// |              (accounts::AccessKey) and programs that somebody connected by signing in            |
// |              (accounts::ClientGrant).                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/keys/State.h"
#include "updraft/people_ui/Export.h"

#include <set>

namespace updraft::fleet_ui
{

// What lets a program use this fleet server in somebody's name: access keys (accounts::AccessKey) and programs that
// somebody connected by signing in (accounts::ClientGrant). The list, making a key, and ending either. Everybody sees
// their own, an admin all of them. The password comes in with the call that uses it, and a new key is forgotten with
// the sheet: the server doesn't know it either.
class UPDRAFT_PEOPLE_UI_EXPORT AccessKeysDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int step READ step NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                    // why keys would not work now
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, line, tone, connected
    Q_PROPERTY(QString whyNotMake READ whyNotMake NOTIFY changed FINAL)
    Q_PROPERTY(QString signInAt READ signInAt NOTIFY changed FINAL) // where programs can sign somebody in, or empty
    // a new one
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList periods READ periods CONSTANT FINAL)
    Q_PROPERTY(int period READ period WRITE setPeriod NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* scopes READ scopes CONSTANT
                   FINAL) // text, hint (or why it is off), ticked, whyNot
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    // as it is shown once
    Q_PROPERTY(QString secret READ secret NOTIFY changed FINAL)
    Q_PROPERTY(QString address READ address NOTIFY changed FINAL)
    Q_PROPERTY(bool kept READ kept WRITE setKept NOTIFY changed FINAL)
public:
    enum Step
    {
        List,
        New,
        Made
    };
    Q_ENUM(Step)

    enum State
    {
        Shown,
        Loading,
        Empty,
        Failed
    };
    Q_ENUM(State)
    explicit AccessKeysDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void empty(); // signed out

    int step() const { return m_step; }

    int state() const { return m_state; }

    QString problem() const { return m_problem; }

    QString note() const;

    RowsModel* rows() { return &m_rows; }

    QString whyNotMake() const;

    QString signInAt() const { return m_on && m_offered ? m_signInAt : QString(); }

    QString name() const { return m_name; }

    void setName(const QString& name);
    QString nameProblem() const;
    static QStringList periods();

    int period() const { return m_period; }

    void setPeriod(int at);

    RowsModel* scopes() { return &m_scopes; }

    bool busy() const { return m_busy; }

    QString refused() const { return m_refused; }

    QString secret() const { return m_secret; }

    QString address() const;

    bool kept() const { return m_kept; }

    void setKept(bool on);

    Q_INVOKABLE void close();
    Q_INVOKABLE void load();
    Q_INVOKABLE void start(); // a new one
    Q_INVOKABLE void back();
    Q_INVOKABLE void toggle(const QString& scope);
    Q_INVOKABLE QString whyNotCreate(const QString& password) const;
    Q_INVOKABLE void create(const QString& password);
    Q_INVOKABLE void copyKey() const;
    Q_INVOKABLE void copyCommand() const; // for Claude Code
    Q_INVOKABLE void copySignIn() const;  // the same without a key: it signs in on the server's page
    Q_INVOKABLE void end(const QString& id);

signals:
    void changed();
    void stepChanged();
    void asked();
    void finished();

private:
    void go(Step step);
    void forget();
    void put(const QJsonArray& keys);
    void showScopes();
    QVariantMap scopeRow(const QString& key, const QString& text, const QString& hint, bool may) const;
    QString role() const;
    ConsoleCore* m_core;
    SureQuestion::Ask m_ask;
    RowsModel m_rows;
    RowsModel m_scopes;
    std::set<QString> m_ticked;
    QString m_problem;
    QString m_name;
    QString m_refused;
    QString m_secret;
    QString m_signInAt;
    Step m_step = List;
    State m_state = Loading;
    int m_period = 1;
    int m_turn = 0;
    int m_loads = 0;
    bool m_on = true;
    bool m_offered = true;
    bool m_busy = false;
    bool m_kept = false;
};

} // namespace updraft::fleet_ui
