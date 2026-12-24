#pragma once
#include "updraft/fleet_ui/JoinDesk.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QWidget>

#include <functional>

namespace updraft::fleet_ui {

// A code for machines to join with. It is shown once, with what to do with it: a command, or a file with the settings of one that joins by itself.
class UPDRAFT_FLEET_UI_EXPORT NewCodeDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewCodeDialog(JoinDesk *desk, QWidget *parent = nullptr);
    QLineEdit *nameEdit() const { return m_name; }
    QSpinBox *usesBox() const { return m_uses; }
    QSpinBox *daysBox() const { return m_days; }
    QCheckBox *oldBox() const { return m_old; }
    QPushButton *makeButton() const { return m_make; }
    QLineEdit *codeEdit() const { return m_code; }
    QLineEdit *commandEdit() const { return m_command; }
    QPushButton *saveButton() const { return m_save; }
    QLabel *problem() const { return m_problem; }
    QByteArray settingsFile() const;                                         // agent.json, or config.jsn for an old system
    std::function<QString(const QString &suggestion)> askFile;               // tests answer in its place

private:
    void make();
    void showCode(const QString &code);
    void save();
    JoinDesk *m_desk;
    QLineEdit *m_name, *m_code, *m_command;
    QSpinBox *m_uses, *m_days;
    QCheckBox *m_old;
    QPushButton *m_make, *m_save, *m_copy;
    QLabel *m_problem;
    QWidget *m_ask, *m_made;
};

// "Joining" on the Machines page: every machine that has joined, whether somebody vouched for its key, and the codes that are out.
class UPDRAFT_FLEET_UI_EXPORT JoiningPanel : public QWidget {
    Q_OBJECT
public:
    explicit JoiningPanel(JoinDesk *desk, QWidget *parent = nullptr);
    QTableWidget *machines() const { return m_machines; }
    QTableWidget *codes() const { return m_codes; }
    QPushButton *newCodeButton() const { return m_new; }
    QPushButton *vouchAllButton() const { return m_vouchAll; }   // there while machines joined with this person's codes
    QPushButton *vouchButton() const { return m_vouch; }
    QPushButton *shutButton() const { return m_shut; }           // or "Let in"
    QPushButton *againButton() const { return m_again; }
    QPushButton *removeCodeButton() const { return m_removeCode; }
    QLabel *result() const { return m_result; }
    QStringList selected() const;

    // Tests answer in place of the dialogs.
    std::function<bool(const QString &title, const QString &question, const QString &yes)> askYes;
    std::function<QString(const QString &title, const QString &label)> askText;

protected:
    void showEvent(QShowEvent *e) override;

private:
    void refresh();
    void showCodes();
    void selectionChanged();
    void vouch();
    QString names(const QStringList &ids) const;            // what is asked before names are vouched for
    void shut();
    void again();
    JoinDesk *m_desk;
    QTableWidget *m_machines, *m_codes;
    QPushButton *m_new, *m_vouchAll, *m_vouch, *m_shut, *m_again, *m_removeCode;
    QLabel *m_result;
};

} // namespace updraft::fleet_ui
