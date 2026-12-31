// +--------------------------------------------------------------------------------------------------+
// | File:        RightsForm.h                                                                        |
// | Description: What an account may approve: for one that is new, or in place of one whose key was  |
// |              stolen, or to change it later.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/ApproverChange.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/TargetModel.h"

#include <functional>
#include <set>

namespace updraft::fleet_ui
{

// What an account may approve: for one that is new, or in place of one whose key was stolen, or to change it later.
// Whose key a request is for is settled where the main key is asked for (RootKeyForm).
class UPDRAFT_FLEET_FORMS_EXPORT RightsForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ApproversDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(bool granting READ granting NOTIFY changed FINAL) // a request, not an account that is there
    Q_PROPERTY(QString account READ account NOTIFY changed FINAL)
    Q_PROPERTY(QStringList places READ places NOTIFY changed FINAL) // the first is a new account
    Q_PROPERTY(int place READ place WRITE setPlace NOTIFY changed FINAL)
    Q_PROPERTY(QString takes READ takes NOTIFY changed FINAL) // "" or whose rights it gets
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(
        bool automation READ automation NOTIFY changed FINAL) // it approves without a person, for the machines ticked
    Q_PROPERTY(updraft::fleet_ui::TargetModel* machines READ machines CONSTANT FINAL)
    Q_PROPERTY(QString doubt READ doubt NOTIFY changed
                   FINAL) // ticked machines whose names nobody vouched for, and those that lead to others
    Q_PROPERTY(QString label READ label WRITE setLabel NOTIFY changed FINAL)
    Q_PROPERTY(QString labelProblem READ labelProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::RowsModel* rights READ rights CONSTANT FINAL) // text, ticked
    Q_PROPERTY(QString rightsProblem READ rightsProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
public:
    explicit RightsForm(QObject* parent = nullptr);
    void offer(const QJsonArray& machines, std::function<QString(const QString& id)> doubt,
               const QString& server = {}); // before begin(); `server`: the host this console talks to
    void begin(const certs::Renewal& request, const TrustFile& file);
    void begin(const Account& account, const TrustFile& file = {});

    QString title() const;

    bool granting() const { return m_request.has_value(); }

    QString account() const
    {
        return m_request ? QString::fromStdString(m_request->account()) : QString::fromStdString(m_account.name());
    }

    QStringList places() const;

    int place() const { return m_place; }

    void setPlace(int at);
    QString takes() const;
    static QStringList kinds();
    int kind() const;
    void setKind(int at);

    bool automation() const { return !replaced() && m_kind == Account::Kind::Automation; }

    TargetModel* machines() { return &m_machines; }

    QString doubt() const;

    QString label() const { return m_label; }

    void setLabel(const QString& label)
    {
        m_label = label;
        emit changed();
    }

    QString labelProblem() const;

    RowsModel* rights() { return &m_rows; }

    QString rightsProblem() const;
    QString whyNot() const;

    QString verb() const { return granting() ? tr("Grant…") : tr("Change…"); }

    Q_INVOKABLE void toggle(const QString& right);
    Q_INVOKABLE void submit();

signals:
    void changed();
    void asked();
    void finished();
    void wanted(const updraft::fleet_ui::ApproverChange& change); // to be approved with the main key

private:
    static QString q(const std::string& s);
    static bool has(const std::vector<std::string>& list, const std::string& one);

    void open();
    void show();
    std::vector<std::string> may() const; // sorted

    const Account* replaced() const
    {
        return m_place > 0 && std::size_t(m_place) <= m_file.accounts.size()
                   ? &m_file.accounts[std::size_t(m_place) - 1]
                   : nullptr;
    }

    std::optional<certs::Renewal> m_request;
    Account m_account;
    void countOthers(const TrustFile& file, const std::string& mine);
    QString tooMany() const;
    QString reachesFurther() const;
    QStringList nameDoubts() const; // of the machines chosen, whose names nobody vouched for
    TrustFile m_file;
    std::set<std::string> m_automated; // machines of the other automation accounts
    QString m_server;
    Account::Kind m_kind = Account::Kind::Person;
    std::vector<std::string> m_may;
    RowsModel m_rows;
    static std::vector<std::string> sorted(std::vector<std::string> a);
    bool otherMachines() const;
    QJsonArray m_known;
    TargetModel m_machines;
    std::function<QString(const QString&)> m_doubt;
    QString m_label;
    int m_place = 0;
};

} // namespace updraft::fleet_ui
