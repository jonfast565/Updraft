// +--------------------------------------------------------------------------------------------------+
// | File:        ActionForm.h                                                                        |
// | Description: Install, roll back, remove, check, pause, resume and restart: a product and a       |
// |              version at most.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/SendForm.h"

#include <QString>

namespace updraft::fleet_ui
{

// Install, roll back, remove, check, pause, resume and restart: a product and a version at most.
class UPDRAFT_FLEET_FORMS_EXPORT ActionForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(bool takesProduct READ takesProduct NOTIFY changed FINAL)
    Q_PROPERTY(bool takesVersion READ takesVersion NOTIFY changed FINAL)
    Q_PROPERTY(QStringList products READ products NOTIFY changed FINAL)
    Q_PROPERTY(QString product READ product WRITE setProduct NOTIFY changed FINAL)
    Q_PROPERTY(QStringList versions READ versions NOTIFY changed FINAL) // installed or waiting somewhere, newest first
    Q_PROPERTY(QString version READ version WRITE setVersion NOTIFY changed FINAL)
    Q_PROPERTY(QString versionProblem READ versionProblem NOTIFY changed FINAL) // once something is typed
    Q_PROPERTY(bool anyTime READ anyTime WRITE setAnyTime NOTIFY changed FINAL) // outside the maintenance window too
    Q_PROPERTY(QString license READ license WRITE setLicense NOTIFY changed FINAL)
public:
    using SendForm::SendForm;
    void setMachines(const QJsonArray& machines) override;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QStringList cautions() const override;
    QStringList losses() const override;
    QString refusal(const QJsonObject& machine) const override;
    BuiltCommand build(const Order& o) const override;

    bool takesProduct() const { return PushPlanner::needsProduct(action()); }

    bool takesVersion() const { return action() == fleet::CommandAction::Install; }

    QStringList products() const;

    QString product() const { return m_product; }

    void setProduct(const QString& p);

    QStringList versions() const { return PushPlanner::versions(m_machines, m_product); }

    QString version() const { return m_version; }

    void setVersion(const QString& v);
    QString versionProblem() const;

    bool anyTime() const { return m_anyTime; }

    void setAnyTime(bool on);

    QString license() const { return m_license; }

    void setLicense(const QString& l);

private:
    QJsonArray m_machines;
    QString m_product;
    QString m_version;
    QString m_license;
    bool m_anyTime = false;
};

} // namespace updraft::fleet_ui
