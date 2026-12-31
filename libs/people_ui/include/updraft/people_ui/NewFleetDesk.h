// +--------------------------------------------------------------------------------------------------+
// | File:        NewFleetDesk.h                                                                      |
// | Description: "Set up a fleet": a few names and a password, and there is a fleet server on this   |
// |              computer, a root, an approval key and an admin, who is approved in.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/Export.h"
#include "updraft/fleet_client/SignIn.h"
#include "updraft/fleet_setup/NewFleet.h"
#include "updraft/fleet_forms/BackgroundJob.h"
#include "updraft/console_core/ConsoleCore.h"

#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

class MyAccountDesk;

// "Set up a fleet": a few names and a password, and there is a fleet server on this computer, a root, an approval key
// and an admin, who is approved in. The last page keeps a copy of the main key, recommends a second factor and adds a
// machine. When something goes wrong before the end, nothing is left. Passwords come in with the call that uses them;
// this one is kept until the person is signed in.
class UPDRAFT_PEOPLE_UI_EXPORT NewFleetDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int step READ step NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotHere READ whyNotHere NOTIFY changed FINAL) // no fleet can be set up on this computer
    Q_PROPERTY(QString fleet READ fleet WRITE setFleet NOTIFY changed FINAL)
    Q_PROPERTY(QString user READ user WRITE setUser NOTIFY changed FINAL)
    Q_PROPERTY(QString person READ person WRITE setPerson NOTIFY changed FINAL)
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY changed FINAL) // to other computers, which takes a certificate
    Q_PROPERTY(QString host READ host WRITE setHost NOTIFY changed FINAL)
    Q_PROPERTY(QString certificate READ certificate NOTIFY changed FINAL)
    Q_PROPERTY(QString certificateKey READ certificateKey NOTIFY changed FINAL)
    Q_PROPERTY(QString fleetProblem READ fleetProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString userProblem READ userProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString personProblem READ personProblem NOTIFY changed FINAL)
    Q_PROPERTY(QStringList hosts READ hosts CONSTANT FINAL) // what this computer is called, and its addresses
    Q_PROPERTY(QString hostProblem READ hostProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString certificateProblem READ certificateProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString keyProblem READ keyProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString replaces READ replaces NOTIFY changed FINAL) // the fleet this computer works for now
    Q_PROPERTY(bool replaceIt READ replaceIt WRITE setReplaceIt NOTIFY changed FINAL)
    Q_PROPERTY(QString doing READ doing NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString address READ address NOTIFY changed FINAL)        // of the server that is there now
    Q_PROPERTY(QString copy READ copy NOTIFY changed FINAL)              // where the main key was copied to
    Q_PROPERTY(bool secondFactor READ secondFactor NOTIFY changed FINAL) // the admin has one
    Q_PROPERTY(QString copyProblem READ copyProblem NOTIFY changed FINAL)
public:
    enum Step
    {
        Form,
        Working,
        Ready
    };
    Q_ENUM(Step)
    using Pick = std::function<QString(const QString& title, bool save)>;
    using Make = std::function<std::unique_ptr<fleet_setup::NewFleet>()>;
    NewFleetDesk(ConsoleCore* core, MyAccountDesk* me, QObject* parent = nullptr);
    ~NewFleetDesk() override;

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void setMake(Make make) { m_make = std::move(make); } // tests: another place

    int step() const { return m_step; }

    QString whyNotHere() const { return m_whyNotHere; }

    QString fleet() const { return m_fleet; }

    void setFleet(const QString& s) { set(&m_fleet, s); }

    QString user() const { return m_user; }

    void setUser(const QString& s) { set(&m_user, s); }

    QString person() const { return m_person; }

    void setPerson(const QString& s) { set(&m_person, s); }

    bool open() const { return m_open; }

    void setOpen(bool on)
    {
        m_open = on;
        emit changed();
    }

    QString host() const { return m_host; }

    void setHost(const QString& s) { set(&m_host, s); }

    QString certificate() const { return m_certificate; }

    QString certificateKey() const { return m_certificateKey; }

    QString fleetProblem() const;
    QString userProblem() const;
    QString personProblem() const;
    static QStringList hosts();
    QString hostProblem() const;
    QString certificateProblem() const;
    QString keyProblem() const;

    QString replaces() const { return m_replaces; }

    bool replaceIt() const { return m_replaceIt; }

    void setReplaceIt(bool on)
    {
        m_replaceIt = on;
        emit changed();
    }

    QString doing() const { return m_doing; }

    QString problem() const { return m_problem; }

    QString address() const { return m_address; }

    QString copy() const { return m_copy; }

    QString copyProblem() const { return m_copyProblem; }

    bool secondFactor() const;

    Q_INVOKABLE void begin();
    Q_INVOKABLE void chooseCertificate();
    Q_INVOKABLE void chooseKey();
    Q_INVOKABLE QString passwordProblem(const QString& password) const;
    Q_INVOKABLE QString whyNot(const QString& password, const QString& again) const;
    Q_INVOKABLE void make(const QString& password, const QString& again);
    Q_INVOKABLE void saveCopy();    // of the main key
    Q_INVOKABLE void setUpFactor(); // under My account, and back here
    Q_INVOKABLE void addMachine();
    Q_INVOKABLE void close();

signals:
    void changed();
    void asked();
    void finished();
    void machineWanted();

private:
    using Answer = fleet_client::SignIn::Answer;

    static QString q(const std::string& s);
    static std::string plain(const QString& s);
    static QString pickFile(const QString& title, bool save);

    void set(QString* field, const QString& value);
    void say(const QString& doing);
    void fail(const QString& why);
    void waitForServer(int tries);
    void signIn();
    void signedIn(const Answer& a);
    void backFromAccount();
    void wipe();
    ConsoleCore* m_core;
    MyAccountDesk* m_me;
    Make m_make;
    Pick m_pick;
    std::unique_ptr<fleet_setup::NewFleet> m_new;
    std::unique_ptr<fleet_client::SignIn> m_approving;
    Step m_step = Form;
    QString m_whyNotHere;
    QString m_replaces;
    QString m_fleet;
    QString m_user;
    QString m_person;
    QString m_host;
    QString m_certificate;
    QString m_certificateKey;
    QString m_doing;
    QString m_problem;
    QString m_address;
    QString m_copy;
    QString m_copyProblem;
    QString m_password;
    bool m_open = false;
    bool m_replaceIt = false;
    bool m_atFactor = false;
    BackgroundJob m_job; // last: it ends before what it works on
};

} // namespace updraft::fleet_ui
