// +--------------------------------------------------------------------------------------------------+
// | File:        ChosenApprover.h                                                                    |
// | Description: What is chosen in the list, and what the page says about it: a request, somebody    |
// |              who may approve, the trust file, or the fleet.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Renewal.h"
#include "updraft/fleet/TrustReach.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/model/Trust.h"

#include <QList>
#include <QPair>
#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

class ApprovalsDesk;
class ConsoleCore;
class ListCheck;

// What is chosen in the list, and what the page says about it: a request, somebody who may approve, the trust file, or
// the fleet.
class ChosenApprover
{
public:
    inline static const QString kFleet = QStringLiteral("fleet");
    inline static const QString kTrust = QStringLiteral("trust");

    ChosenApprover(ConsoleCore* core, const ApprovalsDesk& work, const ListCheck& check,
                   const fleet::TrustReach& reach);

    const QString& key() const { return m_key; }

    void setKey(const QString& key) { m_key = key; }

    void look(); // what it is now; the fleet when it is gone

    const std::optional<certs::Renewal>& request() const { return m_request; }

    const std::optional<Account>& account() const { return m_account; }

    certs::Renewal::State requestState() const;
    int kind() const; // ApproversDesk::Kind

    QString name() const;
    QString about() const;
    QString advice() const;
    QString moreLate() const;

    RowsModel* facts() { return &m_facts; }

    RowsModel* late() { return &m_late; }

private:
    std::optional<certs::Renewal> chosenRequest() const;
    std::optional<Account> chosenAccount() const;
    void put(const QList<QPair<QString, QString>>& facts);
    void putRequest();
    void putReach();
    void putApprover();

    ConsoleCore* m_core;
    const ApprovalsDesk& m_work;
    const ListCheck& m_check;
    const fleet::TrustReach& m_reach;
    QString m_key = kFleet;
    std::optional<certs::Renewal> m_request;
    std::optional<Account> m_account;
    RowsModel m_facts;
    RowsModel m_late;
};

} // namespace updraft::fleet_ui
