#pragma once
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/MachinePicker.h"
#include "updraft/fleet/ScriptLint.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/PushPlanner.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QSpinBox>

namespace updraft::fleet_ui {

// A script as it was when Run was pressed, and who it is for. The confirmation shows it and the signature covers it:
// typing on in the editor changes neither.
struct ScriptRunRequest {
    fleet::Script script;
    PushTarget target;
    int validMinutes = 60;
    QString name;   // the file's, for people
};

// Who a run reaches, from what the console knows: a machine's platform and whether it is online. Whether its owner allows
// the language only the agent knows.
class UPDRAFT_FLEET_UI_EXPORT ScriptReach {
public:
    QStringList run, offline, cannot;   // names: will run it, will when back in time, have no such language
    int machines() const { return int(run.size() + offline.size() + cannot.size()); }
    QString text(const QString &language) const;   // "12 machines will run it · 2 offline (only if back in time) · 1 can't run Zsh"
    static ScriptReach of(const QJsonArray &machines, const PushTarget &target, const QString &interpreter);
    static QStringList platforms(const QJsonArray &machines, const PushTarget &target);
};

// Arguments and checks as they are typed: "--role web \"two words\"", and a check a line.
class UPDRAFT_FLEET_UI_EXPORT LimitsText {
public:
    static QString arguments(const fleet::Script &s);
    static QString check(const fleet::ScriptCheck &c);
    static QString checks(const fleet::Script &s);
};

// The rules for asking before a run.
class UPDRAFT_FLEET_UI_EXPORT RunRules {
public:
    static constexpr int kMany = 20;
    // Everyone, or more than 20 machines: their number has to be typed in.
    static bool needsNumber(const PushTarget &t, int machines) { return t.all || machines > kMany; }
};

// The runs of this session, so that running the same thing again on the same one machine need not ask twice.
class UPDRAFT_FLEET_UI_EXPORT ScriptRuns {
public:
    void sent(const QString &command, const ScriptRunRequest &r);
    void results(const QString &command, const QJsonArray &machines);   // GET /admin/commands/<id>/machines "machines"
    // True only when exactly this script, with these arguments, checks and limits, already ran on this one machine.
    bool mayRunAgain(const ScriptRunRequest &r) const;

private:
    static QString key(const ScriptRunRequest &r, const QString &machine);
    QHash<QString, ScriptRunRequest> m_sent;
    QSet<QString> m_ran;
};

// Who gets a script, and its limits.
class UPDRAFT_FLEET_UI_EXPORT ScriptTargetPanel : public QWidget {
    Q_OBJECT
public:
    explicit ScriptTargetPanel(QWidget *parent = nullptr);
    void setMachines(const QJsonArray &machines);   // keeps what is chosen
    void setInterpreter(const QString &interpreter);
    void choose(const QStringList &machineIds);     // these machines, and nothing else
    void setConsoleSelection(const QStringList &ids);
    PushTarget target() const;
    ScriptReach reach() const { return ScriptReach::of(m_machines, target(), m_interpreter); }
    const QJsonArray &machines() const { return m_machines; }
    // The arguments, checks and time limit into `s`; false and *why when a check can't be read.
    bool limits(fleet::Script *s, QString *why) const;
    void setLimits(const fleet::Script &s);
    int validMinutes() const { return m_valid->currentData().toInt(); }

    QRadioButton *chosenRadio() const { return m_chosen; }
    QRadioButton *groupsRadio() const { return m_byGroup; }
    QRadioButton *everyoneRadio() const { return m_everyone; }
    QLineEdit *search() const { return m_picker->search(); }
    QListWidget *machineList() const { return m_picker->list(); }
    QListWidget *groupList() const { return m_groups; }
    QPushButton *selectionButton() const { return m_selection; }
    QLabel *reachLabel() const { return m_reach; }
    QLineEdit *argsEdit() const { return m_args; }
    ChecksEdit *checksEdit() const { return m_checks; }
    QSpinBox *timeoutBox() const { return m_timeout; }

signals:
    void changed();

private:
    void refresh();
    QJsonArray m_machines;
    QString m_interpreter = QStringLiteral("sh");
    QStringList m_consoleSelection;
    QRadioButton *m_chosen, *m_byGroup, *m_everyone;
    MachinePicker *m_picker;
    QLineEdit *m_args;
    QListWidget *m_groups;
    QPushButton *m_selection;
    QLabel *m_reach;
    ChecksEdit *m_checks;
    QSpinBox *m_timeout;
    QComboBox *m_valid;
};

// Sets a language box from the script file named beside it: by its first line, then its extension.
class UPDRAFT_FLEET_UI_EXPORT ScriptFileLanguage {
public:
    static void follow(QLineEdit *file, QComboBox *interpreter);
};

// The one confirmation before a script is signed: exactly what will run, where, and with which key.
class UPDRAFT_FLEET_UI_EXPORT ScriptRunDialog : public QDialog {
    Q_OBJECT
public:
    static constexpr int kStage = 2;   // the result when "Stage this instead" was pressed
    ScriptRunDialog(const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &warnings, const QString &keyFile,
                    bool canStage, QWidget *parent = nullptr);
    void setPrivate(PrivateScripts *scripts) { m_encrypt->setPrivate(scripts); }   // without it a script is only signed
    EncryptChoice *encrypt() const { return m_encrypt; }
    keys::KeyRef key() const { return m_keyField->key(); }
    packager_ui::KeyField *keyField() const { return m_keyField; }

    QLabel *summary() const { return m_summary; }
    QLabel *fingerprint() const { return m_fingerprint; }
    QLabel *warnings() const { return m_warnings; }
    QLineEdit *keyEdit() const { return m_key; }
    QLineEdit *numberEdit() const { return m_number; }
    QPushButton *runButton() const { return m_run; }
    QPushButton *stageButton() const { return m_stage; }
    static QString describe(const ScriptRunRequest &r, const ScriptReach &reach, bool encrypted = false);   // encrypted: only for the machines known now

private:
    void update();
    bool m_counts;        // the number of machines has to be typed in
    int m_expected;
    ScriptRunRequest m_request;
    ScriptReach m_reach;
    QLabel *m_summary, *m_fingerprint, *m_warnings;
    QLineEdit *m_key, *m_number;
    packager_ui::KeyField *m_keyField;
    QPushButton *m_run, *m_stage;
    EncryptChoice *m_encrypt;
};

} // namespace updraft::fleet_ui
