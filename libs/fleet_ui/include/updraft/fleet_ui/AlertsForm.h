// +--------------------------------------------------------------------------------------------------+
// | File:        AlertsForm.h                                                                        |
// | Description: "Alerts" in Settings: what the fleet server raises an alert for and whom it tells.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/AlertSettings.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonObject>
#include <QObject>
#include <QSet>

namespace updraft::fleet_ui
{

class ConsoleCore;

// "Alerts" in Settings: what the fleet server raises an alert for and whom it tells. The server's own check
// (fleet::AlertSettings) judges each field as it is edited. The two secrets come in with save() and test(), go to the
// server and are never kept here or shown again.
class UPDRAFT_FLEET_UI_EXPORT AlertsForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SettingsDesk")
    Q_PROPERTY(bool ready READ ready NOTIFY changed FINAL)    // the server's settings are here
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // why they are not
    Q_PROPERTY(bool contact READ contact WRITE setContact NOTIFY changed FINAL)
    Q_PROPERTY(QString contactHint READ contactHint NOTIFY changed FINAL) // how soon silence is really noticed
    Q_PROPERTY(bool help READ help WRITE setHelp NOTIFY changed FINAL)
    Q_PROPERTY(bool rights READ rights WRITE setRights NOTIFY changed FINAL)
    Q_PROPERTY(bool trust READ trust WRITE setTrust NOTIFY changed FINAL)
    Q_PROPERTY(bool quiet READ quiet WRITE setQuiet NOTIFY changed FINAL)
    Q_PROPERTY(QString clock READ clock NOTIFY changed FINAL) // the server's, which quiet times go by
    Q_PROPERTY(bool mail READ mail WRITE setMail NOTIFY changed FINAL)
    Q_PROPERTY(bool webhook READ webhook WRITE setWebhook NOTIFY changed FINAL)
    Q_PROPERTY(QStringList securities READ securities CONSTANT FINAL)
    Q_PROPERTY(int security READ security WRITE setSecurity NOTIFY changed FINAL)
    Q_PROPERTY(bool passwordSet READ passwordSet NOTIFY changed FINAL)
    Q_PROPERTY(bool secretSet READ secretSet NOTIFY changed FINAL)
    Q_PROPERTY(QString mailTrouble READ mailTrouble NOTIFY changed FINAL) // why the last message did not get out
    Q_PROPERTY(QString webhookTrouble READ webhookTrouble NOTIFY changed FINAL)
    Q_PROPERTY(QStringList texts READ texts NOTIFY changed FINAL)       // by Field
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL) // by Field, "" for one that was not touched yet
    Q_PROPERTY(updraft::quick_style::RowsModel* rules READ rules CONSTANT FINAL) // text, on, minutes, problem
    Q_PROPERTY(bool edited READ edited NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString said READ said NOTIFY changed FINAL)
    Q_PROPERTY(int saidTone READ saidTone NOTIFY changed FINAL)
public:
    using AlertSettings = fleet::AlertSettings;

    enum Field
    {
        ContactMinutes,
        ContactTag,
        QuietFrom,
        QuietTo,
        MailServer,
        MailPort,
        MailSecurity,
        MailUser,
        MailPassword,
        MailFrom,
        MailTo,
        WebhookUrl,
        WebhookSecret,
        FieldCount
    }; // as AlertSettings::Field
    Q_ENUM(Field)
    explicit AlertsForm(ConsoleCore* core, QObject* parent = nullptr);

    bool ready() const { return m_ready; }

    QString words() const;

    bool contact() const { return m_now.contact.on; }

    void setContact(bool on) { flip(&m_now.contact.on, on); }

    QString contactHint() const;

    bool help() const { return m_now.help; }

    void setHelp(bool on) { flip(&m_now.help, on); }

    bool rights() const { return m_now.rights; }

    void setRights(bool on) { flip(&m_now.rights, on); }

    bool trust() const { return m_now.trust; }

    void setTrust(bool on) { flip(&m_now.trust, on); }

    bool quiet() const { return m_now.quiet.on; }

    void setQuiet(bool on) { flip(&m_now.quiet.on, on); }

    QString clock() const { return m_clock; }

    bool mail() const { return m_now.mail.on; }

    void setMail(bool on) { flip(&m_now.mail.on, on); }

    bool webhook() const { return m_now.webhook.on; }

    void setWebhook(bool on) { flip(&m_now.webhook.on, on); }

    static QStringList securities()
    {
        return
        {
            tr("STARTTLS (usually port 587)"), tr("TLS (usually port 465)"), tr("None, only to the server itself")
        };
    }

    int security() const;
    void setSecurity(int way);

    bool passwordSet() const
    {
        return m_now.mail.passwordSet && m_now.mail.sameAccount(m_saved.mail);
    } // another server gets another password

    bool secretSet() const { return m_now.webhook.secretSet; }

    QString mailTrouble() const { return m_mailTrouble; }

    QString webhookTrouble() const { return m_webhookTrouble; }

    QStringList texts() const { return m_texts; }

    QStringList problems() const;

    RowsModel* rules() { return &m_rules; }

    bool edited() const { return m_ready && !(m_now == m_saved); }

    bool busy() const { return m_busy; }

    QString said() const { return m_said; }

    int saidTone() const { return int(m_tone); }

    QString summary() const; // in the list of sections

    Q_INVOKABLE void type(int field, const QString& text);
    Q_INVOKABLE void tick(const QString& rule);
    Q_INVOKABLE void setRuleMinutes(const QString& rule, const QString& minutes);
    Q_INVOKABLE QString whyNot(const QString& password, const QString& secret) const; // why it can't be saved
    Q_INVOKABLE QString whyNotTest(bool webhook, const QString& password, const QString& secret) const;
    Q_INVOKABLE void save(const QString& password, const QString& secret);
    Q_INVOKABLE void test(bool webhook, const QString& password, const QString& secret);
    Q_INVOKABLE void undo();
    void load(); // the section is open
    void empty();

    void forget() { emit wiped(); } // a secret that was typed and not saved

signals:
    void changed();
    void wiped(); // the fields for the secrets are to be emptied

private:
    using Of = AlertSettings::Field;

    static QString q(const std::string& s);

    void flip(bool* what, bool on);
    void take(const QJsonObject& answer);
    void fill();
    void showRules();
    void edit();
    void say(const QString& text, ui_style::Tone tone);
    void put(int field, const QString& text); // from its text to the settings
    AlertSettings with(const QString& password, const QString& secret) const;
    static QString firstProblem(const AlertSettings& s); // with the name of its field
    static int minutesOf(const QString& text);           // -1 = not a number

    ConsoleCore* m_core;
    AlertSettings m_saved;
    AlertSettings m_now;
    QStringList m_texts = QStringList(FieldCount);
    QSet<int> m_touched;
    RowsModel m_rules;
    QHash<QString, QString> m_minutes; // of rules, as typed
    QJsonObject m_reach;
    QString m_clock;
    QString m_mailTrouble;
    QString m_webhookTrouble;
    QString m_said;
    QString m_problem;
    ui_style::Tone m_tone = ui_style::Tone::Neutral;
    bool m_ready = false;
    bool m_busy = false;
};

} // namespace updraft::fleet_ui
