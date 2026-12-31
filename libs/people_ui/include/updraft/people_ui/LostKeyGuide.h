// +--------------------------------------------------------------------------------------------------+
// | File:        LostKeyGuide.h                                                                      |
// | Description: "Lost or stolen": what is gone, and what to do about it, in the order that counts.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/ApproversDesk.h"
#include "updraft/people_ui/Export.h"

namespace updraft::fleet_ui
{

// "Lost or stolen": what is gone, and what to do about it, in the order that counts. It does nothing itself: each step
// opens what does it, and the guide stays where it is meanwhile.
class UPDRAFT_PEOPLE_UI_EXPORT LostKeyGuide : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by KeysDesk")
    Q_PROPERTY(QStringList choices READ choices CONSTANT FINAL)
    Q_PROPERTY(int what READ what WRITE setWhat NOTIFY changed FINAL) // -1: not chosen yet
    Q_PROPERTY(QStringList people READ people NOTIFY changed FINAL)
    Q_PROPERTY(int person READ person WRITE setPerson NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* steps READ steps CONSTANT FINAL) // text, verb, whyNot, done
public:
    enum What
    {
        Person,
        Server,
        Machine,
        Program,
        MainLost,
        MainStolen
    };
    Q_ENUM(What)
    LostKeyGuide(ConsoleCore* core, ApproversDesk* approvers, QObject* parent = nullptr);

    static QStringList choices();

    int what() const { return m_what; }

    void setWhat(int what);
    QStringList people() const;
    int person() const;
    void setPerson(int at);
    QString words() const;

    RowsModel* steps() { return &m_steps; }

    void begin();
    Q_INVOKABLE void take(const QString& step);

signals:
    void changed();
    void wanted(const QString& where); // "accounts", "new", "joining", "programs", "main", "ask:<fingerprint>"

private:
    struct One
    {
        QString key;
        QString text;
        QString verb = {};
        QString whyNot = {};
        bool done = false;
    };

    void show();
    QList<One> personSteps() const;
    QList<One> serverSteps() const;
    QString admin() const; // why this person can't, "" for an admin
    bool listed(const std::string& id) const;
    QString serverRequest() const;
    ConsoleCore* m_core;
    ApproversDesk* m_approvers;
    RowsModel m_steps;
    QList<QPair<std::string, QString>> m_people; // who had a key when this began: somebody revoked stays chosen
    std::string m_person;
    QString m_serverBefore;      // the server's account when this began
    bool m_serverListed = false; // and it was granted
    int m_what = -1;
};

} // namespace updraft::fleet_ui
