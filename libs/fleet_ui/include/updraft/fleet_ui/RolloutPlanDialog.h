#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/rollout/Inventory.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>

namespace updraft::fleet_ui {

// Makes a staged rollout, or changes one that has not started: what goes out, and the rings, one row each. Nothing is
// signed or sent here. While typing it says how many machines each ring adds and what is still wrong.
class UPDRAFT_FLEET_UI_EXPORT RolloutPlanDialog : public QDialog {
    Q_OBJECT
public:
    enum RingCol { Who, Soak, MaxFailures, MinResults, RingColCount };
    RolloutPlanDialog(const rollout::Inventory &inv, const QString &server, QWidget *parent = nullptr);   // a new one
    RolloutPlanDialog(const rollout::Inventory &inv, const rollout::Plan &plan, QWidget *parent = nullptr);

    std::optional<rollout::Plan> plan(QString *why = nullptr) const;   // nullopt while something is missing

    QLineEdit *nameEdit() const { return m_name; }
    QComboBox *whatBox() const { return m_what; }
    QComboBox *productBox() const { return m_product; }
    QLineEdit *versionEdit() const { return m_version; }
    QLineEdit *channelEdit() const { return m_channel; }
    QLineEdit *policyEdit() const { return m_policy; }
    QLineEdit *scriptEdit() const { return m_script; }
    QComboBox *interpreterBox() const { return m_interpreter; }
    QTableWidget *ringTable() const { return m_rings; }
    QPushButton *addRingButton() const { return m_add; }
    QPushButton *removeRingButton() const { return m_remove; }
    QPushButton *saveButton() const { return m_save; }
    QLabel *preview() const { return m_preview; }

private:
    void build();
    QWidget *versionForm();
    void offerFromPolicy(QComboBox *versions, QComboBox *channels);
    QWidget *scriptForm();
    void addRing(int row, const rollout::Ring &r);
    bool readChange(rollout::Plan *p, QString *why) const;
    bool readRings(rollout::Plan *p, QString *why) const;
    void refresh();

    rollout::Inventory m_inventory;
    rollout::Plan m_plan;
    bool m_fixedCommand = false;      // an existing command plan keeps its command; only name and rings change
    QLineEdit *m_name, *m_version, *m_channel, *m_policy, *m_script, *m_args;
    QComboBox *m_what, *m_product, *m_interpreter;
    QTableWidget *m_rings;
    QPushButton *m_add, *m_remove, *m_save;
    QLabel *m_preview;
    QWidget *m_versionBox = nullptr, *m_scriptBox = nullptr;
};

} // namespace updraft::fleet_ui
