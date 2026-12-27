// +--------------------------------------------------------------------------------------------------+
// | File:        CollectForm.h                                                                       |
// | Description: Files the machines' owners listed, and pictures of VMs.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/fleet_ui/SendForm.h"

#include <QString>

namespace updraft::fleet_ui
{

// Files the machines' owners listed, and pictures of VMs.
class UPDRAFT_FLEET_UI_EXPORT CollectForm : public SendForm
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SendDesk")
    Q_PROPERTY(updraft::quick_style::PickModel* lists READ lists CONSTANT FINAL)
    Q_PROPERTY(updraft::quick_style::PickModel* vms READ vms CONSTANT FINAL)
public:
    explicit CollectForm(QObject* parent = nullptr);
    void setMachines(const QJsonArray& machines) override;
    void begin() override;
    QString problem() const override;
    QString sentence() const override;
    QString takenBy() const override;
    QString refusal(const QJsonObject& machine) const override;
    BuiltCommand build(const Order& o) const override;

    PickModel* lists() { return &m_lists; }

    PickModel* vms() { return &m_vms; }

private:
    fleet::Collect collect() const;
    PickModel m_lists;
    PickModel m_vms;
};

} // namespace updraft::fleet_ui
