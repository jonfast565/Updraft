// +--------------------------------------------------------------------------------------------------+
// | File:        AccountsDesk.h                                                                      |
// | Description: Who may use this fleet server: the accounts, what the server asks of a sign-in, and |
// |              (approvers()) who may approve.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/AccountForm.h"
#include "updraft/fleet_ui/ApproversDesk.h"
#include "updraft/fleet_ui/SessionsList.h"
#include "updraft/fleet_ui/SureQuestion.h"

namespace updraft::fleet_ui
{

// Who may use this fleet server: the accounts, what the server asks of a sign-in, and (approvers()) who may approve. A
// role, "disabled" and the rules for signing in are only marked by a click; "Apply…" says what it ends before anything
// happens.
class UPDRAFT_FLEET_UI_EXPORT AccountsDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(int view READ view WRITE setView NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* list READ list CONSTANT FINAL) // group, text, line, tone
    Q_PROPERTY(QString chosen READ chosen WRITE setChosen NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    // the account that is chosen
    Q_PROPERTY(bool person READ person NOTIFY changed FINAL) // otherwise the rules for signing in
    Q_PROPERTY(QString name READ name NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)
    Q_PROPERTY(int aboutTone READ aboutTone NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* facts READ facts CONSTANT FINAL) // name, value
    Q_PROPERTY(QStringList roles READ roles CONSTANT FINAL)
    Q_PROPERTY(int role READ role WRITE setRole NOTIFY changed FINAL)
    Q_PROPERTY(bool disabled READ disabled WRITE setDisabled NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotApply READ whyNotApply NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotReset READ whyNotReset NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotResetFactor READ whyNotResetFactor NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotLink READ whyNotLink NOTIFY changed FINAL)
    Q_PROPERTY(
        QStringList companies READ companies NOTIFY changed FINAL) // company sign-ins with an account of their own
    Q_PROPERTY(updraft::fleet_ui::SessionsList* sessions READ sessions CONSTANT FINAL)
    // signing in
    Q_PROPERTY(
        updraft::quick_style::RowsModel* policy READ policy CONSTANT FINAL) // text, ticked, marked (different), whyNot
    Q_PROPERTY(QString policyProblem READ policyProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotPolicy READ whyNotPolicy NOTIFY changed FINAL)
    Q_PROPERTY(QString company READ company NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* companyFacts READ companyFacts CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::AccountForm* form READ form CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ApproversDesk* approvers READ approvers CONSTANT FINAL)
public:
    enum View
    {
        SigningIn,
        Approvals
    };
    Q_ENUM(View)

    enum State
    {
        Shown,
        Loading,
        NoMatch,
        Failed
    };
    Q_ENUM(State)
    explicit AccountsDesk(ConsoleCore* core, QObject* parent = nullptr);

    void setAsk(SureQuestion::Ask ask) { m_ask = std::move(ask); }

    void setShown(bool on); // the page is on screen
    void empty();           // signed out: nothing of it stays
    void load();

    int view() const { return m_view; }

    void setView(int view);

    RowsModel* list() { return &m_list; }

    QString chosen() const { return m_chosen; }

    void setChosen(const QString& key);

    QString search() const { return m_search; }

    void setSearch(const QString& s);
    int state() const;

    QString problem() const { return m_problem; }

    bool person() const { return !m_account.isEmpty(); }

    QString name() const { return person() ? user() : tr("Signing in"); }

    QString about() const;
    int aboutTone() const;

    RowsModel* facts() { return &m_facts; }

    static QStringList roles() { return AccountForm::roles(); }

    int role() const { return m_role.value_or(roleNow()); }

    void setRole(int at);

    bool disabled() const { return m_disabled.value_or(!enabledNow()); }

    void setDisabled(bool on);
    QString whyNotApply() const;
    QString whyNotReset() const;
    QString whyNotResetFactor() const;
    QString whyNotLink() const;
    QStringList companies() const;

    SessionsList* sessions() { return &m_sessions; }

    RowsModel* policy() { return &m_policy; }

    QString policyProblem() const { return m_policyProblem; }

    QString whyNotPolicy() const;
    QString company() const;

    RowsModel* companyFacts() { return &m_companyFacts; }

    AccountForm* form() { return &m_form; }

    ApproversDesk* approvers() { return &m_approvers; }

    Q_INVOKABLE void retry() { load(); }

    Q_INVOKABLE void create();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void putBack(); // what was marked and not applied
    Q_INVOKABLE void resetPassword();
    Q_INVOKABLE void resetFactor();
    Q_INVOKABLE void link(int company);
    Q_INVOKABLE void togglePolicy(const QString& key);
    Q_INVOKABLE void applyPolicy();
    Q_INVOKABLE void putBackPolicy();

signals:
    void changed();
    void emptied(); // signed out: what is open closes

private:
    using Done = std::function<void(bool ok)>;

    static QString message(const QJsonObject& body);

    void show();
    void putList();
    QVariantMap signingInRow() const;
    bool isFound(const QJsonObject& account) const; // every word of the search is in it
    static QVariantMap accountRow(const QJsonObject& account);
    void look();
    void showPolicy();
    static const QList<QPair<QString, QString>>& policyRules(); // key, text
    QString whyNotRule(const QString& key) const;
    void putCompanyFacts();
    void putFacts();
    static QString stateOf(const QJsonObject& account);
    static QString waysOf(const QJsonObject& account);

    QString user() const { return m_account.value(u"user").toString(); }

    QString path(const char* more = "") const
    {
        return QStringLiteral("/admin/accounts/%1%2").arg(m_account.value(u"id").toString(), QLatin1String(more));
    }

    bool own() const;

    int roleNow() const { return int(AccountForm::roleNames().indexOf(m_account.value(u"role").toString())); }

    bool enabledNow() const { return m_account.value(u"enabled").toBool(); }

    QString ending(bool known) const; // which sessions end with a change
    void askToApply(bool known);
    void sendChanges(const QString& to, QList<QPair<QJsonObject, QString>> changes);
    QString lost(const QString& rule, bool on) const; // what a rule for signing in means for people
    int without(const QString& role) const; // enabled accounts of that role with a password and no second factor
    void send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done,
              Done then = {});
    ConsoleCore* m_core;
    SureQuestion::Ask m_ask;
    AccountForm m_form;
    ApproversDesk m_approvers;
    SessionsList m_sessions;
    RowsModel m_list;
    RowsModel m_facts;
    RowsModel m_policy;
    RowsModel m_companyFacts;
    QJsonArray m_accounts;
    QJsonObject m_account;
    QJsonObject m_settings;
    QHash<QString, bool> m_marked; // rules that are to be different
    std::optional<int> m_role;     // marked, not applied
    std::optional<bool> m_disabled;
    QString m_chosen;
    QString m_search;
    QString m_problem;
    QString m_policyProblem;
    QString m_wanted;
    int m_view = SigningIn;
    int m_turn = 0;
    bool m_known = false;
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
