// +--------------------------------------------------------------------------------------------------+
// | File:        MachineAccounts.h                                                                   |
// | Description: The local accounts of a machine that reports them, the one that is chosen, and what |
// |              can be done with it.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/FleetSettings.h"
#include "updraft/console_core/HowLong.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/model/AccountReport.h"
#include "updraft/model/AdminTerm.h"

#include <QJsonObject>
#include <QtQml/qqmlregistration.h>
#include <QObject>
#include "updraft/fleet/AccountChange.h"

namespace updraft::fleet_ui
{

class ConsoleCore;

// The local accounts of a machine that reports them, the one that is chosen, and what can be done with it. The machine
// decides in the end: what it would refuse by its last report is refused here, with the same words.
class UPDRAFT_CONSOLE_CORE_EXPORT MachineAccounts : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachineDetail")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, line, end, ticked, tone
    Q_PROPERTY(bool told READ told NOTIFY changed FINAL)                       // the machine reports them
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)                    // why there are none, or not all
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL)               // [{op, text, on, why}]
    Q_PROPERTY(
        QString letTitle READ letTitle NOTIFY changed FINAL) // the form: who may become an administrator without asking
    Q_PROPERTY(updraft::fleet_ui::HowLong* most READ most CONSTANT FINAL)
public:
    explicit MachineAccounts(ConsoleCore* core, QObject* parent = nullptr);
    void show(const QString& machine, const QJsonObject& report, const QJsonArray& terms);

    RowsModel* rows() { return &m_rows; }

    bool told() const { return m_report.has_value() || !m_terms.empty(); }

    QString note() const;
    QVariantList acts() const;
    static std::optional<AccountReport> read(const QJsonObject& report); // none for {}
    static QString said(const std::string& refusal);                     // a sentence, "" for ""
    static QString lockNote();                                           // what locking does not do

    static QString adminNote(); // what taking the rights back does not do
    QString letTitle() const;

    HowLong* most() { return &m_most; }

    Q_INVOKABLE void let(); // what the form says
    Q_INVOKABLE void choose(const QString& name);
    Q_INVOKABLE void act(const QString& op);

signals:
    void changed();
    void letAsked();

private:
    void rebuild();
    QVariantMap accountRow(const AccountReport::Account& account) const;
    static QString accountLine(const AccountReport::Account& account, const AdminTerm* adminTerm);
    QString refusal(const fleet::AccountChange& c) const; // a sentence, "" = it may
    static QString termLine(const AdminTerm& t);
    static int toneOf(const AdminTerm& t);
    const AdminTerm* term(const std::string& account) const; // one that is not over
    base::Json ahead() const;                                // self_service.admin there
    QVariantMap aheadAct() const;
    void setAhead(std::optional<int> minutes);
    static base::Json withMinutes(const base::Json& now, const std::string& account,
                                  std::optional<int> minutes); // `now` with those for this account; none = without it
    ConsoleCore* m_core;
    FleetSettings m_settings;
    HowLong m_most{ HowLong::Ends::Always };
    std::vector<AdminTerm> m_terms;
    QString m_machine;
    QString m_chosen;
    std::optional<AccountReport> m_report;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
