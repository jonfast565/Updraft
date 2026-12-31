// +--------------------------------------------------------------------------------------------------+
// | File:        MyAccountDesk.h                                                                     |
// | Description: One's own account: password, second factor, recovery codes, sessions, and which key |
// |              is one's own; and what the server wants settled right after signing in.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/people_ui/Export.h"
#include "updraft/people_ui/SessionsList.h"

namespace updraft::fleet_ui
{

// One's own account: password, second factor, recovery codes, sessions, and which key is one's own; and what the server
// wants settled right after signing in. Passwords and codes come in with the call that uses them. What is shown once is
// forgotten with the sheet.
class UPDRAFT_PEOPLE_UI_EXPORT MyAccountDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int step READ step NOTIFY changed FINAL)
    Q_PROPERTY(bool owed READ owed NOTIFY changed FINAL) // it was not asked for: the server wants it
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString who READ who NOTIFY changed FINAL)
    Q_PROPERTY(QString role READ role NOTIFY changed FINAL)
    Q_PROPERTY(QString how READ how NOTIFY changed FINAL)
    Q_PROPERTY(bool secondFactor READ secondFactor NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotPassword READ whyNotPassword NOTIFY changed FINAL) // for the second factor too
    Q_PROPERTY(QString key READ key NOTIFY changed FINAL)                       // of the second factor, in groups
    Q_PROPERTY(QString codes READ codes NOTIFY changed FINAL)
    Q_PROPERTY(bool kept READ kept WRITE setKept NOTIFY changed FINAL) // the codes, somewhere safe
    Q_PROPERTY(QString fingerprint READ fingerprint WRITE setFingerprint NOTIFY changed FINAL)
    Q_PROPERTY(QString fingerprintProblem READ fingerprintProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotSave READ whyNotSave NOTIFY changed FINAL)
    Q_PROPERTY(updraft::fleet_ui::SessionsList* sessions READ sessions CONSTANT FINAL)
public:
    enum Step
    {
        About,
        Password,
        Factor,
        FactorKey,
        Codes,
        TurnOff,
        NewCodes
    };
    Q_ENUM(Step)
    using Pick = std::function<QString()>;
    explicit MyAccountDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void begin();
    void settle(const std::string& owes);

    int step() const { return m_step; }

    bool owed() const { return m_owed; }

    QString title() const;
    QString words() const;
    QString verb() const;

    bool busy() const { return m_busy; }

    QString problem() const { return m_problem; }

    QString who() const { return QString::fromStdString(session().label()); }

    QString role() const { return QString::fromStdString(session().role); }

    QString how() const;

    bool secondFactor() const { return session().secondFactor; }

    QString whyNotPassword() const
    {
        return session().hasPassword ? QString() : tr("Your company looks after your password and second factor.");
    }

    QString key() const { return m_key; }

    QString codes() const { return m_codes; }

    bool kept() const { return m_kept; }

    void setKept(bool on)
    {
        m_kept = on;
        emit changed();
    }

    QString fingerprint() const { return m_fingerprint; }

    void setFingerprint(const QString& hex);
    QString fingerprintProblem() const;
    QString whyNotSave() const;

    SessionsList* sessions() { return &m_sessions; }

    Q_INVOKABLE void go(int step);
    Q_INVOKABLE void back();
    Q_INVOKABLE void close();
    Q_INVOKABLE QString passwordProblem(const QString& fresh) const;
    Q_INVOKABLE QString whyNotChange(const QString& current, const QString& fresh, const QString& again) const;
    Q_INVOKABLE void changePassword(const QString& current, const QString& fresh);
    Q_INVOKABLE void startFactor(const QString& password);
    Q_INVOKABLE void confirmFactor(const QString& code);
    Q_INVOKABLE void turnOff(const QString& password, const QString& code);
    Q_INVOKABLE void makeCodes(const QString& password);
    Q_INVOKABLE void done(); // the codes are kept
    Q_INVOKABLE void copyKey() const;
    Q_INVOKABLE void copyLink() const; // otpauth, which password managers take
    Q_INVOKABLE void copyCodes() const;
    Q_INVOKABLE void fromFile();

    Q_INVOKABLE static bool hasSaved() { return keys::KeyRing::shared().approver().has_value(); }

    Q_INVOKABLE void fromSaved() { take(keys::KeyRef::saved()); }

    Q_INVOKABLE void save(); // the fingerprint

signals:
    void changed();
    void stepChanged();
    void asked();
    void finished();
    void closed();

private:
    static void copy(const QString& text);

    void take(const keys::KeyRef& from);
    using Then = std::function<void(const QJsonObject& answer)>;

    fleet_client::Session session() const { return m_core->session()->session().value_or(fleet_client::Session()); }

    void open(Step step, bool owed);
    void onSession();
    // `then` only for yes, and only while it is open unless it is `always` wanted.
    void send(const QByteArray& method, const char* path, const QJsonObject& body, Then then, bool always = false);
    void show(const QJsonObject& answer);                          // the recovery codes in it
    void replaced(const QJsonObject& answer, const QString& done); // a new session came with it
    void forget();
    ConsoleCore* m_core;
    SessionsList m_sessions;
    Pick m_pick;
    QString m_problem;
    QString m_key;
    QString m_link;
    QString m_codes;
    QString m_fingerprint;
    QString m_savedFingerprint;
    Step m_step = About;
    int m_turn = 0;
    bool m_open = false;
    bool m_owed = false;
    bool m_busy = false;
    bool m_kept = false;
};

} // namespace updraft::fleet_ui
