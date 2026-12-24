#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_ui/Export.h"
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

// Which of stop, pause and resume a job (a row of GET /admin/jobs) can be asked for, from what its machine last said. The
// agent decides in the end and refuses with a reason what it cannot do safely; this only leaves out what cannot apply.
class UPDRAFT_FLEET_UI_EXPORT JobControls {
public:
    struct Allowed {
        bool stop = false, pause = false, resume = false;
        QString note;   // why some are not offered, for the row under the buttons
    };
    static Allowed of(const QJsonObject &job);
    static QList<QJsonObject> fit(fleet::JobControl::Op op, const QList<QJsonObject> &jobs);   // those `op` can apply to
    static bool ended(const QJsonObject &job);
    static bool paused(const QJsonObject &job);
    static QString opText(fleet::JobControl::Op op);   // "Stop", "Pause", "Resume"
};

// The VMs a machine's agent made, by name with what it last did to each (its vm.<name> facts), and buttons to start, stop,
// suspend or resume the chosen one. Below them the chosen VM's snapshots (its vmsnaps.<name> and vmsnap.<name>.* facts):
// take one, go back to one, delete one. Hidden for a machine that reports no VMs.
class UPDRAFT_FLEET_UI_EXPORT VmPanel : public QWidget {
    Q_OBJECT
public:
    struct Vm {
        QString name, lastOp;
    };
    struct Allowed {
        bool start = false, stop = false, suspend = false, resume = false;
    };
    struct Snapshot {
        QString name, time;     // ISO 8601, "" = not known
        qint64 bytes = -1;      // -1 = not known
        QString memory;         // "with", "without", "" = not known
    };
    explicit VmPanel(QWidget *parent = nullptr);
    static QList<Snapshot> snapshotsOf(const QJsonObject &facts, const QString &vm);   // newest first
    static QString snapshotDetails(const Snapshot &s);   // "21/12/2026 10:00 · 2.1 GB · with memory", or what is not known
    static QString snapshotNote(const QString &state, int listed);   // `state`: the vmsnaps.<vm> fact
    void setFacts(const QJsonObject &facts);
    static QList<Vm> vmsOf(const QJsonObject &facts);
    static Allowed allowed(const QString &lastOp);
    static QString lastOpText(const QString &lastOp);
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
    static QString suggestedSnapshot();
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
