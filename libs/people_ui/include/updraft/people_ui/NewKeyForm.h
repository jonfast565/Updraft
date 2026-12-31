// +--------------------------------------------------------------------------------------------------+
// | File:        NewKeyForm.h                                                                        |
// | Description: "New key": who it is for, and the way to it.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/AccessKeysDesk.h"
#include "updraft/people_ui/ApproversDesk.h"
#include "updraft/people_ui/Export.h"

namespace updraft::fleet_ui
{

// "New key": who it is for, and the way to it. A key is made only on the computer of whoever uses it: for this person
// it is made here, and only the request for its certificate leaves. For anybody else it says where it is made.
class UPDRAFT_PEOPLE_UI_EXPORT NewKeyForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by KeysDesk")
    Q_PROPERTY(QStringList choices READ choices CONSTANT FINAL)
    Q_PROPERTY(int who READ who WRITE setWho NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(bool named READ named NOTIFY changed FINAL) // it asks for the account's name
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString nameHint READ nameHint NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
public:
    enum Who
    {
        Me,
        Somebody,
        Server,
        Program
    };
    Q_ENUM(Who)
    NewKeyForm(ConsoleCore* core, ApproversDesk* approvers, AccessKeysDesk* programs, QObject* parent = nullptr);

    static QStringList choices();

    int who() const { return m_who; }

    void setWho(int who);
    QString words() const;
    QString verb() const;
    QString whyNot() const;

    bool named() const { return m_who == Me && whyNotMe().isEmpty(); }

    QString name() const { return m_name; }

    void setName(const QString& name);
    QString nameProblem() const;
    QString nameHint() const;

    QString refused() const { return m_refused; }

    bool busy() const { return m_busy; }

    Q_INVOKABLE void begin();
    Q_INVOKABLE void go(); // what the verb says
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished();
    void made(const QString& fingerprint);          // of this person's new key, whose request the server has
    void requestWanted(const QString& fingerprint); // one that waits already
    void ringChanged();

private:
    QString whyNotMe() const;
    QString waitingServer() const; // the fingerprint of the server's request, "" when none waits
    std::string ownKey(std::string* why) const;
    void makeMine();
    void leave(const QString& fingerprint, const std::string& request);
    ConsoleCore* m_core;
    ApproversDesk* m_approvers;
    AccessKeysDesk* m_programs;
    QString m_name;
    QString m_refused;
    int m_who = Me;
    int m_turn = 0;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
