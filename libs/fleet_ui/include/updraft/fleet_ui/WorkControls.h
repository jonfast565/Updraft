#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/VmFacts.h"
#include "updraft/packager_ui/KeyField.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace updraft::fleet_ui {

// The VMs a machine's agent made, by name with what it last did to each (its vm.<name> facts), and buttons to start, stop,
// suspend or resume the chosen one. Below them the chosen VM's snapshots (its vmsnaps.<name> and vmsnap.<name>.* facts):
// take one, go back to one, delete one. Hidden for a machine that reports no VMs.
class UPDRAFT_FLEET_UI_EXPORT VmPanel : public QWidget {
    Q_OBJECT
public:
    using Vm = VmFacts::Vm;
    using Allowed = VmFacts::Allowed;
    using Snapshot = VmFacts::Snapshot;
    explicit VmPanel(QWidget *parent = nullptr);
    void setFacts(const QJsonObject &facts);
    QString selectedVm() const;                       // "" when none or several are chosen
    QStringList selectedVms() const;

    QTableWidget *table() const { return m_table; }
    QPushButton *startButton() const { return m_start; }
    QPushButton *stopButton() const { return m_stop; }
    QPushButton *suspendButton() const { return m_suspend; }
    QPushButton *resumeButton() const { return m_resume; }
    QPushButton *pictureButton() const { return m_picture; }
    QLabel *note() const { return m_note; }
    QString selectedSnapshot() const;
    QTableWidget *snapshotTable() const { return m_snapshots; }
    QLineEdit *snapshotName() const { return m_snapshotName; }
    QPushButton *snapshotButton() const { return m_take; }
    QPushButton *revertButton() const { return m_revert; }
    QPushButton *deleteSnapshotButton() const { return m_drop; }
    QLabel *snapshotNoteLabel() const { return m_snapshotNote; }

signals:
    void pictureRequested(const QString &name);
    void opRequested(fleet::VmEntry::Op op, const QStringList &names, const QString &snapshot);   // snapshot: "" for the other ops

private:
    QStringList fit(bool Allowed::*what) const;       // the chosen ones it can follow for
    QLayout *snapshotArea();
    void showSnapshots();
    void updateButtons();
    QTableWidget *m_table;
    QPushButton *m_start, *m_stop, *m_suspend, *m_resume, *m_picture;
    QLabel *m_note;
    QList<Vm> m_vms;
    QWidget *m_snapshotBox;
    QTableWidget *m_snapshots;
    QLineEdit *m_snapshotName;
    QPushButton *m_take, *m_revert, *m_drop;
    QLabel *m_snapshotNote;
    QList<Snapshot> m_listed;
    QJsonObject m_facts;
};

// One signed command, ready but for the key: what it does, for whom, and the key file to sign it with. With a `warning`
// (work that loses data) it also says so, and signs only once the box under it is ticked.
class UPDRAFT_FLEET_UI_EXPORT SignDialog : public QDialog {
    Q_OBJECT
public:
    SignDialog(const QString &summary, const QString &keyFile, QWidget *parent = nullptr, const QString &warning = {});
    keys::KeyRef key() const { return m_keyField->key(); }
    packager_ui::KeyField *keyField() const { return m_keyField; }
    QLineEdit *keyEdit() const { return m_key; }
    QLabel *summary() const { return m_summary; }
    QPushButton *signButton() const { return m_sign; }
    QCheckBox *confirmBox() const { return m_confirm; }   // null without a warning

private:
    QLabel *m_summary;
    QLineEdit *m_key;
    packager_ui::KeyField *m_keyField;
    QPushButton *m_sign;
    QCheckBox *m_confirm = nullptr;
};

} // namespace updraft::fleet_ui
