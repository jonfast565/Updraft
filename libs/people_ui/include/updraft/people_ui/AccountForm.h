// +--------------------------------------------------------------------------------------------------+
// | File:        AccountForm.h                                                                       |
// | Description: A new account, or another first password for one: who it is for, and then the       |
// |              password, once, to hand over.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"

#include <QPointer>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// A new account, or another first password for one: who it is for, and then the password, once, to hand over. The
// password is forgotten with the sheet and is in no notice.
class UPDRAFT_PEOPLE_UI_EXPORT AccountForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AccountsDesk")
    Q_PROPERTY(bool fresh READ fresh NOTIFY changed FINAL) // a new account; otherwise one gets another password
    Q_PROPERTY(bool made READ made NOTIFY changed FINAL)   // done: the password is shown to hand over
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString user READ user WRITE setUser NOTIFY changed FINAL)
    Q_PROPERTY(QString userProblem READ userProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList roles READ roles CONSTANT FINAL)
    Q_PROPERTY(int role READ role WRITE setRole NOTIFY changed FINAL)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY changed FINAL)
    Q_PROPERTY(QString passwordProblem READ passwordProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
public:
    explicit AccountForm(QtFleetClient* client, QObject* parent = nullptr);
    void begin(const QStringList& taken); // a new account; these names are used
    void begin(const QString& id, const QString& user,
               const QString& ends); // a password; `ends`: which sessions it ends
    static QStringList roles();      // what each may do, in the order of roleNames()
    static const QStringList& roleNames();
    static QString freshPassword();

    bool fresh() const { return m_id.isEmpty(); }

    bool made() const { return m_made; }

    QString title() const;
    QString words() const;

    QString user() const { return m_user; }

    void setUser(const QString& u)
    {
        m_user = u;
        touched();
    }

    QString userProblem() const;

    QString name() const { return m_name; }

    void setName(const QString& n)
    {
        m_name = n;
        touched();
    }

    QString nameProblem() const;

    int role() const { return m_role; }

    void setRole(int at)
    {
        m_role = at;
        touched();
    }

    QString password() const { return m_password; }

    void setPassword(const QString& p)
    {
        m_password = p;
        touched();
    }

    QString passwordProblem() const;

    QString verb() const { return m_made ? tr("Done") : fresh() ? tr("Add account") : tr("Reset password"); }

    bool busy() const { return m_busy; }

    QString whyNot() const;

    QString refused() const { return m_refused; }

    Q_INVOKABLE void make() { setPassword(freshPassword()); }

    Q_INVOKABLE void copy() const;
    Q_INVOKABLE void save(); // or, once it is made, puts it away
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished();
    void saved(const QString& user);

private:
    void open();
    void touched();
    static QString said(const std::string& why);
    QtFleetClient* m_client;
    QStringList m_taken;
    QString m_id;
    QString m_user;
    QString m_name;
    QString m_password;
    QString m_ends;
    QString m_refused;
    int m_role = 0;
    int m_turn = 0;
    bool m_made = false;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
