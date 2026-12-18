#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/RuleTextEdit.h"

#include <QComboBox>
#include <QDialog>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QTabWidget>

namespace updraft::fleet_ui {

// A compliance rule as a form, or as text in the rule language (second tab; see docs/rule-language.md). The two stay in
// step: switching tabs rewrites one from the other, and Save checks the active one. As a form: "<fact> <operator> <value>", optionally for one host group. The same validation the
// server applies (RuleParser) runs before the dialog accepts, so a rule that closes the dialog is a rule that saves.
class UPDRAFT_FLEET_UI_EXPORT RuleEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit RuleEditorDialog(const QStringList &hostGroups, QWidget *parent = nullptr);
    void setRule(const QJsonObject &rule);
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

protected:
    void done(int r) override;

private:
    void refresh();
    void tabChanged(int index);
    void updateTextStatus();
    void fillForm(const QJsonObject &rule);
    QJsonObject formRule() const;
    std::optional<QJsonObject> textRule(QString *why) const;
    QLineEdit *m_id, *m_title, *m_fact, *m_value;
    QComboBox *m_op, *m_group;
    QLabel *m_problem, *m_valueLabel;
    QJsonObject m_rule;
    QTabWidget *m_tabs;
    RuleTextEdit *m_text;
    QLabel *m_textStatus;
    QString m_lockedId;
    int m_lastTab = 0;
};

} // namespace updraft::fleet_ui
