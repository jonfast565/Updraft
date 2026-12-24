#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/RotationController.h"
#include "updraft/packager_ui/PathEdit.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>

#include <functional>

namespace updraft::fleet_ui {

// What a change of keys needs to know once: the backup and its written code, where releases are, and whether there are machines nobody can see.
class UPDRAFT_FLEET_UI_EXPORT RotationSetupDialog : public QDialog {
    Q_OBJECT
public:
    RotationSetupDialog(const rotation::RotationRecord &before, const QString &server, const publish::Destination &to, QWidget *parent = nullptr);
    std::optional<rotation::KeyRotation::Setup> setup() const;   // once it was accepted

    QLineEdit *codeShown() const { return m_code; }
    QLineEdit *codeTyped() const { return m_typed; }
    QCheckBox *keepCode() const { return m_keep; }
    packager_ui::PathEdit *backupEdit() const { return m_backup; }
    QLineEdit *reposEdit() const { return m_repos; }
    QComboBox *silentBox() const { return m_silent; }
    QPushButton *okButton() const { return m_ok; }
    QLabel *problem() const { return m_problem; }

private:
    void check();
    std::vector<std::string> repos() const;
    std::string recoveryKey() const;

    std::string m_server, m_before;
    publish::Destination m_to;
    QLineEdit *m_code, *m_typed, *m_repos;
    QCheckBox *m_keep;
    packager_ui::PathEdit *m_backup;
    QComboBox *m_silent;
    QLabel *m_problem;
    QPushButton *m_ok;
};

// "Changing the key" in Settings: the step it is at, what it waits for, and what a person can decide about that.
class UPDRAFT_FLEET_UI_EXPORT RotationPanel : public QWidget {
    Q_OBJECT
public:
    explicit RotationPanel(RotationController *controller, QWidget *parent = nullptr);

    QLabel *status() const { return m_status; }
    QTableWidget *table() const { return m_table; }
    QPushButton *setupButton() const { return m_setup; }
    QPushButton *startButton() const { return m_start; }
    QPushButton *forgetButton() const { return m_forget; }
    QPushButton *goOnButton() const { return m_goOn; }
    QPushButton *restoreButton() const { return m_restore; }
    QPushButton *copyButton() const { return m_copy; }
    // Tests answer in place of the dialogs.
    std::function<bool(const QString &title, const QString &question, const QString &yes)> confirm;
    std::function<QString()> chooseBackup;
    std::function<QString()> askCode;

signals:
    void forgetRequested(const QStringList &machines);
    void restored();

private:
    void show();
    QString words() const;
    void askSetup();
    void askStart();
    void askGoOn();
    void restore();
    void say(const QString &text, bool ok);
    QList<int> rows() const;

    RotationController *m_controller;
    QLabel *m_status, *m_result;
    QTableWidget *m_table;
    QPushButton *m_setup, *m_start, *m_forget, *m_goOn, *m_restore, *m_copy;
};

} // namespace updraft::fleet_ui
