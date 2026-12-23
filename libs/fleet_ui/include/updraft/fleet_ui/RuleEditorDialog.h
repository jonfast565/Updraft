#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet/Packages.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/RuleTextEdit.h"
#include "updraft/code_edit/ScriptEdit.h"
#include "updraft/code_edit/ScriptText.h"

#include <QComboBox>
#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QTabWidget>

namespace updraft::fleet_ui {

using code_edit::ScriptEdit;
using code_edit::ScriptText;

// A compliance rule as a form, or as text in the rule language (second tab; see docs/rule-language.md). The two stay in
// step: switching tabs rewrites one from the other, and Save checks the one written last. The third tab holds an optional
// script, or operation on packages, that fixes the machines failing the rule. As a form: "<fact> <operator> <value>", optionally for one host group. The same validation the
// server applies (RuleParser) runs before the dialog accepts, so a rule that closes the dialog is a rule that saves.
class UPDRAFT_FLEET_UI_EXPORT RuleEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit RuleEditorDialog(const QStringList &hostGroups, QWidget *parent = nullptr);
    void setRule(const QJsonObject &rule);
    void setMachines(const QJsonArray &machines);        // what they report is offered as facts, values and packages
    QJsonObject rule() const { return m_rule; }          // valid once accepted
    static QJsonObject compose(const QString &id, const QString &title, const QString &fact, const QString &op, const QString &value, const QString &group);

    QLineEdit *idEdit() const { return m_id; }
    QLineEdit *titleEdit() const { return m_title; }
    QLineEdit *factEdit() const { return m_fact; }
    QComboBox *opBox() const { return m_op; }
    QLineEdit *valueEdit() const { return m_value; }
    QComboBox *groupBox() const { return m_group; }
    QLabel *problem() const { return m_problem; }
    QTabWidget *tabs() const { return m_tabs; }
    RuleTextEdit *textEdit() const { return m_text; }
    QLabel *textStatus() const { return m_textStatus; }
    ScriptEdit *fixEdit() const { return m_fix; }
    QComboBox *fixLanguage() const { return m_fixLanguage; }
    PickList *fixPackages() const { return m_fixPackages; }
    QLabel *fixProblem() const { return m_fixProblem; }

protected:
    void done(int r) override;

private:
    enum Tab { FormTab, TextTab, FixTab };
    static constexpr int kMaxSeen = 20;                   // values offered for a fact
    static QString idFrom(const QString &title);
    void factChanged();
    void refresh();
    QWidget *buildFix();
    void setFix(const QJsonObject &fix);
    bool setPackagesFix(const QJsonObject &fix);
    void fixKindChanged();
    std::optional<fleet::Packages::Op> fixOp() const;     // nullopt: a script
    bool addFix(QJsonObject *rule, QString *why) const;   // the script or operation, when there is one
    void tabChanged(int index);
    void updateTextStatus();
    void fillForm(const QJsonObject &rule);
    QJsonObject formRule() const;
    std::optional<QJsonObject> textRule(QString *why) const;
    QJsonArray m_machines;
    bool m_ownId = false;          // typed by the person: no longer follows the title
    QComboBox *m_factBox, *m_valueBox;
    QLineEdit *m_id, *m_title, *m_fact, *m_value;
    QComboBox *m_op, *m_group;
    QLabel *m_problem, *m_valueLabel;
    QJsonObject m_rule;
    QTabWidget *m_tabs;
    RuleTextEdit *m_text;
    QLabel *m_textStatus;
    QString m_lockedId;
    int m_lastTab = FormTab;       // where the rule is written now: the form or the text
    ScriptEdit *m_fix;
    QComboBox *m_fixLanguage;
    QLabel *m_fixProblem;
    PickList *m_fixPackages;
    QJsonObject m_keptFix;         // one that can't be edited here: saved as it came
    ScriptText::Eol m_fixEol = ScriptText::Eol::Lf;
};

} // namespace updraft::fleet_ui
